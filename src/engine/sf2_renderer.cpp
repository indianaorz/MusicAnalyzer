#include "engine/sf2_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>

namespace musicgraph::engine {
namespace {

std::vector<std::uint8_t> readBinaryFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("failed to open SF2 file: " + path.string());
    }
    return {
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    };
}

std::uint16_t u16(const std::vector<std::uint8_t>& data, std::size_t offset) {
    if (offset + 2 > data.size()) {
        throw std::runtime_error("unexpected end of file while reading u16");
    }
    return static_cast<std::uint16_t>(data[offset])
        | (static_cast<std::uint16_t>(data[offset + 1]) << 8);
}

std::uint32_t u32(const std::vector<std::uint8_t>& data, std::size_t offset) {
    if (offset + 4 > data.size()) {
        throw std::runtime_error("unexpected end of file while reading u32");
    }
    return static_cast<std::uint32_t>(data[offset])
        | (static_cast<std::uint32_t>(data[offset + 1]) << 8)
        | (static_cast<std::uint32_t>(data[offset + 2]) << 16)
        | (static_cast<std::uint32_t>(data[offset + 3]) << 24);
}

std::string fourcc(const std::vector<std::uint8_t>& data, std::size_t offset) {
    if (offset + 4 > data.size()) {
        throw std::runtime_error("unexpected end of file while reading chunk id");
    }
    return std::string(reinterpret_cast<const char*>(data.data() + offset), 4);
}

std::string sf2Name(const std::vector<std::uint8_t>& data, std::size_t offset, std::size_t length) {
    if (offset + length > data.size()) {
        throw std::runtime_error("unexpected end of file while reading name");
    }
    std::string name(reinterpret_cast<const char*>(data.data() + offset), length);
    const auto nul = name.find('\0');
    if (nul != std::string::npos) {
        name.resize(nul);
    }
    while (!name.empty() && name.back() == ' ') {
        name.pop_back();
    }
    return name;
}

std::int16_t signedAmount(std::uint16_t amount) {
    return static_cast<std::int16_t>(amount);
}

std::pair<int, int> amountRange(std::uint16_t amount) {
    return {static_cast<int>(amount & 0x00ff), static_cast<int>((amount >> 8) & 0x00ff)};
}

std::vector<std::uint8_t> slice(const std::vector<std::uint8_t>& data, std::size_t start, std::size_t end) {
    if (start > end || end > data.size()) {
        throw std::runtime_error("invalid chunk slice");
    }
    return {data.begin() + static_cast<std::ptrdiff_t>(start), data.begin() + static_cast<std::ptrdiff_t>(end)};
}

std::vector<Sf2PresetHeader> parsePresetHeaders(const std::vector<std::uint8_t>& payload) {
    if (payload.size() % 38 != 0) {
        throw std::runtime_error("phdr chunk size is not a multiple of 38");
    }
    std::vector<Sf2PresetHeader> records;
    for (std::size_t offset = 0; offset < payload.size(); offset += 38) {
        records.push_back({
            sf2Name(payload, offset, 20),
            static_cast<int>(u16(payload, offset + 20)),
            static_cast<int>(u16(payload, offset + 22)),
            static_cast<int>(u16(payload, offset + 24))
        });
    }
    return records;
}

std::vector<Sf2InstrumentHeader> parseInstrumentHeaders(const std::vector<std::uint8_t>& payload) {
    if (payload.size() % 22 != 0) {
        throw std::runtime_error("inst chunk size is not a multiple of 22");
    }
    std::vector<Sf2InstrumentHeader> records;
    for (std::size_t offset = 0; offset < payload.size(); offset += 22) {
        records.push_back({sf2Name(payload, offset, 20), static_cast<int>(u16(payload, offset + 20))});
    }
    return records;
}

std::vector<Sf2Bag> parseBags(const std::vector<std::uint8_t>& payload, const std::string& chunkName) {
    if (payload.size() % 4 != 0) {
        throw std::runtime_error(chunkName + " chunk size is not a multiple of 4");
    }
    std::vector<Sf2Bag> records;
    for (std::size_t offset = 0; offset < payload.size(); offset += 4) {
        records.push_back({static_cast<int>(u16(payload, offset)), static_cast<int>(u16(payload, offset + 2))});
    }
    return records;
}

