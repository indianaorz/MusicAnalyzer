#include "domain/musicgraph.hpp"
#include "engine/sample_clock_transport.hpp"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Options {
    std::string pluginPath;
    std::string projectPath;
    std::string proposalPath;
    std::string loopSectionId;
    int durationMs = 160;
    std::optional<double> tempoBpmOverride;
    double gridSize = 0.25;
    double monitorRawBeat = 1.01;
    double monitorDurationBeats = 0.25;
    int monitorPitch = 72;
    int monitorVelocity = 96;
    bool injectMonitorNote = false;
    bool acceptProposal = false;
    bool allowNoAudioDevice = false;
};

struct BeatMidiEvent {
    double beat = 0.0;
    int pitch = 60;
    int velocity = 100;
    bool noteOn = true;
};

struct SampleMidiEvent {
    int samplePosition = 0;
    int pitch = 60;
    int velocity = 100;
    bool noteOn = true;
};

struct ProjectPlayback {
    std::string projectId;
    std::vector<BeatMidiEvent> beatEvents;
    std::vector<musicgraph::TempoMapEntry> tempoMap{{0.0, 120.0}};
    std::optional<musicgraph::LoopRange> loop;
    int proposalAuditionNotes = 0;
    int proposalAcceptedNotes = 0;
    int acceptedProposalProvenanceLinks = 0;
    std::string proposalId;
    bool injectedMonitorNote = false;
    double monitorScheduledBeat = 0.0;
    double monitorScheduledAbsoluteBeat = 0.0;
    double monitorTriggerOffsetBeats = 0.0;
};

void printUsage() {
    std::cerr
        << "usage: musicgraph_vst3_device_smoke --plugin <plugin.vst3> "
        << "[--project <project.graph.json>] [--proposal <proposal.pending.json>] [--loop-section <section-id>] "
        << "[--inject-monitor-note] [--accept-proposal] [--duration-ms 160] [--tempo <override-bpm>] [--grid 0.25] "
        << "[--monitor-raw-beat 1.01] [--allow-no-audio-device]\n";
}

std::string requireValue(int& index, int argc, char** argv, const char* name) {
    if (index + 1 >= argc) {
        throw std::invalid_argument(std::string("missing value for ") + name);
    }
    return argv[++index];
}

