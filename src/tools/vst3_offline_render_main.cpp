#include "domain/musicgraph.hpp"
#include "engine/sample_clock_transport.hpp"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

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
    std::string pluginPath;
    std::string outputPath;
    double sampleRate = 44100.0;
    std::optional<double> tempoBpmOverride;
    int blockSize = 512;
};

struct MidiNoteEvent {
    int samplePosition = 0;
    int pitch = 60;
    int velocity = 100;
    bool noteOn = true;
};

void printUsage() {
    std::cerr
        << "usage: musicgraph_vst3_offline_render --project <project.graph.json> --plugin <plugin.vst3> "
        << "--output <render.wav> [--sample-rate 44100] [--tempo <override-bpm>] [--block-size 512]\n";
}

std::string requireValue(int& index, int argc, char** argv, const char* name) {
    if (index + 1 >= argc) {
        throw std::invalid_argument(std::string("missing value for ") + name);
    }
    return argv[++index];
}

RenderOptions parseArgs(int argc, char** argv) {
    RenderOptions options;
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        if (arg == "--project") {
            options.projectPath = requireValue(index, argc, argv, "--project");
        } else if (arg == "--plugin") {
            options.pluginPath = requireValue(index, argc, argv, "--plugin");
        } else if (arg == "--output") {
            options.outputPath = requireValue(index, argc, argv, "--output");
        } else if (arg == "--sample-rate") {
            options.sampleRate = std::stod(requireValue(index, argc, argv, "--sample-rate"));
        } else if (arg == "--tempo") {
            options.tempoBpmOverride = std::stod(requireValue(index, argc, argv, "--tempo"));
        } else if (arg == "--block-size") {
            options.blockSize = std::stoi(requireValue(index, argc, argv, "--block-size"));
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
    if (options.pluginPath.empty()) {
        throw std::invalid_argument("--plugin is required");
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
    if (options.blockSize <= 0 || options.blockSize > 8192) {
        throw std::invalid_argument("--block-size must be between 1 and 8192");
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
        case '\\': escaped += "\\\\"; break;
        case '"': escaped += "\\\""; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        case '\t': escaped += "\\t"; break;
        default: escaped.push_back(c); break;
        }
    }
    escaped += "\"";
    return escaped;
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
    }
    return std::max(1.0, endBeat);
}

std::vector<MidiNoteEvent> midiEventsForProject(const musicgraph::ProjectState& project, double sampleRate) {
    std::vector<MidiNoteEvent> events;
    for (const auto& clip : project.clips) {
        for (const auto& note : clip.notes) {
            const int startSample = musicgraph::engine::samplePositionForBeat(project, note.startBeat, sampleRate);
            const int endSample = std::max(
                startSample + 1,
                musicgraph::engine::samplePositionForBeat(project, note.startBeat + note.durationBeats, sampleRate));
            events.push_back({startSample, note.pitch, note.velocity, true});
            events.push_back({endSample, note.pitch, 0, false});
        }
    }
    std::sort(events.begin(), events.end(), [](const MidiNoteEvent& left, const MidiNoteEvent& right) {
        if (left.samplePosition != right.samplePosition) {
            return left.samplePosition < right.samplePosition;
        }
        return left.noteOn && !right.noteOn;
    });
    return events;
}

juce::File normalizedPluginPath(const std::string& path) {
    juce::File plugin(path);
    if (plugin.existsAsFile()) {
        auto parent = plugin.getParentDirectory();
        while (parent.exists() && parent.getFileExtension() != ".vst3") {
            parent = parent.getParentDirectory();
        }
        if (parent.exists()) {
            return parent;
        }
    }
    return plugin;
}

std::unique_ptr<juce::AudioPluginInstance> loadPlugin(const std::string& pluginPath, double sampleRate, int blockSize, juce::String& pluginName) {
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> descriptions;
    const auto pluginFile = normalizedPluginPath(pluginPath);
    format.findAllTypesForFile(descriptions, pluginFile.getFullPathName());
    if (descriptions.isEmpty()) {
        throw std::runtime_error("no VST3 plugin descriptions found at " + pluginFile.getFullPathName().toStdString());
    }

    juce::AudioPluginFormatManager manager;
    juce::addDefaultFormatsToManager(manager);
    juce::String error;
    auto instance = manager.createPluginInstance(*descriptions[0], sampleRate, blockSize, error);
    if (instance == nullptr) {
        throw std::runtime_error("failed to instantiate VST3: " + error.toStdString());
    }
    pluginName = descriptions[0]->name;
    return instance;
}

