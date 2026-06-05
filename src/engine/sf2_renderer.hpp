#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace musicgraph::engine {

struct Sf2PresetHeader {
    std::string name;
    int preset = 0;
    int bank = 0;
    int bagIndex = 0;
};

struct Sf2InstrumentHeader {
    std::string name;
    int bagIndex = 0;
};

struct Sf2Bag {
    int generatorIndex = 0;
    int modulatorIndex = 0;
};

struct Sf2Generator {
    int oper = 0;
    std::uint16_t amount = 0;
};

struct Sf2SampleHeader {
    std::string name;
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint32_t startLoop = 0;
    std::uint32_t endLoop = 0;
    std::uint32_t sampleRate = 0;
    int originalPitch = 60;
    int pitchCorrection = 0;
    int sampleLink = 0;
    int sampleType = 0;
};

struct SoundFont {
    std::vector<Sf2PresetHeader> presets;
    std::vector<Sf2Bag> presetBags;
    std::vector<Sf2Generator> presetGenerators;
    std::vector<Sf2InstrumentHeader> instruments;
    std::vector<Sf2Bag> instrumentBags;
    std::vector<Sf2Generator> instrumentGenerators;
    std::vector<Sf2SampleHeader> sampleHeaders;
    std::vector<std::int16_t> sampleData;
};

struct Sf2SampleSelection {
    std::string presetName;
    std::string instrumentName;
    std::string sampleName;
    int sampleRate = 44100;
    int rootKey = 60;
    std::vector<std::int16_t> samples;
};

SoundFont parseSoundFont(const std::filesystem::path& path);

Sf2SampleSelection selectSoundFontSample(
    const SoundFont& sf2,
    int bank,
    int preset,
    int midiNote);

std::vector<std::int16_t> renderSoundFontSelection(
    const Sf2SampleSelection& selection,
    int midiNote,
    int velocity,
    double durationSeconds,
    int outputSampleRate);

void writeMono16Wav(
    const std::filesystem::path& path,
    const std::vector<std::int16_t>& samples,
    int sampleRate);

} // namespace musicgraph::engine