Options parseArgs(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        if (arg == "--plugin") {
            options.pluginPath = requireValue(index, argc, argv, "--plugin");
        } else if (arg == "--project") {
            options.projectPath = requireValue(index, argc, argv, "--project");
        } else if (arg == "--proposal") {
            options.proposalPath = requireValue(index, argc, argv, "--proposal");
        } else if (arg == "--loop-section") {
            options.loopSectionId = requireValue(index, argc, argv, "--loop-section");
        } else if (arg == "--duration-ms") {
            options.durationMs = std::stoi(requireValue(index, argc, argv, "--duration-ms"));
        } else if (arg == "--tempo") {
            options.tempoBpmOverride = std::stod(requireValue(index, argc, argv, "--tempo"));
        } else if (arg == "--grid") {
            options.gridSize = std::stod(requireValue(index, argc, argv, "--grid"));
        } else if (arg == "--monitor-raw-beat") {
            options.monitorRawBeat = std::stod(requireValue(index, argc, argv, "--monitor-raw-beat"));
        } else if (arg == "--monitor-duration-beats") {
            options.monitorDurationBeats = std::stod(requireValue(index, argc, argv, "--monitor-duration-beats"));
        } else if (arg == "--monitor-pitch") {
            options.monitorPitch = std::stoi(requireValue(index, argc, argv, "--monitor-pitch"));
        } else if (arg == "--monitor-velocity") {
            options.monitorVelocity = std::stoi(requireValue(index, argc, argv, "--monitor-velocity"));
        } else if (arg == "--inject-monitor-note") {
            options.injectMonitorNote = true;
        } else if (arg == "--accept-proposal") {
            options.acceptProposal = true;
        } else if (arg == "--allow-no-audio-device") {
            options.allowNoAudioDevice = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            std::exit(0);
        } else {
            throw std::invalid_argument("unknown argument: " + arg);
        }
    }
    if (options.pluginPath.empty()) {
        throw std::invalid_argument("--plugin is required");
    }
    if (options.durationMs < 0 || options.durationMs > 5000) {
        throw std::invalid_argument("--duration-ms must be between 0 and 5000");
    }
    if (options.tempoBpmOverride.has_value()
            && (!std::isfinite(*options.tempoBpmOverride) || *options.tempoBpmOverride <= 0.0)) {
        throw std::invalid_argument("--tempo must be positive");
    }
    if (!std::isfinite(options.gridSize) || options.gridSize <= 0.0) {
        throw std::invalid_argument("--grid must be positive");
    }
    if (!std::isfinite(options.monitorRawBeat)) {
        throw std::invalid_argument("--monitor-raw-beat must be finite");
    }
    if (!std::isfinite(options.monitorDurationBeats) || options.monitorDurationBeats <= 0.0) {
        throw std::invalid_argument("--monitor-duration-beats must be positive");
    }
    if (options.monitorPitch < 0 || options.monitorPitch > 127) {
        throw std::invalid_argument("--monitor-pitch must be 0..127");
    }
    if (options.monitorVelocity < 1 || options.monitorVelocity > 127) {
        throw std::invalid_argument("--monitor-velocity must be 1..127");
    }
    if (!options.loopSectionId.empty() && options.projectPath.empty()) {
        throw std::invalid_argument("--loop-section requires --project");
    }
    if (!options.proposalPath.empty() && options.projectPath.empty()) {
        throw std::invalid_argument("--proposal requires --project");
    }
    if (options.acceptProposal && options.proposalPath.empty()) {
        throw std::invalid_argument("--accept-proposal requires --proposal");
    }
    if (options.injectMonitorNote && (options.projectPath.empty() || options.loopSectionId.empty())) {
        throw std::invalid_argument("--inject-monitor-note requires --project and --loop-section");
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

const musicgraph::InstrumentRoleTrack* findTrack(const musicgraph::ProjectState& project, const std::string& trackId) {
    for (const auto& track : project.tracks) {
        if (track.id == trackId) {
            return &track;
        }
    }
    return nullptr;
}

bool isVst3Track(const musicgraph::InstrumentRoleTrack& track) {
    return track.instrumentSlotId.rfind("instrument:vst3:", 0) == 0;
}

const musicgraph::Section* findSection(const musicgraph::ProjectState& project, const std::string& sectionId) {
    for (const auto& section : project.sections) {
        if (section.id == sectionId) {
            return &section;
        }
    }
    return nullptr;
}

const musicgraph::InstrumentRoleTrack* findFirstVst3TrackInSection(
    const musicgraph::ProjectState& project,
    const std::string& sectionId) {
    for (const auto& track : project.tracks) {
        if (track.sectionId == sectionId && isVst3Track(track)) {
            return &track;
        }
    }
    return nullptr;
}

ProjectPlayback loadProjectPlayback(const Options& options) {
    ProjectPlayback playback;
    if (options.projectPath.empty()) {
        if (options.tempoBpmOverride.has_value()) {
            playback.tempoMap = {{0.0, *options.tempoBpmOverride}};
        }
        playback.beatEvents.push_back({0.0, 60, 100, true});
        playback.beatEvents.push_back({0.20, 60, 0, false});
        return playback;
    }

    auto project = musicgraph::parseProjectGraphJson(readTextFile(options.projectPath));
    if (options.tempoBpmOverride.has_value()) {
        project.tempoMap = {{0.0, *options.tempoBpmOverride}};
    }
    auto mutableProject = project;
    const auto issues = musicgraph::validateProjectState(project);
    if (!issues.empty()) {
        throw std::runtime_error("project graph is invalid: " + issues.front().message);
    }

    playback.projectId = project.metadata.projectId;
    playback.tempoMap = project.tempoMap;
    if (!options.loopSectionId.empty()) {
        const auto* section = findSection(project, options.loopSectionId);
        if (section == nullptr) {
            throw std::runtime_error("loop section not found: " + options.loopSectionId);
        }
        if (section->loop.endBeat <= section->loop.startBeat) {
            throw std::runtime_error("loop section has invalid bounds: " + options.loopSectionId);
        }
        playback.loop = section->loop;
    }

    for (const auto& clip : project.clips) {
        const auto* track = findTrack(project, clip.trackId);
        if (track == nullptr || !isVst3Track(*track)) {
            continue;
        }
        auto addNote = [&](const musicgraph::NoteEvent& note) {
            playback.beatEvents.push_back({note.startBeat, note.pitch, note.velocity, true});
            playback.beatEvents.push_back({note.startBeat + note.durationBeats, note.pitch, 0, false});
        };
        for (const auto& note : clip.notes) {
            addNote(note);
        }
        for (const auto& takeLane : clip.takeLanes) {
            if (!takeLane.active) {
                continue;
            }
            for (const auto& note : takeLane.notes) {
                addNote(note);
            }
        }
    }

    if (!options.proposalPath.empty()) {
        auto proposal = musicgraph::parseProposalJson(readTextFile(options.proposalPath));
        musicgraph::validatePendingProposalImport(
            project,
            proposal,
            options.loopSectionId.empty() ? proposal.sectionId : options.loopSectionId,
            proposal.trackId,
            proposal.instrumentRole);
        musicgraph::addPendingProposal(mutableProject, proposal);
        const auto* proposalTrack = findTrack(mutableProject, proposal.trackId);
        if (proposalTrack == nullptr || !isVst3Track(*proposalTrack)) {
            throw std::runtime_error("proposal target track is not a VST3 track: " + proposal.trackId);
        }

        if (options.acceptProposal) {
            auto accepted = musicgraph::acceptProposalIntoProject(mutableProject, proposal.id);
            for (const auto& note : accepted.committedNotes) {
                playback.beatEvents.push_back({note.startBeat, note.pitch, note.velocity, true});
                playback.beatEvents.push_back({note.startBeat + note.durationBeats, note.pitch, 0, false});
                ++playback.proposalAcceptedNotes;
                if (std::find(note.provenanceIds.begin(), note.provenanceIds.end(), proposal.id) != note.provenanceIds.end()) {
                    ++playback.acceptedProposalProvenanceLinks;
                }
            }
            if (playback.proposalAcceptedNotes == 0) {
                throw std::runtime_error("proposal produced no accepted notes: " + proposal.id);
            }
            if (playback.acceptedProposalProvenanceLinks != playback.proposalAcceptedNotes) {
                throw std::runtime_error("accepted proposal notes did not preserve proposal provenance: " + proposal.id);
            }
            const auto acceptedIssues = musicgraph::validateProjectState(mutableProject);
            if (!acceptedIssues.empty()) {
                throw std::runtime_error("project graph invalid after accepting proposal: " + acceptedIssues.front().message);
            }
        } else {
            musicgraph::auditionProposal(mutableProject, proposal.id);
            const auto scheduled = musicgraph::scheduledProposalNotesForLoopWindow(
                mutableProject,
                proposal.id,
                playback.loop.has_value() ? playback.loop->startBeat : 0.0,
                playback.loop.has_value() ? playback.loop->startBeat : 0.0);
            for (const auto& note : scheduled) {
                playback.beatEvents.push_back({note.startBeat, note.pitch, note.velocity, true});
                playback.beatEvents.push_back({note.startBeat + note.durationBeats, note.pitch, 0, false});
                ++playback.proposalAuditionNotes;
            }
            if (playback.proposalAuditionNotes == 0) {
                throw std::runtime_error("proposal produced no auditionable notes: " + proposal.id);
            }
        }
        playback.proposalId = proposal.id;
    }

    if (options.injectMonitorNote) {
        const auto* track = findFirstVst3TrackInSection(project, options.loopSectionId);
        if (track == nullptr) {
            throw std::runtime_error("monitor injection requires a VST3 track in loop section: " + options.loopSectionId);
        }
        auto transport = musicgraph::createLoopTransport(project, options.loopSectionId, track->id, options.gridSize);
        transport.absoluteBeat = options.monitorRawBeat;
        auto monitor = musicgraph::scheduleQuantizedMonitorNote(
            project,
            transport,
            options.monitorPitch,
            options.monitorVelocity,
            options.monitorRawBeat);
        playback.beatEvents.push_back({
            monitor.scheduledBeat,
            monitor.pitch,
            monitor.velocity,
            true
        });
        playback.beatEvents.push_back({
            monitor.scheduledBeat + options.monitorDurationBeats,
            monitor.pitch,
            0,
            false
        });
        playback.injectedMonitorNote = true;
        playback.monitorScheduledBeat = monitor.scheduledBeat;
        playback.monitorScheduledAbsoluteBeat = monitor.scheduledAbsoluteBeat;
        playback.monitorTriggerOffsetBeats = monitor.triggerOffsetBeats;
    }

    if (playback.beatEvents.empty()) {
        throw std::runtime_error("project has no VST3-track MIDI notes for device playback");
    }
    std::sort(playback.beatEvents.begin(), playback.beatEvents.end(), [](const BeatMidiEvent& left, const BeatMidiEvent& right) {
        if (left.beat != right.beat) {
            return left.beat < right.beat;
        }
        return left.noteOn && !right.noteOn;
    });
    return playback;
}

double playbackTempoBpmAtStart(const ProjectPlayback& playback) {
    musicgraph::ProjectState timingProject;
    timingProject.tempoMap = playback.tempoMap;
    return musicgraph::engine::tempoBpmAtBeat(timingProject, 0.0);
}

std::vector<SampleMidiEvent> sampleEventsForPlayback(
    const ProjectPlayback& playback,
    double sampleRate,
    int durationMs) {
    std::vector<SampleMidiEvent> events;
    const int durationSamples = std::max(1, static_cast<int>(std::ceil(static_cast<double>(durationMs) * sampleRate / 1000.0)));
    musicgraph::ProjectState timingProject;
    timingProject.tempoMap = playback.tempoMap;

    auto addEventAtBeat = [&](const BeatMidiEvent& event, double beat) {
        const int sample = musicgraph::engine::samplePositionForBeat(timingProject, beat, sampleRate);
        if (sample <= durationSamples) {
            events.push_back({sample, event.pitch, event.velocity, event.noteOn});
        }
    };

    if (!playback.loop.has_value()) {
        events.reserve(playback.beatEvents.size());
        for (const auto& event : playback.beatEvents) {
            addEventAtBeat(event, event.beat);
        }
    } else {
        const auto loop = *playback.loop;
        const double loopLength = loop.endBeat - loop.startBeat;
        for (double loopOffset = 0.0;
                musicgraph::engine::samplePositionForBeat(timingProject, loopOffset, sampleRate) <= durationSamples;
                loopOffset += loopLength) {
            for (const auto& event : playback.beatEvents) {
                if (event.beat < loop.startBeat || event.beat > loop.endBeat) {
                    continue;
                }
                addEventAtBeat(event, loopOffset + (event.beat - loop.startBeat));
            }
        }
    }
    std::sort(events.begin(), events.end(), [](const SampleMidiEvent& left, const SampleMidiEvent& right) {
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

std::unique_ptr<juce::AudioPluginInstance> loadPlugin(const std::string& pluginPath, juce::String& pluginName) {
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
    auto instance = manager.createPluginInstance(*descriptions[0], 44100.0, 512, error);
    if (instance == nullptr) {
        throw std::runtime_error("failed to instantiate VST3: " + error.toStdString());
    }
    pluginName = descriptions[0]->name;
    return instance;
}

class Vst3Callback final : public juce::AudioIODeviceCallback {
public:
    Vst3Callback(juce::AudioPluginInstance& plugin, std::vector<SampleMidiEvent> events)
        : plugin_(plugin), events_(std::move(events)) {}

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
        sampleRate_ = device != nullptr && device->getCurrentSampleRate() > 0.0
            ? device->getCurrentSampleRate()
            : 44100.0;
        blockSize_ = device != nullptr && device->getCurrentBufferSizeSamples() > 0
            ? device->getCurrentBufferSizeSamples()
            : 512;
        plugin_.setPlayConfigDetails(0, 2, sampleRate_, blockSize_);
        plugin_.prepareToPlay(sampleRate_, blockSize_);
        absoluteSample_ = 0;
        eventIndex_ = 0;
        callbackCount_ = 0;
        generatedSamples_ = 0;
        deliveredMidiEvents_ = 0;
        peak_ = 0.0f;
        blockBuffer_.setSize(2, blockSize_);
    }

    void audioDeviceStopped() override {
        plugin_.releaseResources();
    }

    void audioDeviceIOCallbackWithContext(
        const float* const* inputChannelData,
        int numInputChannels,
        float* const* outputChannelData,
        int numOutputChannels,
        int numSamples,
        const juce::AudioIODeviceCallbackContext& context) override {
        juce::ignoreUnused(inputChannelData, numInputChannels, context);
        ++callbackCount_;

        blockBuffer_.setSize(2, numSamples, false, false, true);
        blockBuffer_.clear();

        juce::MidiBuffer midi;
        while (eventIndex_ < events_.size() && events_[eventIndex_].samplePosition < absoluteSample_ + numSamples) {
            const auto& event = events_[eventIndex_];
            const int offset = std::max(0, event.samplePosition - absoluteSample_);
            midi.addEvent(
                event.noteOn
                    ? juce::MidiMessage::noteOn(1, event.pitch, static_cast<juce::uint8>(std::clamp(event.velocity, 1, 127)))
                    : juce::MidiMessage::noteOff(1, event.pitch),
                offset);
            ++eventIndex_;
            ++deliveredMidiEvents_;
        }

        plugin_.processBlock(blockBuffer_, midi);

        for (int sample = 0; sample < numSamples; ++sample) {
            float mixed = 0.0f;
            for (int channel = 0; channel < blockBuffer_.getNumChannels(); ++channel) {
                mixed = std::max(mixed, std::abs(blockBuffer_.getSample(channel, sample)));
            }
            peak_ = std::max(peak_.load(), mixed);
        }

        for (int channel = 0; channel < numOutputChannels; ++channel) {
            if (outputChannelData[channel] == nullptr) {
                continue;
            }
            if (channel < blockBuffer_.getNumChannels()) {
                std::copy(
                    blockBuffer_.getReadPointer(channel),
                    blockBuffer_.getReadPointer(channel) + numSamples,
                    outputChannelData[channel]);
            } else {
                std::fill(outputChannelData[channel], outputChannelData[channel] + numSamples, 0.0f);
            }
        }

        absoluteSample_ += numSamples;
        generatedSamples_ += numSamples;
    }

    int callbackCount() const { return callbackCount_.load(); }
    int generatedSamples() const { return generatedSamples_.load(); }
    int deliveredMidiEvents() const { return deliveredMidiEvents_.load(); }
    float peak() const { return peak_.load(); }

private:
    juce::AudioPluginInstance& plugin_;
    std::vector<SampleMidiEvent> events_;
    juce::AudioBuffer<float> blockBuffer_;
    double sampleRate_ = 44100.0;
    int blockSize_ = 512;
    int absoluteSample_ = 0;
    std::size_t eventIndex_ = 0;
    std::atomic<int> callbackCount_{0};
    std::atomic<int> generatedSamples_{0};
    std::atomic<int> deliveredMidiEvents_{0};
    std::atomic<float> peak_{0.0f};
};

int runSmoke(const Options& options) {
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto playback = loadProjectPlayback(options);

    juce::String pluginName;
    auto plugin = loadPlugin(options.pluginPath, pluginName);

    juce::AudioDeviceManager manager;
    const juce::String error = manager.initialiseWithDefaultDevices(0, 2);
    if (error.isNotEmpty()) {
        if (!options.allowNoAudioDevice) {
            throw std::runtime_error("failed to initialise default JUCE audio output: " + error.toStdString());
        }
        std::cout
            << "{"
            << "\"schemaVersion\":\"musicgraph-vst3-device-smoke/v1\","
            << "\"pluginLoaded\":true,"
            << "\"pluginName\":" << jsonString(pluginName.toStdString()) << ","
            << "\"projectId\":" << jsonString(playback.projectId) << ","
            << "\"midiEvents\":" << playback.beatEvents.size() << ","
            << "\"looped\":" << (playback.loop.has_value() ? "true" : "false") << ","
            << "\"proposalId\":" << jsonString(playback.proposalId) << ","
            << "\"proposalAuditionNotes\":" << playback.proposalAuditionNotes << ","
            << "\"proposalAcceptedNotes\":" << playback.proposalAcceptedNotes << ","
            << "\"acceptedProposalProvenanceLinks\":" << playback.acceptedProposalProvenanceLinks << ","
            << "\"injectedMonitorNote\":" << (playback.injectedMonitorNote ? "true" : "false") << ","
            << "\"monitorScheduledBeat\":" << playback.monitorScheduledBeat << ","
            << "\"monitorTriggerOffsetBeats\":" << playback.monitorTriggerOffsetBeats << ","
            << "\"tempoBpm\":" << playbackTempoBpmAtStart(playback) << ","
            << "\"tempoSource\":" << jsonString(options.tempoBpmOverride.has_value() ? "override" : "project") << ","
            << "\"audioOpened\":false,"
            << "\"audioError\":" << jsonString(error.toStdString())
            << "}\n";
        return 0;
    }

    auto* device = manager.getCurrentAudioDevice();
    const double sampleRate = device != nullptr ? device->getCurrentSampleRate() : 44100.0;
    const int bufferSize = device != nullptr ? device->getCurrentBufferSizeSamples() : 0;
    auto sampleEvents = sampleEventsForPlayback(playback, sampleRate, options.durationMs);
    const auto scheduledMidiEvents = sampleEvents.size();

    Vst3Callback callback(*plugin, std::move(sampleEvents));
    manager.addAudioCallback(&callback);
    if (options.durationMs > 0) {
        juce::Thread::sleep(options.durationMs);
    }
    manager.removeAudioCallback(&callback);

    const std::string deviceName = device != nullptr ? device->getName().toStdString() : "";
    const int outputChannels = device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 0;

    if (callback.callbackCount() <= 0 || callback.generatedSamples() <= 0 || callback.peak() <= 0.0f) {
        throw std::runtime_error("VST3 device callback did not produce plugin audio");
    }
    if (callback.deliveredMidiEvents() <= 0) {
        throw std::runtime_error("VST3 device callback did not deliver MIDI events");
    }
    if (playback.loop.has_value() && scheduledMidiEvents <= playback.beatEvents.size()) {
        throw std::runtime_error("looped VST3 device smoke did not schedule repeated MIDI events");
    }
    if (options.injectMonitorNote && !playback.injectedMonitorNote) {
        throw std::runtime_error("VST3 device smoke did not inject a monitor note");
    }
    if (options.acceptProposal && playback.proposalAcceptedNotes <= 0) {
        throw std::runtime_error("VST3 device smoke did not schedule accepted proposal notes");
    }

    std::cout
        << "{"
        << "\"schemaVersion\":\"musicgraph-vst3-device-smoke/v1\","
        << "\"pluginLoaded\":true,"
        << "\"pluginName\":" << jsonString(pluginName.toStdString()) << ","
        << "\"projectId\":" << jsonString(playback.projectId) << ","
        << "\"midiEvents\":" << playback.beatEvents.size() << ","
        << "\"scheduledMidiEvents\":" << scheduledMidiEvents << ","
        << "\"deliveredMidiEvents\":" << callback.deliveredMidiEvents() << ","
        << "\"looped\":" << (playback.loop.has_value() ? "true" : "false") << ","
        << "\"proposalId\":" << jsonString(playback.proposalId) << ","
        << "\"proposalAuditionNotes\":" << playback.proposalAuditionNotes << ","
        << "\"proposalAcceptedNotes\":" << playback.proposalAcceptedNotes << ","
        << "\"acceptedProposalProvenanceLinks\":" << playback.acceptedProposalProvenanceLinks << ","
        << "\"injectedMonitorNote\":" << (playback.injectedMonitorNote ? "true" : "false") << ","
        << "\"monitorScheduledBeat\":" << playback.monitorScheduledBeat << ","
        << "\"monitorScheduledAbsoluteBeat\":" << playback.monitorScheduledAbsoluteBeat << ","
        << "\"monitorTriggerOffsetBeats\":" << playback.monitorTriggerOffsetBeats << ","
        << "\"tempoBpm\":" << playbackTempoBpmAtStart(playback) << ","
        << "\"tempoSource\":" << jsonString(options.tempoBpmOverride.has_value() ? "override" : "project") << ","
        << "\"audioOpened\":true,"
        << "\"deviceName\":" << jsonString(deviceName) << ","
        << "\"outputChannels\":" << outputChannels << ","
        << "\"sampleRate\":" << sampleRate << ","
        << "\"bufferSize\":" << bufferSize << ","
        << "\"audioCallbacks\":" << callback.callbackCount() << ","
        << "\"generatedSamples\":" << callback.generatedSamples() << ","
        << "\"peak\":" << callback.peak()
        << "}\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return runSmoke(parseArgs(argc, argv));
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        printUsage();
        return 1;
    }
}