std::vector<Sf2Generator> parseGenerators(const std::vector<std::uint8_t>& payload, const std::string& chunkName) {
    if (payload.size() % 4 != 0) {
        throw std::runtime_error(chunkName + " chunk size is not a multiple of 4");
    }
    std::vector<Sf2Generator> records;
    for (std::size_t offset = 0; offset < payload.size(); offset += 4) {
        records.push_back({static_cast<int>(u16(payload, offset)), u16(payload, offset + 2)});
    }
    return records;
}

std::vector<Sf2SampleHeader> parseSampleHeaders(const std::vector<std::uint8_t>& payload) {
    if (payload.size() % 46 != 0) {
        throw std::runtime_error("shdr chunk size is not a multiple of 46");
    }
    std::vector<Sf2SampleHeader> records;
    for (std::size_t offset = 0; offset < payload.size(); offset += 46) {
        records.push_back({
            sf2Name(payload, offset, 20),
            u32(payload, offset + 20),
            u32(payload, offset + 24),
            u32(payload, offset + 28),
            u32(payload, offset + 32),
            u32(payload, offset + 36),
            static_cast<int>(payload[offset + 40]),
            static_cast<std::int8_t>(payload[offset + 41]),
            static_cast<int>(u16(payload, offset + 42)),
            static_cast<int>(u16(payload, offset + 44))
        });
    }
    return records;
}

std::vector<std::int16_t> parseSampleData(const std::vector<std::uint8_t>& payload) {
    if (payload.size() % 2 != 0) {
        throw std::runtime_error("smpl chunk size must be even");
    }
    std::vector<std::int16_t> samples;
    samples.reserve(payload.size() / 2);
    for (std::size_t offset = 0; offset < payload.size(); offset += 2) {
        samples.push_back(static_cast<std::int16_t>(u16(payload, offset)));
    }
    return samples;
}

template <typename Generators>
std::vector<Sf2Generator> generatorRange(const Generators& generators, const std::vector<Sf2Bag>& bags, int bagIndex) {
    if (bagIndex < 0 || bagIndex + 1 >= static_cast<int>(bags.size())) {
        return {};
    }
    const int start = bags[static_cast<std::size_t>(bagIndex)].generatorIndex;
    const int end = bags[static_cast<std::size_t>(bagIndex + 1)].generatorIndex;
    if (start < 0 || end < start || end > static_cast<int>(generators.size())) {
        return {};
    }
    return {
        generators.begin() + start,
        generators.begin() + end
    };
}

std::optional<std::uint16_t> generatorAmount(const std::vector<Sf2Generator>& generators, int oper) {
    for (const auto& generator : generators) {
        if (generator.oper == oper) {
            return generator.amount;
        }
    }
    return std::nullopt;
}

void writeU16(std::ofstream& stream, std::uint16_t value) {
    stream.put(static_cast<char>(value & 0xff));
    stream.put(static_cast<char>((value >> 8) & 0xff));
}

void writeU32(std::ofstream& stream, std::uint32_t value) {
    stream.put(static_cast<char>(value & 0xff));
    stream.put(static_cast<char>((value >> 8) & 0xff));
    stream.put(static_cast<char>((value >> 16) & 0xff));
    stream.put(static_cast<char>((value >> 24) & 0xff));
}

} // namespace

