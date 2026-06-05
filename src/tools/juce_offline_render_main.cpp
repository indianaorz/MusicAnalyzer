#include "domain/musicgraph.hpp"
#include "engine/sample_clock_transport.hpp"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct RenderOptions {
    std::string projectPath;
    std::string outputPath;
    double sampleRate = 44100.0;
    std::optional<double> tempoBpmOverride;
};

void printUsage() {
    std::cerr
        << "usage: musicgraph_juce_offline_render --project <project.graph.json> --output <render.wav> "
        << "[--sample-rate 44100] [--tempo <override-bpm>]\n";
}

RenderOptions parseArgs(int argc, char** argv) {
    RenderOptions options;
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        auto requireValue = [&](const char* name) -> std::string {
            if (index + 1 >= argc) {
                throw std::invalid_argument(std::string("missing value for ") + name);
            }
            return argv[++index];
        };

        if (arg == "--project") {
            options.projectPath = requireValue("--project");
        } else if (arg == "--output") {
            options.outputPath = requireValue("--output");
        } else if (arg == "--sample-rate") {
            options.sampleRate = std::stod(requireValue("--sample-rate"));
        } else if (arg == "--tempo") {
            options.tempoBpmOverride = std::stod(requireValue("--tempo"));
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            std::exit(0);
        } else {
            throw std::invalid_argument("unknown argument: " + arg);
        }
    }

    if (options.projectPath.empty()) {
        throw std::invalid_argument("--project is required");
    }
    if (options.outputPath.empty()) {
        throw std::invalid_argument("--output is required");
    }
    if (!std::isfinite(options.sampleRate) || options.sampleRate < 8000.0 || options.sampleRate > 384000.0) {
        throw std::invalid_argument("--sample-rate must be a finite value between 8000 and 384000");
    }
    if (options.tempoBpmOverride.has_value()
            && (!std::isfinite(*options.tempoBpmOverride) || *options.tempoBpmOverride <= 0.0)) {
        throw std::invalid_argument("--tempo must be positive");
    }
    return options;
}

std::string readTextFile(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("failed to open project file: " + path);
    }
    return {
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    };
}

std::string jsonString(const std::string& value) {
    std::string escaped = "\"";
    for (char c : value) {
        switch (c) {
        case '\\':
            escaped += "\\\\";
            break;
        case '"':
            escaped += "\\\"";
            break;
        case '\n':
            escaped += "\\n";
            break;
        case '\r':
            escaped += "\\r";
            break;
        case '\t':
            escaped += "\\t";
            break;
        default:
            escaped.push_back(c);
            break;
        }
    }
    escaped += "\"";
    return escaped;
}

const musicgraph::InstrumentRoleTrack* findTrack(const musicgraph::ProjectState& project, const std::string& trackId) {
    for (const auto& track : project.tracks) {
        if (track.id == trackId) {
            return &track;
        }
    }
    return nullptr;
}

double midiPitchFrequency(int pitch) {
    return 440.0 * std::pow(2.0, (static_cast<double>(pitch) - 69.0) / 12.0);
}

float oscillatorSample(const std::string& instrumentSlotId, double phase) {
    if (instrumentSlotId == "instrument:builtin:square") {
        return std::sin(phase) >= 0.0 ? 1.0f : -1.0f;
    }
    return static_cast<float>(std::sin(phase));
}

double projectEndBeat(const musicgraph::ProjectState& project) {
    double endBeat = 0.0;
    for (const auto& section : project.sections) {
        endBeat = std::max(endBeat, section.loop.endBeat);
    }
    for (const auto& clip : project.clips) {
        for (const auto& note : clip.notes) {
            endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
        }
        for (const auto& takeLane : clip.takeLanes) {
            if (!takeLane.active) {
                continue;
            }
            for (const auto& note : takeLane.notes) {
                endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
            }
        }
    }
    return std::max(1.0, endBeat);
}

