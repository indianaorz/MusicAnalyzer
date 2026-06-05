#include "engine/midi_capture_bridge.hpp"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using MidiQueue = musicgraph::engine::BoundedRealtimeQueue<512>;

struct Options {
    int durationMs = 120;
    bool injectTestNote = false;
    bool allowNoAudioDevice = false;
};

void printUsage() {
    std::cerr << "usage: musicgraph_juce_device_smoke [--duration-ms 120] [--inject-test-note] [--allow-no-audio-device]\n";
}

Options parseArgs(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        if (arg == "--duration-ms") {
            if (index + 1 >= argc) {
                throw std::invalid_argument("missing value for --duration-ms");
            }
            options.durationMs = std::stoi(argv[++index]);
        } else if (arg == "--inject-test-note") {
            options.injectTestNote = true;
        } else if (arg == "--allow-no-audio-device") {
            options.allowNoAudioDevice = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            std::exit(0);
        } else {
            throw std::invalid_argument("unknown argument: " + arg);
        }
    }
    if (options.durationMs < 0 || options.durationMs > 5000) {
        throw std::invalid_argument("--duration-ms must be between 0 and 5000");
    }
    return options;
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

class SmokeToneCallback final : public juce::AudioIODeviceCallback {
public:
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
        sampleRate_ = device != nullptr && device->getCurrentSampleRate() > 0.0
            ? device->getCurrentSampleRate()
            : 44100.0;
        callbackCount_ = 0;
        generatedSamples_ = 0;
        peak_ = 0.0f;
        phase_ = 0.0;
    }

    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext(
        const float* const* inputChannelData,
        int numInputChannels,
        float* const* outputChannelData,
        int numOutputChannels,
        int numSamples,
        const juce::AudioIODeviceCallbackContext& context) override {
        juce::ignoreUnused(inputChannelData, numInputChannels, context);
        ++callbackCount_;
        const auto phaseStep = 2.0 * juce::MathConstants<double>::pi * 440.0 / sampleRate_;
        for (int sample = 0; sample < numSamples; ++sample) {
            const auto value = static_cast<float>(std::sin(phase_) * 0.04);
            peak_ = std::max(peak_.load(), std::abs(value));
            phase_ += phaseStep;
            if (phase_ > 2.0 * juce::MathConstants<double>::pi) {
                phase_ -= 2.0 * juce::MathConstants<double>::pi;
            }
            for (int channel = 0; channel < numOutputChannels; ++channel) {
                if (outputChannelData[channel] != nullptr) {
                    outputChannelData[channel][sample] = value;
                }
            }
        }
        generatedSamples_ += numSamples;
    }

    int callbackCount() const { return callbackCount_.load(); }
    int generatedSamples() const { return generatedSamples_.load(); }
    float peak() const { return peak_.load(); }

private:
    double sampleRate_ = 44100.0;
    double phase_ = 0.0;
    std::atomic<int> callbackCount_{0};
    std::atomic<int> generatedSamples_{0};
    std::atomic<float> peak_{0.0f};
};

class SmokeMidiCallback final : public juce::MidiInputCallback {
public:
    SmokeMidiCallback(MidiQueue& captureQueue, MidiQueue& monitorQueue)
        : captureQueue_(captureQueue), monitorQueue_(monitorQueue) {}

    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override {
        juce::ignoreUnused(source);
        ++messageCount_;
        if (message.isNoteOn()) {
            ++noteOnCount_;
        }
        if (message.getRawDataSize() > 3) {
            ++ignoredLongMessageCount_;
            return;
        }

        const auto* data = message.getRawData();
        if (data == nullptr || message.getRawDataSize() == 0) {
            ++ignoredLongMessageCount_;
            return;
        }

        const int status = data[0];
        const int data1 = message.getRawDataSize() > 1 ? data[1] : 0;
        const int data2 = message.getRawDataSize() > 2 ? data[2] : 0;
        const auto packed = musicgraph::engine::packMidiShortMessage(status, data1, data2);
        const auto event = musicgraph::engine::makeMidiShortRealtimeEvent(0, packed, message.getTimeStamp());
        if (!captureQueue_.tryPush(event)) {
            ++captureDroppedPushCount_;
        }
        if (!monitorQueue_.tryPush(event)) {
            ++monitorDroppedPushCount_;
        }
    }

