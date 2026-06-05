#include "domain/musicgraph.hpp"
#include "engine/instrument_backend.hpp"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string readTextFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("could not read " + path);
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

std::string fnv1a64Hex(const std::string& input) {
    std::uint64_t value = 14695981039346656037ull;
    for (unsigned char c : input) {
        value ^= static_cast<std::uint64_t>(c);
        value *= 1099511628211ull;
    }
    const char* digits = "0123456789abcdef";
    std::string output(16, '0');
    for (int index = 15; index >= 0; --index) {
        output[static_cast<std::size_t>(index)] = digits[value & 0x0f];
        value >>= 4;
    }
    return output;
}

void writeJsonString(std::ostream& stream, const std::string& value) {
    stream << '"';
    for (char c : value) {
        switch (c) {
        case '"': stream << "\\\""; break;
        case '\\': stream << "\\\\"; break;
        case '\b': stream << "\\b"; break;
        case '\f': stream << "\\f"; break;
        case '\n': stream << "\\n"; break;
        case '\r': stream << "\\r"; break;
        case '\t': stream << "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                stream << "\\u00";
                const char* digits = "0123456789abcdef";
                unsigned char valueByte = static_cast<unsigned char>(c);
                stream << digits[valueByte >> 4] << digits[valueByte & 0x0f];
            } else {
                stream << c;
            }
            break;
        }
    }
    stream << '"';
}

musicgraph::engine::AudioBackendKind parseBackend(const std::string& value) {
    if (value == "win32-preview") {
        return musicgraph::engine::AudioBackendKind::Win32Preview;
    }
    if (value == "juce-vst3") {
        return musicgraph::engine::AudioBackendKind::JuceVst3Host;
    }
    if (value == "sf2-sampler") {
        return musicgraph::engine::AudioBackendKind::Sf2Sampler;
    }
    if (value == "native-production") {
        return musicgraph::engine::AudioBackendKind::NativeProduction;
    }
    if (value == "tracktion") {
        return musicgraph::engine::AudioBackendKind::TracktionEngine;
    }
    throw std::invalid_argument("unsupported backend: " + value);
}

std::string backendName(musicgraph::engine::AudioBackendKind backend) {
    switch (backend) {
    case musicgraph::engine::AudioBackendKind::Win32Preview: return "win32-preview";
    case musicgraph::engine::AudioBackendKind::JuceVst3Host: return "juce-vst3";
    case musicgraph::engine::AudioBackendKind::Sf2Sampler: return "sf2-sampler";
    case musicgraph::engine::AudioBackendKind::NativeProduction: return "native-production";
    case musicgraph::engine::AudioBackendKind::TracktionEngine: return "tracktion";
    }
    return "unknown";
}

std::string renderModeName(musicgraph::engine::InstrumentRenderMode mode) {
    switch (mode) {
    case musicgraph::engine::InstrumentRenderMode::Unavailable: return "unavailable";
    case musicgraph::engine::InstrumentRenderMode::BuiltinPreview: return "builtin_preview";
    case musicgraph::engine::InstrumentRenderMode::Vst3Plugin: return "vst3_plugin";
    case musicgraph::engine::InstrumentRenderMode::SoundFont: return "soundfont";
    case musicgraph::engine::InstrumentRenderMode::PreviewFallback: return "preview_fallback";
    }
    return "unknown";
}

