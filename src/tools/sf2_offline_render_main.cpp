#include "engine/sf2_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

struct Options {
    std::filesystem::path sf2Path;
    std::filesystem::path outputPath;
    int bank = 0;
    int preset = 0;
    int midiNote = 60;
    int velocity = 96;
    double durationSeconds = 0.25;
    int sampleRate = 44100;
};

std::string jsonEscape(const std::string& value) {
    std::string escaped;
    for (const char ch : value) {
        if (ch == '\\' || ch == '"') {
            escaped.push_back('\\');
        }
        escaped.push_back(ch);
    }
    return escaped;
}

Options parseOptions(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        auto next = [&]() -> std::string {
            if (index + 1 >= argc) {
                throw std::runtime_error("missing value for " + arg);
            }
            return argv[++index];
        };
        if (arg == "--sf2") {
            options.sf2Path = next();
        } else if (arg == "--output") {
            options.outputPath = next();
        } else if (arg == "--bank") {
            options.bank = std::stoi(next());
        } else if (arg == "--preset") {
            options.preset = std::stoi(next());
        } else if (arg == "--midi-note") {
            options.midiNote = std::stoi(next());
        } else if (arg == "--velocity") {
            options.velocity = std::stoi(next());
        } else if (arg == "--duration") {
            options.durationSeconds = std::stod(next());
        } else if (arg == "--sample-rate") {
            options.sampleRate = std::stoi(next());
        } else {
            throw std::runtime_error("unknown argument: " + arg);
        }
    }
    if (options.sf2Path.empty()) {
        throw std::runtime_error("--sf2 is required");
    }
    if (options.outputPath.empty()) {
        throw std::runtime_error("--output is required");
    }
    if (options.midiNote < 0 || options.midiNote > 127) {
        throw std::runtime_error("--midi-note must be 0..127");
    }
    if (options.velocity < 1 || options.velocity > 127) {
        throw std::runtime_error("--velocity must be 1..127");
    }
    if (options.durationSeconds <= 0.0 || !std::isfinite(options.durationSeconds)) {
        throw std::runtime_error("--duration must be positive");
    }
    if (options.sampleRate < 8000 || options.sampleRate > 384000) {
        throw std::runtime_error("--sample-rate must be between 8000 and 384000");
    }
    return options;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const auto options = parseOptions(argc, argv);
        const auto sf2 = musicgraph::engine::parseSoundFont(options.sf2Path);
        const auto selection = musicgraph::engine::selectSoundFontSample(
            sf2,
            options.bank,
            options.preset,
            options.midiNote);
        const auto rendered = musicgraph::engine::renderSoundFontSelection(
            selection,
            options.midiNote,
            options.velocity,
            options.durationSeconds,
            options.sampleRate);
        musicgraph::engine::writeMono16Wav(options.outputPath, rendered, options.sampleRate);
        const auto peak = *std::max_element(rendered.begin(), rendered.end(), [](auto left, auto right) {
            return std::abs(static_cast<int>(left)) < std::abs(static_cast<int>(right));
        });
        std::cout
            << "{\n"
            << "  \"schemaVersion\": \"musicgraph-sf2-native-render/v1\",\n"
            << "  \"sf2Path\": \"" << jsonEscape(options.sf2Path.string()) << "\",\n"
            << "  \"outputPath\": \"" << jsonEscape(options.outputPath.string()) << "\",\n"
            << "  \"bank\": " << options.bank << ",\n"
            << "  \"preset\": " << options.preset << ",\n"
            << "  \"presetName\": \"" << jsonEscape(selection.presetName) << "\",\n"
            << "  \"instrumentName\": \"" << jsonEscape(selection.instrumentName) << "\",\n"
            << "  \"sampleName\": \"" << jsonEscape(selection.sampleName) << "\",\n"
            << "  \"midiNote\": " << options.midiNote << ",\n"
            << "  \"sampleRate\": " << options.sampleRate << ",\n"
            << "  \"frames\": " << rendered.size() << ",\n"
            << "  \"peak\": " << std::abs(static_cast<int>(peak)) << "\n"
            << "}\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}
