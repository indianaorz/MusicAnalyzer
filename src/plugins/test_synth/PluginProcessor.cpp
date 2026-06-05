#include "PluginProcessor.hpp"

#include <cmath>

MusicGraphTestSynthProcessor::MusicGraphTestSynthProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}

void MusicGraphTestSynthProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    juce::ignoreUnused(samplesPerBlock);
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    for (auto& voice : voices_) {
        voice = {};
    }
}

bool MusicGraphTestSynthProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo();
}

void MusicGraphTestSynthProcessor::noteOn(int note, float velocity) {
    auto* target = &voices_.front();
    for (auto& voice : voices_) {
        if (!voice.active) {
            target = &voice;
            break;
        }
    }

    const double frequency = juce::MidiMessage::getMidiNoteInHertz(note);
    target->active = true;
    target->note = note;
    target->phase = 0.0;
    target->phaseStep = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate_;
    target->gain = juce::jlimit(0.0f, 1.0f, velocity) * 0.18f;
}

void MusicGraphTestSynthProcessor::noteOff(int note) {
    for (auto& voice : voices_) {
        if (voice.active && voice.note == note) {
            voice.active = false;
        }
    }
}

void MusicGraphTestSynthProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    for (const auto metadata : midiMessages) {
        const auto message = metadata.getMessage();
        if (message.isNoteOn()) {
            noteOn(message.getNoteNumber(), message.getFloatVelocity());
        } else if (message.isNoteOff()) {
            noteOff(message.getNoteNumber());
        } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
            for (auto& voice : voices_) {
                voice.active = false;
            }
        }
    }

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample) {
        float mixed = 0.0f;
        for (auto& voice : voices_) {
            if (!voice.active) {
                continue;
            }
            mixed += static_cast<float>(std::sin(voice.phase)) * voice.gain;
            voice.phase += voice.phaseStep;
            if (voice.phase > 2.0 * juce::MathConstants<double>::pi) {
                voice.phase -= 2.0 * juce::MathConstants<double>::pi;
            }
        }

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel) {
            buffer.setSample(channel, sample, mixed);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new MusicGraphTestSynthProcessor();
}
