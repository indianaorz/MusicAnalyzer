#pragma once

#include "domain/musicgraph.hpp"

#include <string>
#include <vector>

namespace musicgraph::engine {

enum class AudioBackendKind {
    Win32Preview,
    JuceVst3Host,
    Sf2Sampler,
    NativeProduction,
    TracktionEngine
};

enum class InstrumentRenderMode {
    Unavailable,
    BuiltinPreview,
    Vst3Plugin,
    SoundFont,
    PreviewFallback
};

struct BackendCapabilities {
    bool builtinPreview = false;
    bool vst3PluginHosting = false;
    bool sf2Sampling = false;
    bool arrangementEngine = false;
};

struct InstrumentBackendResolution {
    std::string trackId;
    std::string instrumentSlotId;
    AudioBackendKind backend = AudioBackendKind::Win32Preview;
    InstrumentRenderMode renderMode = InstrumentRenderMode::Unavailable;
    bool canRenderAudibly = false;
    bool usesPreviewFallback = false;
    std::string detail;
};

struct InstrumentBackendSummary {
    int totalTracks = 0;
    int audibleTracks = 0;
    int fallbackTracks = 0;
    int unavailableTracks = 0;
    int builtinPreviewTracks = 0;
    int vst3PluginTracks = 0;
    int soundFontTracks = 0;
};

inline BackendCapabilities capabilitiesForBackend(AudioBackendKind backend) {
    switch (backend) {
    case AudioBackendKind::Win32Preview:
        return {true, false, false, false};
    case AudioBackendKind::JuceVst3Host:
        return {true, true, false, false};
    case AudioBackendKind::Sf2Sampler:
        return {true, false, true, false};
    case AudioBackendKind::NativeProduction:
        return {true, true, true, false};
    case AudioBackendKind::TracktionEngine:
        return {true, true, false, true};
    }
    return {};
}

inline bool isBuiltinPreviewInstrument(const InstrumentCatalogItem& instrument) {
    return instrument.kind == "builtin"
        && (instrument.id == "instrument:builtin:sine" || instrument.id == "instrument:builtin:square");
}

inline bool isBuiltinPreviewInstrumentSlot(const std::string& instrumentSlotId) {
    return instrumentSlotId == "instrument:builtin:sine" || instrumentSlotId == "instrument:builtin:square";
}

inline InstrumentCatalogItem builtinPreviewInstrumentForSlot(const std::string& instrumentSlotId) {
    InstrumentCatalogItem instrument;
    instrument.id = instrumentSlotId;
    instrument.kind = "builtin";
    instrument.name = instrumentSlotId == "instrument:builtin:square" ? "Square" : "Sine";
    instrument.pluginFormat = "built_in";
    instrument.available = true;
    return instrument;
}

inline InstrumentBackendResolution resolveInstrumentForBackend(
    const InstrumentCatalogItem& instrument,
    AudioBackendKind backend) {
    InstrumentBackendResolution resolution;
    resolution.instrumentSlotId = instrument.id;
    resolution.backend = backend;

    if (!instrument.available) {
        resolution.detail = "instrument catalog entry is unavailable";
        return resolution;
    }

    const BackendCapabilities capabilities = capabilitiesForBackend(backend);
    if (isBuiltinPreviewInstrument(instrument) && capabilities.builtinPreview) {
        resolution.renderMode = InstrumentRenderMode::BuiltinPreview;
        resolution.canRenderAudibly = true;
        resolution.detail = "built-in preview oscillator";
        return resolution;
    }

    if (instrument.kind == "vst3") {
        if (capabilities.vst3PluginHosting) {
            resolution.renderMode = InstrumentRenderMode::Vst3Plugin;
            resolution.canRenderAudibly = true;
            resolution.detail = "VST3 plugin host path";
        } else if (capabilities.builtinPreview) {
            resolution.renderMode = InstrumentRenderMode::PreviewFallback;
            resolution.canRenderAudibly = true;
            resolution.usesPreviewFallback = true;
            resolution.detail = "VST3 metadata only; using built-in preview fallback";
        } else {
            resolution.detail = "backend cannot host VST3 instruments";
        }
        return resolution;
    }

    if (instrument.kind == "sf2") {
        if (capabilities.sf2Sampling) {
            resolution.renderMode = InstrumentRenderMode::SoundFont;
            resolution.canRenderAudibly = true;
            resolution.detail = "SoundFont sampler path";
        } else if (capabilities.builtinPreview) {
            resolution.renderMode = InstrumentRenderMode::PreviewFallback;
            resolution.canRenderAudibly = true;
            resolution.usesPreviewFallback = true;
            resolution.detail = "SF2 metadata only; using built-in preview fallback";
        } else {
            resolution.detail = "backend cannot render SoundFont instruments";
        }
        return resolution;
    }

    resolution.detail = "unsupported instrument kind";
    return resolution;
}

inline const InstrumentCatalogItem* findInstrumentCatalogItem(
    const InstrumentCatalogPreview& catalog,
    const std::string& instrumentSlotId) {
    for (const auto& instrument : catalog.instruments) {
        if (instrument.id == instrumentSlotId) {
            return &instrument;
        }
    }
    return nullptr;
}

inline InstrumentBackendResolution resolveInstrumentSlotForBackend(
    const InstrumentCatalogPreview& catalog,
    const std::string& instrumentSlotId,
    AudioBackendKind backend) {
    if (const auto* instrument = findInstrumentCatalogItem(catalog, instrumentSlotId)) {
        return resolveInstrumentForBackend(*instrument, backend);
    }
    if (isBuiltinPreviewInstrumentSlot(instrumentSlotId)) {
        return resolveInstrumentForBackend(builtinPreviewInstrumentForSlot(instrumentSlotId), backend);
    }

    InstrumentBackendResolution resolution;
    resolution.instrumentSlotId = instrumentSlotId;
    resolution.backend = backend;
    resolution.detail = "instrument slot id is not in the catalog";
    return resolution;
}

inline const InstrumentRoleTrack* findInstrumentRoleTrack(
    const ProjectState& project,
    const std::string& trackId) {
    for (const auto& track : project.tracks) {
        if (track.id == trackId) {
            return &track;
        }
    }
    return nullptr;
}

inline InstrumentBackendResolution resolveTrackInstrumentForBackend(
    const ProjectState& project,
    const std::string& trackId,
    const InstrumentCatalogPreview& catalog,
    AudioBackendKind backend) {
    InstrumentBackendResolution resolution;
    resolution.trackId = trackId;
    resolution.backend = backend;

    const InstrumentRoleTrack* track = findInstrumentRoleTrack(project, trackId);
    if (!track) {
        resolution.detail = "track id is not in the project";
        return resolution;
    }
    if (track->instrumentSlotId.empty()) {
        resolution.detail = "track has no instrument slot assignment";
        return resolution;
    }

    resolution = resolveInstrumentSlotForBackend(catalog, track->instrumentSlotId, backend);
    resolution.trackId = trackId;
    return resolution;
}

inline std::vector<InstrumentBackendResolution> resolveProjectInstrumentsForBackend(
    const ProjectState& project,
    const InstrumentCatalogPreview& catalog,
    AudioBackendKind backend) {
    std::vector<InstrumentBackendResolution> resolutions;
    resolutions.reserve(project.tracks.size());
    for (const auto& track : project.tracks) {
        resolutions.push_back(resolveTrackInstrumentForBackend(project, track.id, catalog, backend));
    }
    return resolutions;
}

inline InstrumentBackendSummary summarizeInstrumentBackendResolutions(
    const std::vector<InstrumentBackendResolution>& resolutions) {
    InstrumentBackendSummary summary;
    summary.totalTracks = static_cast<int>(resolutions.size());
    for (const auto& resolution : resolutions) {
        if (resolution.canRenderAudibly) {
            ++summary.audibleTracks;
        } else {
            ++summary.unavailableTracks;
        }
        if (resolution.usesPreviewFallback) {
            ++summary.fallbackTracks;
        }
        switch (resolution.renderMode) {
        case InstrumentRenderMode::BuiltinPreview:
            ++summary.builtinPreviewTracks;
            break;
        case InstrumentRenderMode::Vst3Plugin:
            ++summary.vst3PluginTracks;
            break;
        case InstrumentRenderMode::SoundFont:
            ++summary.soundFontTracks;
            break;
        case InstrumentRenderMode::PreviewFallback:
        case InstrumentRenderMode::Unavailable:
            break;
        }
    }
    return summary;
}

inline InstrumentBackendSummary summarizeProjectInstrumentsForBackend(
    const ProjectState& project,
    const InstrumentCatalogPreview& catalog,
    AudioBackendKind backend) {
    return summarizeInstrumentBackendResolutions(resolveProjectInstrumentsForBackend(project, catalog, backend));
}

} // namespace musicgraph::engine