    int messageCount() const { return messageCount_.load(); }
    int noteOnCount() const { return noteOnCount_.load(); }
    int ignoredLongMessageCount() const { return ignoredLongMessageCount_.load(); }
    int captureDroppedPushCount() const { return captureDroppedPushCount_.load(); }
    int monitorDroppedPushCount() const { return monitorDroppedPushCount_.load(); }

private:
    MidiQueue& captureQueue_;
    MidiQueue& monitorQueue_;
    std::atomic<int> messageCount_{0};
    std::atomic<int> noteOnCount_{0};
    std::atomic<int> ignoredLongMessageCount_{0};
    std::atomic<int> captureDroppedPushCount_{0};
    std::atomic<int> monitorDroppedPushCount_{0};
};

void injectTestNotePair(SmokeMidiCallback& midiCallback) {
    auto noteOn = juce::MidiMessage::noteOn(1, 40, static_cast<juce::uint8>(92));
    noteOn.setTimeStamp(1.01);
    midiCallback.handleIncomingMidiMessage(nullptr, noteOn);

    auto noteOff = juce::MidiMessage::noteOff(1, 40);
    noteOff.setTimeStamp(1.37);
    midiCallback.handleIncomingMidiMessage(nullptr, noteOff);
}

int runSmoke(const Options& options) {
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    juce::AudioDeviceManager manager;
    juce::OwnedArray<juce::AudioIODeviceType> deviceTypes;
    manager.createAudioDeviceTypes(deviceTypes);
    const auto midiInputs = juce::MidiInput::getAvailableDevices();
    MidiQueue captureQueue;
    MidiQueue monitorQueue;
    SmokeMidiCallback midiCallback(captureQueue, monitorQueue);
    musicgraph::ProjectState rawCaptureProject = musicgraph::createCheckpointProject();
    bool midiOpened = false;
    juce::MidiDeviceInfo openedMidiInput;
    if (!midiInputs.isEmpty()) {
        openedMidiInput = midiInputs[0];
        manager.setMidiInputDeviceEnabled(openedMidiInput.identifier, true);
        manager.addMidiInputDeviceCallback(openedMidiInput.identifier, &midiCallback);
        midiOpened = manager.isMidiInputDeviceEnabled(openedMidiInput.identifier);
    }

    const juce::String error = manager.initialiseWithDefaultDevices(0, 2);
    if (error.isNotEmpty()) {
        if (midiOpened) {
            manager.removeMidiInputDeviceCallback(openedMidiInput.identifier, &midiCallback);
        }
        if (!options.allowNoAudioDevice) {
            throw std::runtime_error("failed to initialise default JUCE audio output: " + error.toStdString());
        }
        std::cout
            << "{"
            << "\"schemaVersion\":\"musicgraph-juce-device-smoke/v1\","
            << "\"audioOpened\":false,"
            << "\"audioError\":" << jsonString(error.toStdString()) << ","
            << "\"audioDeviceTypes\":" << deviceTypes.size() << ","
            << "\"midiInputs\":" << midiInputs.size() << ","
            << "\"midiOpened\":" << (midiOpened ? "true" : "false") << ","
            << "\"midiMessages\":" << midiCallback.messageCount() << ","
            << "\"midiNoteOnMessages\":" << midiCallback.noteOnCount() << ","
            << "\"midiInjectedTestNote\":" << (options.injectTestNote ? "true" : "false") << ","
            << "\"midiShortMessagesQueued\":0,"
            << "\"midiRawEventsCaptured\":0,"
            << "\"midiCommittedNotes\":0,"
            << "\"midiMonitorNotesScheduled\":0,"
            << "\"midiIgnoredEvents\":0,"
            << "\"midiQueueDroppedEvents\":" << captureQueue.droppedCount() + monitorQueue.droppedCount()
            << "}\n";
        return 0;
    }

    SmokeToneCallback callback;
    manager.addAudioCallback(&callback);
    if (options.injectTestNote) {
        injectTestNotePair(midiCallback);
    }
    if (options.durationMs > 0) {
        juce::Thread::sleep(options.durationMs);
    }
    manager.removeAudioCallback(&callback);
    if (midiOpened) {
        manager.removeMidiInputDeviceCallback(openedMidiInput.identifier, &midiCallback);
    }
    auto monitorTransport = musicgraph::createLoopTransport(rawCaptureProject, "section:a", "track:bass", 0.25);
    monitorTransport.absoluteBeat = options.injectTestNote ? 1.01 : 0.0;
    const auto monitorDrain = musicgraph::engine::drainMidiNoteOnsToMonitorNotes(
        monitorQueue,
        rawCaptureProject,
        monitorTransport);
    musicgraph::engine::MidiRawNoteCommitter midiCommitter;
    const auto midiDrain = midiCommitter.drainQueuedMidiNotesIntoProject(
        captureQueue,
        rawCaptureProject,
        "section:a",
        "track:bass",
        0.25);

    auto* device = manager.getCurrentAudioDevice();
    const std::string deviceName = device != nullptr ? device->getName().toStdString() : "";
    const int outputChannels = device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 0;
    const double sampleRate = device != nullptr ? device->getCurrentSampleRate() : 0.0;
    const int bufferSize = device != nullptr ? device->getCurrentBufferSizeSamples() : 0;

    if (callback.callbackCount() <= 0 || callback.generatedSamples() <= 0 || callback.peak() <= 0.0f) {
        throw std::runtime_error("JUCE audio callback did not produce samples");
    }
    if (options.injectTestNote && midiDrain.committedNotes <= 0) {
        throw std::runtime_error("injected JUCE MIDI note did not commit through safe-thread bridge");
    }
    if (options.injectTestNote && monitorDrain.scheduledMonitorNotes <= 0) {
        throw std::runtime_error("injected JUCE MIDI note did not schedule monitor playback through safe-thread bridge");
    }

    std::cout
        << "{"
        << "\"schemaVersion\":\"musicgraph-juce-device-smoke/v1\","
        << "\"audioOpened\":true,"
        << "\"deviceName\":" << jsonString(deviceName) << ","
        << "\"outputChannels\":" << outputChannels << ","
        << "\"sampleRate\":" << sampleRate << ","
        << "\"bufferSize\":" << bufferSize << ","
        << "\"audioCallbacks\":" << callback.callbackCount() << ","
        << "\"generatedSamples\":" << callback.generatedSamples() << ","
        << "\"peak\":" << callback.peak() << ","
        << "\"audioDeviceTypes\":" << deviceTypes.size() << ","
        << "\"midiInputs\":" << midiInputs.size() << ","
        << "\"midiOpened\":" << (midiOpened ? "true" : "false") << ","
        << "\"midiInputName\":" << jsonString(openedMidiInput.name.toStdString()) << ","
        << "\"midiMessages\":" << midiCallback.messageCount() << ","
        << "\"midiNoteOnMessages\":" << midiCallback.noteOnCount() << ","
        << "\"midiInjectedTestNote\":" << (options.injectTestNote ? "true" : "false") << ","
        << "\"midiShortMessagesQueued\":" << midiDrain.consumedEvents << ","
        << "\"midiRawEventsCaptured\":" << midiDrain.capturedRawEvents << ","
        << "\"midiCommittedNotes\":" << midiDrain.committedNotes << ","
        << "\"midiMonitorNotesScheduled\":" << monitorDrain.scheduledMonitorNotes << ","
        << "\"firstMonitorScheduledBeat\":"
        << (monitorDrain.monitorNotes.empty() ? 0.0 : monitorDrain.monitorNotes.front().scheduledBeat) << ","
        << "\"firstMonitorTriggerOffsetBeats\":"
        << (monitorDrain.monitorNotes.empty() ? 0.0 : monitorDrain.monitorNotes.front().triggerOffsetBeats) << ","
        << "\"midiPendingNoteOns\":" << midiDrain.pendingNoteOns << ","
        << "\"midiOrphanedNoteOffs\":" << midiDrain.orphanedNoteOffs << ","
        << "\"midiIgnoredEvents\":" << midiDrain.ignoredEvents + monitorDrain.ignoredEvents + midiCallback.ignoredLongMessageCount() << ","
        << "\"midiQueueDroppedEvents\":"
        << midiDrain.droppedEvents + monitorDrain.droppedEvents
            + static_cast<std::size_t>(midiCallback.captureDroppedPushCount())
            + static_cast<std::size_t>(midiCallback.monitorDroppedPushCount())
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
