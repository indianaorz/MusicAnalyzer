#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <stdexcept>
#include <string>

namespace {

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error("check failed at line " + std::to_string(line) + ": " + expression);
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void testJuceMidiAndAudioBasics() {
    auto noteOn = juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(96));
    CHECK(noteOn.isNoteOn());
    CHECK(noteOn.getChannel() == 1);
    CHECK(noteOn.getNoteNumber() == 60);
    CHECK(noteOn.getVelocity() == 96);

    juce::MidiBuffer midi;
    midi.addEvent(noteOn, 32);
    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 96);

    int eventCount = 0;
    for (const auto metadata : midi) {
        CHECK(metadata.samplePosition >= 32);
        ++eventCount;
    }
    CHECK(eventCount == 2);

    juce::AudioBuffer<float> buffer(2, 256);
    buffer.clear();
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample) {
        const auto value = static_cast<float>(std::sin(static_cast<double>(sample) * 0.05));
        buffer.setSample(0, sample, value);
        buffer.setSample(1, sample, -value);
    }

    CHECK(buffer.getNumChannels() == 2);
    CHECK(buffer.getNumSamples() == 256);
    CHECK(std::abs(buffer.getSample(0, 10)) > 0.01f);
    CHECK(std::abs(buffer.getSample(1, 10) + buffer.getSample(0, 10)) < 0.000001f);
}

void testJuceDeviceAndPluginHostSurfaceCompiles() {
    auto midiInputs = juce::MidiInput::getAvailableDevices();
    for (const auto& device : midiInputs) {
        CHECK(device.identifier.isNotEmpty());
    }

    juce::AudioDeviceManager deviceManager;
    auto& deviceTypes = deviceManager.getAvailableDeviceTypes();
    (void)deviceTypes;

    juce::AudioPluginFormatManager pluginFormatManager;
    juce::addDefaultFormatsToManager(pluginFormatManager);

    bool sawVst3Format = false;
    for (int index = 0; index < pluginFormatManager.getNumFormats(); ++index) {
        auto* format = pluginFormatManager.getFormat(index);
        if (format != nullptr && format->getName().containsIgnoreCase("VST3")) {
            sawVst3Format = true;
        }
    }

#if JUCE_PLUGINHOST_VST3
    CHECK(sawVst3Format);
#endif
}

} // namespace

int main() {
    try {
        testJuceMidiAndAudioBasics();
        testJuceDeviceAndPluginHostSurfaceCompiles();
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("musicgraph_juce_smoke failed: ") + error.what());
    }
    return 0;
}