void writeWav(const std::string& outputPath, const juce::AudioBuffer<float>& buffer, double sampleRate) {
    juce::WavAudioFormat wavFormat;
    juce::File outputFile(outputPath);
    outputFile.deleteFile();
    std::unique_ptr<juce::OutputStream> outputStream(outputFile.createOutputStream().release());
    if (outputStream == nullptr) {
        throw std::runtime_error("failed to create output WAV: " + outputPath);
    }
    const auto writerOptions = juce::AudioFormatWriterOptions{}
        .withSampleRate(sampleRate)
        .withNumChannels(static_cast<unsigned int>(buffer.getNumChannels()))
        .withBitsPerSample(16);
    auto writer = wavFormat.createWriterFor(outputStream, writerOptions);
    if (writer == nullptr) {
        throw std::runtime_error("failed to create WAV writer");
    }
    if (!writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples())) {
        throw std::runtime_error("failed to write WAV samples");
    }
}

int renderProject(const RenderOptions& options) {
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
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
            + static_cast<int>(std::ceil(0.50 * options.sampleRate)));
    const auto events = midiEventsForProject(project, options.sampleRate);
    if (events.empty()) {
        throw std::runtime_error("project has no MIDI notes to render");
    }

    juce::String pluginName;
    auto plugin = loadPlugin(options.pluginPath, options.sampleRate, options.blockSize, pluginName);
    plugin->setPlayConfigDetails(0, 2, options.sampleRate, options.blockSize);
    plugin->prepareToPlay(options.sampleRate, options.blockSize);

    juce::AudioBuffer<float> output(2, totalSamples);
    output.clear();
    juce::AudioBuffer<float> blockBuffer(2, options.blockSize);
    std::size_t eventIndex = 0;
    int renderedSamples = 0;
    while (renderedSamples < totalSamples) {
        const int blockSamples = std::min(options.blockSize, totalSamples - renderedSamples);
        blockBuffer.setSize(2, blockSamples, false, false, true);
        blockBuffer.clear();
        juce::MidiBuffer midi;
        while (eventIndex < events.size() && events[eventIndex].samplePosition < renderedSamples + blockSamples) {
            const auto& event = events[eventIndex];
            const int offset = std::max(0, event.samplePosition - renderedSamples);
            midi.addEvent(
                event.noteOn
                    ? juce::MidiMessage::noteOn(1, event.pitch, static_cast<juce::uint8>(std::clamp(event.velocity, 1, 127)))
                    : juce::MidiMessage::noteOff(1, event.pitch),
                offset);
            ++eventIndex;
        }
        plugin->processBlock(blockBuffer, midi);
        for (int channel = 0; channel < output.getNumChannels(); ++channel) {
            output.copyFrom(channel, renderedSamples, blockBuffer, channel, 0, blockSamples);
        }
        renderedSamples += blockSamples;
    }
    plugin->releaseResources();

    writeWav(options.outputPath, output, options.sampleRate);

    float peak = 0.0f;
    for (int channel = 0; channel < output.getNumChannels(); ++channel) {
        peak = std::max(peak, output.getMagnitude(channel, 0, output.getNumSamples()));
    }
    if (peak <= 0.0f) {
        throw std::runtime_error("VST3 render produced silence");
    }

    std::cout
        << "{"
        << "\"schemaVersion\":\"musicgraph-vst3-offline-render/v1\","
        << "\"projectId\":" << jsonString(project.metadata.projectId) << ","
        << "\"pluginName\":" << jsonString(pluginName.toStdString()) << ","
        << "\"outputPath\":" << jsonString(options.outputPath) << ","
        << "\"sampleRate\":" << static_cast<int>(options.sampleRate) << ","
        << "\"tempoBpm\":" << musicgraph::engine::tempoBpmAtBeat(project, 0.0) << ","
        << "\"tempoSource\":" << jsonString(options.tempoBpmOverride.has_value() ? "override" : "project") << ","
        << "\"midiEvents\":" << events.size() << ","
        << "\"samples\":" << output.getNumSamples() << ","
        << "\"peak\":" << peak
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