SoundFont parseSoundFont(const std::filesystem::path& path) {
    const auto data = readBinaryFile(path);
    if (data.size() < 12 || fourcc(data, 0) != "RIFF" || fourcc(data, 8) != "sfbk") {
        throw std::runtime_error("not a RIFF sfbk SoundFont");
    }

    std::vector<std::uint8_t> phdr;
    std::vector<std::uint8_t> pbag;
    std::vector<std::uint8_t> pgen;
    std::vector<std::uint8_t> inst;
    std::vector<std::uint8_t> ibag;
    std::vector<std::uint8_t> igen;
    std::vector<std::uint8_t> shdr;
    std::vector<std::uint8_t> smpl;

    for (std::size_t offset = 12; offset + 8 <= data.size();) {
        const auto id = fourcc(data, offset);
        const auto size = static_cast<std::size_t>(u32(data, offset + 4));
        const std::size_t payloadStart = offset + 8;
        const std::size_t payloadEnd = payloadStart + size;
        if (payloadEnd > data.size()) {
            throw std::runtime_error("RIFF chunk extends past file end");
        }
        if (id == "LIST" && payloadEnd - payloadStart >= 4) {
            const auto listType = fourcc(data, payloadStart);
            for (std::size_t sub = payloadStart + 4; sub + 8 <= payloadEnd;) {
                const auto subId = fourcc(data, sub);
                const auto subSize = static_cast<std::size_t>(u32(data, sub + 4));
                const std::size_t subStart = sub + 8;
                const std::size_t subEnd = subStart + subSize;
                if (subEnd > payloadEnd) {
                    throw std::runtime_error("LIST subchunk extends past list end");
                }
                if (listType == "pdta") {
                    if (subId == "phdr") phdr = slice(data, subStart, subEnd);
                    if (subId == "pbag") pbag = slice(data, subStart, subEnd);
                    if (subId == "pgen") pgen = slice(data, subStart, subEnd);
                    if (subId == "inst") inst = slice(data, subStart, subEnd);
                    if (subId == "ibag") ibag = slice(data, subStart, subEnd);
                    if (subId == "igen") igen = slice(data, subStart, subEnd);
                    if (subId == "shdr") shdr = slice(data, subStart, subEnd);
                } else if (listType == "sdta" && subId == "smpl") {
                    smpl = slice(data, subStart, subEnd);
                }
                sub = subEnd + (subSize % 2);
            }
        }
        offset = payloadEnd + (size % 2);
    }

    if (phdr.empty() || pbag.empty() || pgen.empty() || inst.empty() || ibag.empty() || igen.empty() || shdr.empty()) {
        throw std::runtime_error("SoundFont missing required pdta chunks");
    }
    if (smpl.empty()) {
        throw std::runtime_error("SoundFont sample data chunk smpl not found or empty");
    }

    return {
        parsePresetHeaders(phdr),
        parseBags(pbag, "pbag"),
        parseGenerators(pgen, "pgen"),
        parseInstrumentHeaders(inst),
        parseBags(ibag, "ibag"),
        parseGenerators(igen, "igen"),
        parseSampleHeaders(shdr),
        parseSampleData(smpl)
    };
}

Sf2SampleSelection selectSoundFontSample(const SoundFont& sf2, int bank, int preset, int midiNote) {
    auto presetIndex = -1;
    for (int index = 0; index + 1 < static_cast<int>(sf2.presets.size()); ++index) {
        if (sf2.presets[static_cast<std::size_t>(index)].bank == bank
                && sf2.presets[static_cast<std::size_t>(index)].preset == preset) {
            presetIndex = index;
            break;
        }
    }
    if (presetIndex < 0) {
        throw std::runtime_error("preset bank=" + std::to_string(bank) + " preset=" + std::to_string(preset) + " not found");
    }

    const auto& presetHeader = sf2.presets[static_cast<std::size_t>(presetIndex)];
    const auto& nextPreset = sf2.presets[static_cast<std::size_t>(presetIndex + 1)];
    for (int presetBagIndex = presetHeader.bagIndex; presetBagIndex < nextPreset.bagIndex; ++presetBagIndex) {
        const auto presetGenerators = generatorRange(sf2.presetGenerators, sf2.presetBags, presetBagIndex);
        const auto instrumentId = generatorAmount(presetGenerators, 41);
        if (!instrumentId.has_value()) {
            continue;
        }
        if (*instrumentId + 1 >= sf2.instruments.size()) {
            throw std::runtime_error("preset references missing instrument id " + std::to_string(*instrumentId));
        }

        const auto& instrument = sf2.instruments[*instrumentId];
        const auto& nextInstrument = sf2.instruments[*instrumentId + 1];
        for (int instrumentBagIndex = instrument.bagIndex; instrumentBagIndex < nextInstrument.bagIndex; ++instrumentBagIndex) {
            const auto instrumentGenerators = generatorRange(sf2.instrumentGenerators, sf2.instrumentBags, instrumentBagIndex);
            const auto keyRangeAmount = generatorAmount(instrumentGenerators, 43);
            if (keyRangeAmount.has_value()) {
                const auto [lowKey, highKey] = amountRange(*keyRangeAmount);
                if (!(lowKey <= midiNote && midiNote <= highKey)) {
                    continue;
                }
            }

            const auto sampleId = generatorAmount(instrumentGenerators, 53);
            if (!sampleId.has_value()) {
                continue;
            }
            if (*sampleId + 1 >= sf2.sampleHeaders.size()) {
                throw std::runtime_error("instrument references missing sample id " + std::to_string(*sampleId));
            }
            const auto& sample = sf2.sampleHeaders[*sampleId];
            if (sample.end <= sample.start || sample.end > sf2.sampleData.size()) {
                throw std::runtime_error("sample " + sample.name + " has invalid sample range");
            }
            const auto rootKeyAmount = generatorAmount(instrumentGenerators, 58);
            int rootKey = rootKeyAmount.has_value() ? signedAmount(*rootKeyAmount) : sample.originalPitch;
            if (rootKey <= 0 || rootKey > 127) {
                rootKey = midiNote;
            }
            return {
                presetHeader.name,
                instrument.name,
                sample.name,
                static_cast<int>(sample.sampleRate),
                rootKey,
                {sf2.sampleData.begin() + static_cast<std::ptrdiff_t>(sample.start),
                 sf2.sampleData.begin() + static_cast<std::ptrdiff_t>(sample.end)}
            };
        }
    }

    throw std::runtime_error("preset has no sample zone for MIDI note " + std::to_string(midiNote));
}