void printUsage() {
    std::cerr << "usage: musicgraph_backend_readiness --project <project.graph.json> "
                 "[--instrument-catalog <instrument-catalog.json>] "
                 "[--backend win32-preview|juce-vst3|sf2-sampler|native-production|tracktion] "
                 "[--output <backend-readiness.json>] "
                 "[--require-all-audible] [--require-no-fallback]\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::string projectPath;
        std::string instrumentCatalogPath;
        std::string outputPath;
        auto backend = musicgraph::engine::AudioBackendKind::Win32Preview;
        bool requireAllAudible = false;
        bool requireNoFallback = false;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--project" && i + 1 < argc) {
                projectPath = argv[++i];
            } else if (arg == "--instrument-catalog" && i + 1 < argc) {
                instrumentCatalogPath = argv[++i];
            } else if (arg == "--backend" && i + 1 < argc) {
                backend = parseBackend(argv[++i]);
            } else if (arg == "--output" && i + 1 < argc) {
                outputPath = argv[++i];
            } else if (arg == "--require-all-audible") {
                requireAllAudible = true;
            } else if (arg == "--require-no-fallback") {
                requireNoFallback = true;
            } else if (arg == "--help" || arg == "-h") {
                printUsage();
                return 0;
            } else {
                throw std::invalid_argument("unknown or incomplete argument: " + arg);
            }
        }

        if (projectPath.empty()) {
            printUsage();
            return 2;
        }

        const auto projectPayload = readTextFile(projectPath);
        auto project = musicgraph::parseProjectGraphJson(projectPayload);
        musicgraph::InstrumentCatalogPreview catalog;
        std::string instrumentCatalogPayload;
        if (!instrumentCatalogPath.empty()) {
            instrumentCatalogPayload = readTextFile(instrumentCatalogPath);
            catalog = musicgraph::parseInstrumentCatalogJson(instrumentCatalogPayload);
        }

        const auto capabilities = musicgraph::engine::capabilitiesForBackend(backend);
        auto resolutions = musicgraph::engine::resolveProjectInstrumentsForBackend(project, catalog, backend);
        auto summary = musicgraph::engine::summarizeInstrumentBackendResolutions(resolutions);

        std::ofstream outputFile;
        std::ostream* output = &std::cout;
        if (!outputPath.empty()) {
            outputFile.open(outputPath, std::ios::binary);
            if (!outputFile) {
                throw std::runtime_error("could not write " + outputPath);
            }
            output = &outputFile;
        }
        auto& json = *output;

        json << "{\n";
        json << "  \"schemaVersion\": \"musicgraph-backend-readiness/v1\",\n";
        json << "  \"backend\": ";
        writeJsonString(json, backendName(backend));
        json << ",\n";
        json << "  \"inputs\": {\n";
        json << "    \"projectGraph\": {\n";
        json << "      \"path\": ";
        writeJsonString(json, projectPath);
        json << ",\n";
        json << "      \"digest\": ";
        writeJsonString(json, fnv1a64Hex(projectPayload));
        json << "\n";
        json << "    }";
        if (!instrumentCatalogPath.empty()) {
            json << ",\n";
            json << "    \"instrumentCatalog\": {\n";
            json << "      \"path\": ";
            writeJsonString(json, instrumentCatalogPath);
            json << ",\n";
            json << "      \"digest\": ";
            writeJsonString(json, fnv1a64Hex(instrumentCatalogPayload));
            json << "\n";
            json << "    }\n";
        } else {
            json << "\n";
        }
        json << "  },\n";
        json << "  \"capabilities\": {\n";
        json << "    \"builtinPreview\": " << (capabilities.builtinPreview ? "true" : "false") << ",\n";
        json << "    \"vst3PluginHosting\": " << (capabilities.vst3PluginHosting ? "true" : "false") << ",\n";
        json << "    \"sf2Sampling\": " << (capabilities.sf2Sampling ? "true" : "false") << ",\n";
        json << "    \"arrangementEngine\": " << (capabilities.arrangementEngine ? "true" : "false") << "\n";
        json << "  },\n";
        json << "  \"projectId\": ";
        writeJsonString(json, project.metadata.projectId);
        json << ",\n";
        json << "  \"summary\": {\n";
        json << "    \"totalTracks\": " << summary.totalTracks << ",\n";
        json << "    \"audibleTracks\": " << summary.audibleTracks << ",\n";
        json << "    \"fallbackTracks\": " << summary.fallbackTracks << ",\n";
        json << "    \"unavailableTracks\": " << summary.unavailableTracks << ",\n";
        json << "    \"builtinPreviewTracks\": " << summary.builtinPreviewTracks << ",\n";
        json << "    \"vst3PluginTracks\": " << summary.vst3PluginTracks << ",\n";
        json << "    \"soundFontTracks\": " << summary.soundFontTracks << "\n";
        json << "  },\n";
        json << "  \"tracks\": [\n";
        for (std::size_t i = 0; i < resolutions.size(); ++i) {
            const auto& resolution = resolutions[i];
            json << "    {\n";
            json << "      \"trackId\": ";
            writeJsonString(json, resolution.trackId);
            json << ",\n";
            json << "      \"instrumentSlotId\": ";
            writeJsonString(json, resolution.instrumentSlotId);
            json << ",\n";
            json << "      \"renderMode\": ";
            writeJsonString(json, renderModeName(resolution.renderMode));
            json << ",\n";
            json << "      \"canRenderAudibly\": " << (resolution.canRenderAudibly ? "true" : "false") << ",\n";
            json << "      \"usesPreviewFallback\": " << (resolution.usesPreviewFallback ? "true" : "false") << ",\n";
            json << "      \"detail\": ";
            writeJsonString(json, resolution.detail);
            json << "\n";
            json << "    }" << (i + 1 == resolutions.size() ? "\n" : ",\n");
        }
        json << "  ]\n";
        json << "}\n";
        if (requireAllAudible && summary.unavailableTracks > 0) {
            std::cerr << "error: backend readiness gate failed: "
                      << summary.unavailableTracks << " unavailable track(s)\n";
            return 3;
        }
        if (requireNoFallback && summary.fallbackTracks > 0) {
            std::cerr << "error: backend readiness gate failed: "
                      << summary.fallbackTracks << " preview fallback track(s)\n";
            return 4;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}