void renderNote(juce::AudioBuffer<float>& buffer, const musicgraph::NoteEvent& note, const std::string& instrumentSlotId,
    const musicgraph::ProjectState& project, double sampleRate) {
    const int startSample = musicgraph::engine::samplePositionForBeat(project, note.startBeat, sampleRate);
    const int noteEndSample = musicgraph::engine::samplePositionForBeat(project, note.startBeat + note.durationBeats, sampleRate);
    const int durationSamples = std::max(1, noteEndSample - startSample);
    const int endSample = std::min(buffer.getNumSamples(), noteEndSample);
    if (startSample >= buffer.getNumSamples() || endSample <= startSample) {
        return;
    }

    const double frequency = midiPitchFrequency(note.pitch);
    const double phaseStep = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    const float gain = static_cast<float>(std::clamp(note.velocity, 1, 127)) / 127.0f * 0.20f;
    const int fadeSamples = std::min(durationSamples / 2, static_cast<int>(sampleRate * 0.005));

    double phase = 0.0;
    for (int sample = startSample; sample < endSample; ++sample) {
        float envelope = 1.0f;
        const int relative = sample - startSample;
        if (fadeSamples > 0 && relative < fadeSamples) {
            envelope = static_cast<float>(relative) / static_cast<float>(fadeSamples);
        } else if (fadeSamples > 0 && endSample - sample < fadeSamples) {
            envelope = static_cast<float>(endSample - sample) / static_cast<float>(fadeSamples);
        }

        const float value = oscillatorSample(instrumentSlotId, phase) * gain * envelope;
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel) {
            buffer.addSample(channel, sample, value);
        }
        phase += phaseStep;
    }
}

int renderProject(const RenderOptions& options) {
    auto project = musicgraph::parseProjectGraphJson(readTextFile(options.projectPath));
    if (options.tempoBpmOverride.has_value()) {
        project.tempoMap = {{0.0, *options.tempoBpmOverride}};
    }
    const auto issues = musicgraph::validateProjectState(project);
    if (!issues.empty()) {
        throw std::runtime_error("project graph is invalid: " + issues.front().message);
    }

    const int totalSamples = std::max(
        1,
        musicgraph::engine::samplePositionForBeat(project, projectEndBeat(project), options.sampleRate)
            + static_cast<int>(std::ceil(0.25 * options.sampleRate)));
    juce::AudioBuffer<float> buffer(2, totalSamples);
    buffer.clear();

    int renderedNotes = 0;
    for (const auto& clip : project.clips) {
        const auto* track = findTrack(project, clip.trackId);
        if (track == nullptr) {
            continue;
        }
        if (track->instrumentSlotId != "instrument:builtin:sine" && track->instrumentSlotId != "instrument:builtin:square") {
            continue;
        }
        for (const auto& note : clip.notes) {
            renderNote(buffer, note, track->instrumentSlotId, project, options.sampleRate);
            ++renderedNotes;
        }
        for (const auto& takeLane : clip.takeLanes) {
            if (!takeLane.active) {
                continue;
            }
            for (const auto& note : takeLane.notes) {
                renderNote(buffer, note, track->instrumentSlotId, project, options.sampleRate);
                ++renderedNotes;
            }
        }
    }

    if (renderedNotes == 0) {
        throw std::runtime_error("project has no renderable built-in sine/square notes");
    }

    juce::WavAudioFormat wavFormat;
    juce::File outputFile(options.outputPath);
    outputFile.deleteFile();
    std::unique_ptr<juce::OutputStream> outputStream(outputFile.createOutputStream().release());
    if (outputStream == nullptr) {
        throw std::runtime_error("failed to create output WAV: " + options.outputPath);
    }

    const auto writerOptions = juce::AudioFormatWriterOptions{}
        .withSampleRate(options.sampleRate)
        .withNumChannels(static_cast<unsigned int>(buffer.getNumChannels()))
        .withBitsPerSample(16);
    auto writer = wavFormat.createWriterFor(outputStream, writerOptions);
    if (writer == nullptr) {
        throw std::runtime_error("failed to create WAV writer");
    }

    if (!writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples())) {
        throw std::runtime_error("failed to write WAV samples");
    }

    std::cout
        << "{"
        << "\"schemaVersion\":\"musicgraph-juce-offline-render/v1\","
        << "\"projectId\":" << jsonString(project.metadata.projectId) << ","
        << "\"outputPath\":" << jsonString(options.outputPath) << ","
        << "\"sampleRate\":" << static_cast<int>(options.sampleRate) << ","
        << "\"tempoBpm\":" << musicgraph::engine::tempoBpmAtBeat(project, 0.0) << ","
        << "\"tempoSource\":" << jsonString(options.tempoBpmOverride.has_value() ? "override" : "project") << ","
        << "\"renderedNotes\":" << renderedNotes << ","
        << "\"samples\":" << buffer.getNumSamples()
        << "}\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return renderProject(parseArgs(argc, argv));
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        printUsage();
        return 1;
    }
}