std::vector<std::int16_t> renderSoundFontSelection(
    const Sf2SampleSelection& selection,
    int midiNote,
    int velocity,
    double durationSeconds,
    int outputSampleRate) {
    const int outputFrames = std::max(1, static_cast<int>(std::round(durationSeconds * outputSampleRate)));
    const double pitchRatio = std::pow(2.0, (static_cast<double>(midiNote - selection.rootKey)) / 12.0);
    const double sourceStep = (static_cast<double>(selection.sampleRate) / static_cast<double>(outputSampleRate)) * pitchRatio;
    const double gain = static_cast<double>(std::clamp(velocity, 1, 127)) / 127.0;
    const int fadeFrames = std::min(outputFrames / 2, std::max(1, static_cast<int>(outputSampleRate * 0.005)));

    std::vector<std::int16_t> output;
    output.reserve(static_cast<std::size_t>(outputFrames));
    double sourcePosition = 0.0;
    for (int frame = 0; frame < outputFrames; ++frame) {
        const auto index = static_cast<std::size_t>(sourcePosition);
        if (index + 1 >= selection.samples.size()) {
            break;
        }
        const double fraction = sourcePosition - static_cast<double>(index);
        const double interpolated = static_cast<double>(selection.samples[index]) * (1.0 - fraction)
            + static_cast<double>(selection.samples[index + 1]) * fraction;
        double envelope = 1.0;
        if (frame < fadeFrames) {
            envelope = static_cast<double>(frame) / static_cast<double>(fadeFrames);
        } else if (outputFrames - frame < fadeFrames) {
            envelope = static_cast<double>(outputFrames - frame) / static_cast<double>(fadeFrames);
        }
        const auto value = static_cast<int>(std::round(interpolated * gain * envelope));
        output.push_back(static_cast<std::int16_t>(std::clamp(value, -32768, 32767)));
        sourcePosition += sourceStep;
    }

    if (output.empty()) {
        throw std::runtime_error("sample zone produced no output frames");
    }
    return output;
}

void writeMono16Wav(const std::filesystem::path& path, const std::vector<std::int16_t>& samples, int sampleRate) {
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("failed to open output WAV: " + path.string());
    }
    const auto dataBytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    stream.write("RIFF", 4);
    writeU32(stream, 36 + dataBytes);
    stream.write("WAVE", 4);
    stream.write("fmt ", 4);
    writeU32(stream, 16);
    writeU16(stream, 1);
    writeU16(stream, 1);
    writeU32(stream, static_cast<std::uint32_t>(sampleRate));
    writeU32(stream, static_cast<std::uint32_t>(sampleRate * 2));
    writeU16(stream, 2);
    writeU16(stream, 16);
    stream.write("data", 4);
    writeU32(stream, dataBytes);
    for (const auto sample : samples) {
        writeU16(stream, static_cast<std::uint16_t>(sample));
    }
    if (!stream) {
        throw std::runtime_error("failed while writing output WAV: " + path.string());
    }
}

} // namespace musicgraph::engine
