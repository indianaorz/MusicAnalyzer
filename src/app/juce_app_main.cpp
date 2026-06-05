#include "domain/musicgraph.hpp"
#include "engine/loop_playback_bridge.hpp"
#include "engine/sample_clock_transport.hpp"
#include "engine/midi_capture_bridge.hpp"
#include "engine/sf2_renderer.hpp"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

struct AppOptions {
    bool smoke = false;
    bool smokeAcceptProposal = false;
    bool smokeRejectProposal = false;
    bool smokeTransposeFirstNote = false;
    bool smokePreviewAudio = false;
    bool smokeLoopPreviewAudio = false;
    bool smokeContinuousLoopPlayback = false;
    bool smokeVst3ContinuousLoopPlayback = false;
    bool smokeSf2ContinuousLoopPlayback = false;
    bool smokeSectionLoopPreviewAudio = false;
    bool smokeLoopTransportOverdub = false;
    bool smokeVst3PreviewAudio = false;
    bool smokeVst3LoopPreviewAudio = false;
    bool smokeSf2PreviewAudio = false;
    bool smokeAuditionProposalPreview = false;
    bool smokeMoveFirstNote = false;
    bool smokeResizeFirstNote = false;
    bool smokePianoRollDragEdit = false;
    bool smokeProposalPianoRollDragEdit = false;
    bool smokeDeleteFirstNote = false;
    bool smokeSelectSecondTrack = false;
    bool smokeSelectSecondSection = false;
    bool smokeCreateNewSong = false;
    bool smokeEditFirstProposalNote = false;
    bool smokePartialAcceptFirstProposalNote = false;
    bool smokeExportProposalContext = false;
    bool smokeExportCodexBundle = false;
    bool smokeSoloAuditionFirstProposalNote = false;
    bool smokeMuteFirstProposalNote = false;
    bool smokeProposalReviewPanel = false;
    bool smokeLoadCodexBundleProposal = false;
    bool smokeLoadProposal = false;
    bool smokeSaveLoadProject = false;
    bool smokeSaveLoadAcceptedProposal = false;
    bool smokeExportAcceptedProposalMidi = false;
    bool smokeAddSection = false;
    bool smokeAddRoleTrack = false;
    bool smokeTrackControls = false;
    bool smokeMetronome = false;
    bool smokePlayhead = false;
    bool smokeSelectAudioOutput = false;
    bool smokeDrawNote = false;
    bool smokeDuplicateSectionVariation = false;
    bool smokeUpdateLoop = false;
    bool smokeUpdateSectionPurpose = false;
    bool smokeUpdateLoopPolicy = false;
    bool smokeUpdateSectionFamily = false;
    bool smokeUpdateVariationFamily = false;
    bool smokeUpdatePatternCollection = false;
    bool smokeUpdateCallResponseGroup = false;
    bool smokeUpdateAssetManifest = false;
    bool smokeUpdateSkeletonFunction = false;
    bool smokeUpdateTempo = false;
    bool smokeUpdateGrid = false;
    bool smokeExportMidi = false;
    bool smokeUndoRedo = false;
    bool smokeRecordNote = false;
    bool smokeMidiInputBridge = false;
    bool smokeMidiMonitor = false;
    bool smokeVst3CatalogMidiMonitor = false;
    bool smokeSelectMidiInput = false;
    bool smokeLoadCatalog = false;
    bool smokeLoadInstrumentCatalog = false;
    bool smokeAssignInstrument = false;
    bool smokeAssignVst3Instrument = false;
    bool smokeAssignSf2Instrument = false;
    bool smokeCreateTakeLane = false;
    bool smokePromoteClip = false;
    bool smokeGraphStructurePanel = false;
    int transposeSemitones = 0;
    std::string newProjectTitle;
    std::string projectPath;
    std::string proposalPath;
    std::string loadProposalPath = "proposal.pending.json";
    std::string contextOutputPath = "proposal-context.json";
    std::string bundleOutputDir = "codex_request";
    std::string projectStatePath = "MusicGraphDAW.juce.mgd";
    std::string midiOutputPath = "MusicGraphDAW.export.mid";
    std::string catalogPath = "heuristic_exports/index.json";
    std::string instrumentCatalogPath = "instrument-catalog.json";
    std::string promptPath = "proposal.prompt.txt";
    std::string stylePath = "proposal.style.txt";
    std::string pluginPath;
};

struct DawViewModel {
    musicgraph::ProjectState project;
    std::optional<musicgraph::LoopTransport> activeLoopTransport;
    musicgraph::CatalogPreview catalog;
    musicgraph::InstrumentCatalogPreview instrumentCatalog;
    musicgraph::ProjectGraphInspection inspection;
    musicgraph::Section section;
    musicgraph::InstrumentRoleTrack track;
    std::vector<musicgraph::NoteEvent> committedNotes;
    std::optional<musicgraph::Proposal> proposal;
    std::vector<musicgraph::NoteEvent> proposalNotes;
    std::vector<std::size_t> mutedProposalNoteIndices;
    std::vector<std::string> validationIssues;
    double gridSize = 0.25;
    bool metronomeEnabled = false;
    bool catalogLoaded = false;
    bool instrumentCatalogLoaded = false;
};

struct AudioOutputDeviceChoice {
    juce::String typeName;
    juce::String deviceName;

    juce::String label() const {
        return typeName + ": " + deviceName;
    }
};

struct PreviewAudioResult {
    int renderedNotes = 0;
    int renderedTracks = 0;
    int samples = 0;
    float peak = 0.0f;
    double sampleRate = 44100.0;
    int loopIterations = 1;
    int metronomeClicks = 0;
    std::shared_ptr<juce::AudioBuffer<float>> buffer;
};

struct PianoRollDrawPlacement {
    int pitch = 60;
    double startBeat = 0.0;
    double durationBeats = 0.25;
};

struct PreviewCallbackResult {
    int callbacks = 0;
    int samples = 0;
    int completedLoops = 0;
    float peak = 0.0f;
};

enum class ActiveSnapshotLoopKind {
    None,
    Builtin,
    Vst3,
    Sf2
};

enum class PianoRollDragMode {
    Move,
    ResizeEnd
};

enum class TrackControlFlag {
    None,
    Mute,
    Solo,
    RecordArm
};

struct PianoRollDragDelta {
    double beatDelta = 0.0;
    double durationDelta = 0.0;
    int pitchDelta = 0;
};

using AppMidiQueue = musicgraph::engine::BoundedRealtimeQueue<512>;

std::optional<musicgraph::Proposal> activeProposalForSelection(
    const musicgraph::ProjectState& project,
    const std::string& sectionId,
    const std::string& trackId);
std::vector<std::string> currentStructurePanelLines(const DawViewModel& model);
std::string jsonString(std::string_view value);
std::string sha1Hex(const std::string& input);
const musicgraph::Clip* findClip(const musicgraph::ProjectState& project, const std::string& clipId);
const musicgraph::NoteEvent* findNote(const musicgraph::ProjectState& project, const std::string& noteId);

std::string readTextFile(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("failed to open file: " + path);
    }
    return {
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    };
}

std::optional<std::string> readTextFileIfExists(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::nullopt;
    }
    return std::string{
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    };
}

bool fileExists(const std::string& path) {
    std::error_code error;
    return std::filesystem::exists(path, error) && !error;
}

std::string trimWhitespace(std::string value) {
    auto isSpace = [](unsigned char ch) { return std::isspace(ch) != 0; };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), [&](char ch) {
        return !isSpace(static_cast<unsigned char>(ch));
    }));
    value.erase(std::find_if(value.rbegin(), value.rend(), [&](char ch) {
        return !isSpace(static_cast<unsigned char>(ch));
    }).base(), value.end());
    return value;
}

void writeTextFile(const std::string& path, const std::string& content) {
    std::ofstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("failed to write file: " + path);
    }
    stream << content;
    if (!stream) {
        throw std::runtime_error("failed while writing file: " + path);
    }
}

void writeBinaryFile(const std::string& path, const std::vector<std::uint8_t>& content) {
    std::ofstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("failed to write file: " + path);
    }
    stream.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
    if (!stream) {
        throw std::runtime_error("failed while writing file: " + path);
    }
}

bool hasArg(const juce::StringArray& args, const juce::String& name) {
    return args.contains(name);
}

std::string valueAfter(const juce::StringArray& args, const juce::String& name) {
    const auto index = args.indexOf(name);
    if (index < 0 || index + 1 >= args.size()) {
        return {};
    }
    auto value = args[index + 1].toStdString();
    if (value.size() >= 2
            && ((value.front() == '"' && value.back() == '"')
                || (value.front() == '\'' && value.back() == '\''))) {
        value = value.substr(1, value.size() - 2);
    }
    return value;
}

AppOptions parseOptions(const juce::StringArray& args) {
    AppOptions options;
    options.smoke = hasArg(args, "--smoke");
    options.smokeAcceptProposal = hasArg(args, "--smoke-accept-proposal");
    options.smokeRejectProposal = hasArg(args, "--smoke-reject-proposal");
    options.smokePreviewAudio = hasArg(args, "--smoke-preview-audio");
    options.smokeLoopPreviewAudio = hasArg(args, "--smoke-loop-preview-audio");
    options.smokeContinuousLoopPlayback = hasArg(args, "--smoke-continuous-loop-playback");
    options.smokeVst3ContinuousLoopPlayback = hasArg(args, "--smoke-vst3-continuous-loop-playback");
    options.smokeSf2ContinuousLoopPlayback = hasArg(args, "--smoke-sf2-continuous-loop-playback");
    options.smokeSectionLoopPreviewAudio = hasArg(args, "--smoke-section-loop-preview-audio");
    options.smokeLoopTransportOverdub = hasArg(args, "--smoke-loop-transport-overdub");
    options.smokeVst3PreviewAudio = hasArg(args, "--smoke-vst3-preview-audio");
    options.smokeVst3LoopPreviewAudio = hasArg(args, "--smoke-vst3-loop-preview-audio");
    options.smokeSf2PreviewAudio = hasArg(args, "--smoke-sf2-preview-audio");
    options.smokeAuditionProposalPreview = hasArg(args, "--smoke-audition-proposal-preview");
    options.smokeMoveFirstNote = hasArg(args, "--smoke-move-first-note");
    options.smokeResizeFirstNote = hasArg(args, "--smoke-resize-first-note");
    options.smokePianoRollDragEdit = hasArg(args, "--smoke-piano-roll-drag-edit");
    options.smokeProposalPianoRollDragEdit = hasArg(args, "--smoke-proposal-piano-roll-drag-edit");
    options.smokeDeleteFirstNote = hasArg(args, "--smoke-delete-first-note");
    options.smokeSelectSecondTrack = hasArg(args, "--smoke-select-second-track");
    options.smokeSelectSecondSection = hasArg(args, "--smoke-select-second-section");
    options.smokeCreateNewSong = hasArg(args, "--smoke-create-new-song");
    options.smokeEditFirstProposalNote = hasArg(args, "--smoke-edit-first-proposal-note");
    options.smokePartialAcceptFirstProposalNote = hasArg(args, "--smoke-partial-accept-first-proposal-note");
    options.smokeSoloAuditionFirstProposalNote = hasArg(args, "--smoke-solo-audition-first-proposal-note");
    options.smokeMuteFirstProposalNote = hasArg(args, "--smoke-mute-first-proposal-note");
    options.smokeProposalReviewPanel = hasArg(args, "--smoke-proposal-review-panel");
    options.smokeExportProposalContext = hasArg(args, "--smoke-export-proposal-context");
    options.smokeExportCodexBundle = hasArg(args, "--smoke-export-codex-bundle");
    options.smokeLoadCodexBundleProposal = hasArg(args, "--smoke-load-codex-bundle-proposal");
    options.smokeLoadProposal = hasArg(args, "--smoke-load-proposal");
    options.smokeSaveLoadProject = hasArg(args, "--smoke-save-load-project");
    options.smokeSaveLoadAcceptedProposal = hasArg(args, "--smoke-save-load-accepted-proposal");
    options.smokeExportAcceptedProposalMidi = hasArg(args, "--smoke-export-accepted-proposal-midi");
    options.smokeAddSection = hasArg(args, "--smoke-add-section");
    options.smokeAddRoleTrack = hasArg(args, "--smoke-add-role-track");
    options.smokeTrackControls = hasArg(args, "--smoke-track-controls");
    options.smokeMetronome = hasArg(args, "--smoke-metronome");
    options.smokePlayhead = hasArg(args, "--smoke-playhead");
    options.smokeSelectAudioOutput = hasArg(args, "--smoke-select-audio-output");
    options.smokeDrawNote = hasArg(args, "--smoke-draw-note");
    options.smokeDuplicateSectionVariation = hasArg(args, "--smoke-duplicate-section-variation");
    options.smokeUpdateLoop = hasArg(args, "--smoke-update-loop");
    options.smokeUpdateSectionPurpose = hasArg(args, "--smoke-update-section-purpose");
    options.smokeUpdateLoopPolicy = hasArg(args, "--smoke-update-loop-policy");
    options.smokeUpdateSectionFamily = hasArg(args, "--smoke-update-section-family");
    options.smokeUpdateVariationFamily = hasArg(args, "--smoke-update-variation-family");
    options.smokeUpdatePatternCollection = hasArg(args, "--smoke-update-pattern-collection");
    options.smokeUpdateCallResponseGroup = hasArg(args, "--smoke-update-call-response-group");
    options.smokeUpdateAssetManifest = hasArg(args, "--smoke-update-asset-manifest");
    options.smokeUpdateSkeletonFunction = hasArg(args, "--smoke-update-skeleton-function");
    options.smokeUpdateTempo = hasArg(args, "--smoke-update-tempo");
    options.smokeUpdateGrid = hasArg(args, "--smoke-update-grid");
    options.smokeExportMidi = hasArg(args, "--smoke-export-midi");
    options.smokeUndoRedo = hasArg(args, "--smoke-undo-redo");
    options.smokeRecordNote = hasArg(args, "--smoke-record-note");
    options.smokeMidiInputBridge = hasArg(args, "--smoke-midi-input-bridge");
    options.smokeMidiMonitor = hasArg(args, "--smoke-midi-monitor");
    options.smokeVst3CatalogMidiMonitor = hasArg(args, "--smoke-vst3-catalog-midi-monitor");
    options.smokeSelectMidiInput = hasArg(args, "--smoke-select-midi-input");
    options.smokeLoadCatalog = hasArg(args, "--smoke-load-catalog");
    options.smokeLoadInstrumentCatalog = hasArg(args, "--smoke-load-instrument-catalog");
    options.smokeAssignInstrument = hasArg(args, "--smoke-assign-instrument");
    options.smokeAssignVst3Instrument = hasArg(args, "--smoke-assign-vst3-instrument");
    options.smokeAssignSf2Instrument = hasArg(args, "--smoke-assign-sf2-instrument");
    options.smokeCreateTakeLane = hasArg(args, "--smoke-create-take-lane");
    options.smokePromoteClip = hasArg(args, "--smoke-promote-clip");
    options.smokeGraphStructurePanel = hasArg(args, "--smoke-graph-structure-panel");
    options.newProjectTitle = valueAfter(args, "--new-project-title");
    options.projectPath = valueAfter(args, "--project");
    options.proposalPath = valueAfter(args, "--proposal");
    const auto loadProposal = valueAfter(args, "--load-proposal");
    if (!loadProposal.empty()) {
        options.loadProposalPath = loadProposal;
    }
    const auto contextOutput = valueAfter(args, "--context-output");
    if (!contextOutput.empty()) {
        options.contextOutputPath = contextOutput;
    }
    const auto bundleOutput = valueAfter(args, "--bundle-output-dir");
    if (!bundleOutput.empty()) {
        options.bundleOutputDir = bundleOutput;
    }
    const auto projectState = valueAfter(args, "--project-state");
    if (!projectState.empty()) {
        options.projectStatePath = projectState;
    }
    const auto midiOutput = valueAfter(args, "--midi-output");
    if (!midiOutput.empty()) {
        options.midiOutputPath = midiOutput;
    }
    const auto catalog = valueAfter(args, "--catalog");
    if (!catalog.empty()) {
        options.catalogPath = catalog;
    }
    const auto instrumentCatalog = valueAfter(args, "--instrument-catalog");
    if (!instrumentCatalog.empty()) {
        options.instrumentCatalogPath = instrumentCatalog;
    }
    const auto promptFile = valueAfter(args, "--prompt-file");
    if (!promptFile.empty()) {
        options.promptPath = promptFile;
    }
    const auto styleFile = valueAfter(args, "--style-file");
    if (!styleFile.empty()) {
        options.stylePath = styleFile;
    }
    options.pluginPath = valueAfter(args, "--plugin");
    const auto transpose = valueAfter(args, "--smoke-transpose-first-note");
    if (!transpose.empty()) {
        options.smokeTransposeFirstNote = true;
        options.transposeSemitones = std::stoi(transpose);
    }
    return options;
}

bool viewModelIsUsableForSmoke(const DawViewModel& model, const AppOptions& options) {
    if (!model.validationIssues.empty()
            || model.project.metadata.projectId.empty()
            || model.section.id.empty()
            || model.track.id.empty()) {
        return false;
    }
    if (!options.proposalPath.empty()
            && !options.smokeAcceptProposal
            && !options.smokeRejectProposal
            && !options.smokePartialAcceptFirstProposalNote
            && !model.proposalNotes.empty()) {
        return true;
    }
    return options.proposalPath.empty()
        || options.smokeAcceptProposal
        || options.smokeRejectProposal
        || options.smokePartialAcceptFirstProposalNote;
}

const musicgraph::Section& firstSection(const musicgraph::ProjectState& project) {
    if (project.sections.empty()) {
        throw std::runtime_error("project has no sections");
    }
    return project.sections.front();
}

const musicgraph::Section& sectionById(const musicgraph::ProjectState& project, const std::string& sectionId) {
    const auto section = std::find_if(project.sections.begin(), project.sections.end(), [&](const auto& candidate) {
        return candidate.id == sectionId;
    });
    if (section == project.sections.end()) {
        throw std::runtime_error("section not found: " + sectionId);
    }
    return *section;
}

const musicgraph::InstrumentRoleTrack& firstTrackForSection(
    const musicgraph::ProjectState& project,
    const std::string& sectionId) {
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& candidate) {
        return candidate.sectionId == sectionId;
    });
    if (track == project.tracks.end()) {
        throw std::runtime_error("project has no instrument-role track for current section");
    }
    return *track;
}

const musicgraph::InstrumentRoleTrack& trackById(const musicgraph::ProjectState& project, const std::string& trackId) {
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& candidate) {
        return candidate.id == trackId;
    });
    if (track == project.tracks.end()) {
        throw std::runtime_error("track not found: " + trackId);
    }
    return *track;
}

std::vector<musicgraph::NoteEvent> notesForTrack(const musicgraph::ProjectState& project, const std::string& trackId) {
    std::vector<musicgraph::NoteEvent> notes;
    for (const auto& clip : project.clips) {
        if (clip.trackId != trackId) {
            continue;
        }
        notes.insert(notes.end(), clip.notes.begin(), clip.notes.end());
        for (const auto& takeLane : clip.takeLanes) {
            if (takeLane.active) {
                notes.insert(notes.end(), takeLane.notes.begin(), takeLane.notes.end());
            }
        }
    }
    std::sort(notes.begin(), notes.end(), [](const auto& left, const auto& right) {
        if (left.startBeat != right.startBeat) {
            return left.startBeat < right.startBeat;
        }
        return left.pitch < right.pitch;
    });
    return notes;
}

bool proposalIsVisibleForSelection(const DawViewModel& model) {
    return model.proposal.has_value()
        && (model.proposal->status == musicgraph::ProposalStatus::Pending
            || model.proposal->status == musicgraph::ProposalStatus::Auditioned)
        && model.proposal->sectionId == model.section.id
        && model.proposal->trackId == model.track.id;
}

void refreshViewModel(DawViewModel& model) {
    model.validationIssues.clear();
    for (const auto& issue : musicgraph::validateProjectState(model.project)) {
        model.validationIssues.push_back(issue.message);
    }
    if (!model.section.id.empty()) {
        model.section = sectionById(model.project, model.section.id);
    }
    if (!model.track.id.empty()) {
        model.track = trackById(model.project, model.track.id);
    }
    model.committedNotes = notesForTrack(model.project, model.track.id);
    model.proposalNotes = proposalIsVisibleForSelection(model)
        ? model.proposal->notes
        : std::vector<musicgraph::NoteEvent>{};
    model.mutedProposalNoteIndices.erase(
        std::remove_if(model.mutedProposalNoteIndices.begin(), model.mutedProposalNoteIndices.end(), [&](std::size_t index) {
            return index >= model.proposalNotes.size();
        }),
        model.mutedProposalNoteIndices.end());
    model.inspection = musicgraph::inspectProjectGraph(model.project, model.section.id, model.track.id);
}

bool proposalNoteIsMuted(const DawViewModel& model, std::size_t noteIndex) {
    return std::find(model.mutedProposalNoteIndices.begin(), model.mutedProposalNoteIndices.end(), noteIndex)
        != model.mutedProposalNoteIndices.end();
}

void toggleProposalNoteMuted(DawViewModel& model, std::size_t noteIndex) {
    if (noteIndex >= model.proposalNotes.size()) {
        throw std::runtime_error("selected proposal note index is out of range");
    }
    const auto found = std::find(model.mutedProposalNoteIndices.begin(), model.mutedProposalNoteIndices.end(), noteIndex);
    if (found == model.mutedProposalNoteIndices.end()) {
        model.mutedProposalNoteIndices.push_back(noteIndex);
        std::sort(model.mutedProposalNoteIndices.begin(), model.mutedProposalNoteIndices.end());
    } else {
        model.mutedProposalNoteIndices.erase(found);
    }
}

std::vector<musicgraph::NoteEvent> unmutedProposalNotes(const DawViewModel& model) {
    std::vector<musicgraph::NoteEvent> notes;
    for (std::size_t index = 0; index < model.proposalNotes.size(); ++index) {
        if (!proposalNoteIsMuted(model, index)) {
            notes.push_back(model.proposalNotes[index]);
        }
    }
    return notes;
}

void selectTrack(DawViewModel& model, const std::string& trackId) {
    const auto& track = trackById(model.project, trackId);
    model.track = track;
    model.section = sectionById(model.project, track.sectionId);
    model.mutedProposalNoteIndices.clear();
    refreshViewModel(model);
}

void selectSection(DawViewModel& model, const std::string& sectionId) {
    model.section = sectionById(model.project, sectionId);
    model.track = firstTrackForSection(model.project, sectionId);
    model.mutedProposalNoteIndices.clear();
    refreshViewModel(model);
}

juce::Rectangle<int> trackControlFlagsArea(juce::Rectangle<int> row) {
    return row.reduced(9, 0).removeFromLeft(42);
}

TrackControlFlag trackControlFlagForPoint(juce::Rectangle<int> row, juce::Point<int> point) {
    const auto flags = trackControlFlagsArea(row);
    if (!flags.contains(point)) {
        return TrackControlFlag::None;
    }
    const int cellWidth = std::max(1, flags.getWidth() / 3);
    const int localX = point.x - flags.getX();
    if (localX < cellWidth) {
        return TrackControlFlag::Mute;
    }
    if (localX < cellWidth * 2) {
        return TrackControlFlag::Solo;
    }
    return TrackControlFlag::RecordArm;
}

std::string trackControlFlagLabel(TrackControlFlag flag) {
    switch (flag) {
    case TrackControlFlag::Mute:
        return "mute";
    case TrackControlFlag::Solo:
        return "solo";
    case TrackControlFlag::RecordArm:
        return "record arm";
    case TrackControlFlag::None:
        break;
    }
    return "none";
}

void toggleTrackControl(DawViewModel& model, const std::string& trackId, TrackControlFlag flag) {
    const auto track = trackById(model.project, trackId);
    switch (flag) {
    case TrackControlFlag::Mute:
        musicgraph::setTrackMuted(model.project, trackId, !track.muted);
        break;
    case TrackControlFlag::Solo:
        musicgraph::setTrackSoloed(model.project, trackId, !track.soloed);
        break;
    case TrackControlFlag::RecordArm:
        musicgraph::setTrackRecordArmed(model.project, trackId, !track.recordArmed);
        break;
    case TrackControlFlag::None:
        return;
    }
    selectTrack(model, trackId);
}

std::string idToken(std::string value) {
    for (auto& character : value) {
        const auto code = static_cast<unsigned char>(character);
        if (!std::isalnum(code)) {
            character = '-';
        }
    }
    value.erase(std::remove(value.begin(), value.end(), '-'), value.end());
    return value.empty() ? "item" : value;
}

bool sectionExists(const musicgraph::ProjectState& project, const std::string& sectionId) {
    return std::any_of(project.sections.begin(), project.sections.end(), [&](const auto& section) {
        return section.id == sectionId;
    });
}

bool skeletonExists(const musicgraph::ProjectState& project, const std::string& skeletonId) {
    return std::any_of(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const auto& skeleton) {
        return skeleton.id == skeletonId;
    });
}

bool clipExists(const musicgraph::ProjectState& project, const std::string& clipId) {
    return std::any_of(project.clips.begin(), project.clips.end(), [&](const auto& clip) {
        return clip.id == clipId;
    });
}

bool trackExists(const musicgraph::ProjectState& project, const std::string& trackId) {
    return std::any_of(project.tracks.begin(), project.tracks.end(), [&](const auto& track) {
        return track.id == trackId;
    });
}

musicgraph::Clip* clipForSelection(musicgraph::ProjectState& project, const DawViewModel& model) {
    auto clip = std::find_if(project.clips.begin(), project.clips.end(), [&](const auto& candidate) {
        return candidate.sectionId == model.section.id && candidate.trackId == model.track.id;
    });
    return clip == project.clips.end() ? nullptr : &*clip;
}

const musicgraph::Clip* clipForSelection(const musicgraph::ProjectState& project, const DawViewModel& model) {
    auto clip = std::find_if(project.clips.begin(), project.clips.end(), [&](const auto& candidate) {
        return candidate.sectionId == model.section.id && candidate.trackId == model.track.id;
    });
    return clip == project.clips.end() ? nullptr : &*clip;
}

double maxSectionLoopEnd(const musicgraph::ProjectState& project) {
    double endBeat = 0.0;
    for (const auto& section : project.sections) {
        endBeat = std::max(endBeat, section.loop.endBeat);
    }
    return endBeat;
}

void addAuthoredSection(DawViewModel& model) {
    const double startBeat = maxSectionLoopEnd(model.project);
    std::size_t index = model.project.sections.size() + 1;
    std::string sectionId;
    do {
        sectionId = "section:juce:" + std::to_string(index++);
    } while (sectionExists(model.project, sectionId));

    musicgraph::addSectionToProject(model.project, {
        sectionId,
        "Part " + std::to_string(model.project.sections.size() + 1),
        "user_section",
        {startBeat, startBeat + 4.0}
    });
    const auto token = idToken(sectionId);
    const auto trackId = "track:bass:" + token;
    musicgraph::addRoleTrackToSection(model.project, sectionId, "skeleton:" + token + ":loop", "loop",
        {trackId, sectionId, "bass", "instrument:builtin:sine"},
        {"clip:bass:" + token, sectionId, trackId, {}});
    selectSection(model, sectionId);
}

musicgraph::Section duplicateActiveSectionAsVariation(DawViewModel& model) {
    const auto token = idToken(model.section.id);
    double nextStartBeat = model.section.loop.endBeat;
    for (const auto& section : model.project.sections) {
        nextStartBeat = std::max(nextStartBeat, section.loop.endBeat);
    }

    const double loopLength = model.section.loop.endBeat - model.section.loop.startBeat;
    if (loopLength <= 0.0) {
        throw std::runtime_error("active section loop is invalid");
    }

    std::size_t index = 1;
    std::string sectionId;
    do {
        sectionId = "section:variation:" + token + ":" + std::to_string(index++);
    } while (std::any_of(model.project.sections.begin(), model.project.sections.end(), [&](const auto& section) {
        return section.id == sectionId;
    }));

    musicgraph::Section variation{
        sectionId,
        model.section.name + " Variation",
        model.section.purpose,
        {nextStartBeat, nextStartBeat + loopLength}
    };
    auto created = musicgraph::duplicateSectionAsVariation(model.project, model.section.id, variation);
    selectSection(model, created.id);
    return created;
}

void addLeadRoleTrackToSelection(DawViewModel& model) {
    const auto token = idToken(model.section.id);
    std::size_t index = 1;
    std::string suffix;
    std::string trackId;
    std::string skeletonId;
    std::string clipId;
    do {
        suffix = index == 1 ? token : token + std::to_string(index);
        trackId = "track:lead:" + suffix;
        skeletonId = "skeleton:" + suffix + ":lead";
        clipId = "clip:lead:" + suffix;
        ++index;
    } while (trackExists(model.project, trackId)
        || skeletonExists(model.project, skeletonId)
        || clipExists(model.project, clipId)
    );

    musicgraph::addRoleTrackToSection(model.project, model.section.id, skeletonId, "response",
        {trackId, model.section.id, "lead", "instrument:builtin:sine"},
        {clipId, model.section.id, trackId, {}});
    selectTrack(model, trackId);
}

void shortenSelectedLoop(DawViewModel& model) {
    const double startBeat = model.section.loop.startBeat;
    const double endBeat = startBeat + 2.0;
    musicgraph::updateSectionLoop(model.project, model.section.id, {startBeat, endBeat});
    model.section = sectionById(model.project, model.section.id);
    refreshViewModel(model);
}

std::string nextSectionPurpose(const std::string& currentPurpose) {
    const std::vector<std::string> purposes = {
        "intro",
        "main_theme",
        "build_up",
        "break_down",
        "climax",
        "return"
    };
    const auto current = std::find(purposes.begin(), purposes.end(), currentPurpose);
    if (current == purposes.end() || current + 1 == purposes.end()) {
        return purposes.front();
    }
    return *(current + 1);
}

std::string cycleSelectedSectionPurpose(DawViewModel& model) {
    const auto purpose = nextSectionPurpose(model.section.purpose);
    musicgraph::updateSectionPurpose(model.project, model.section.id, purpose);
    model.section = sectionById(model.project, model.section.id);
    refreshViewModel(model);
    return purpose;
}

std::string nextSectionLoopPolicy(const std::string& currentPolicy) {
    const std::vector<std::string> policies = {
        "loop",
        "play_once",
        "loop_with_fill"
    };
    const auto current = std::find(policies.begin(), policies.end(), currentPolicy);
    if (current == policies.end() || current + 1 == policies.end()) {
        return policies.front();
    }
    return *(current + 1);
}

std::string cycleSelectedSectionLoopPolicy(DawViewModel& model) {
    const auto policy = nextSectionLoopPolicy(model.section.loopPolicy);
    musicgraph::updateSectionLoopPolicy(model.project, model.section.id, policy);
    model.section = sectionById(model.project, model.section.id);
    refreshViewModel(model);
    return policy;
}

std::string nextSectionFamilyMode(const std::string& currentMode) {
    const std::vector<std::string> modes = {
        "new",
        "variation",
        "return"
    };
    const auto current = std::find(modes.begin(), modes.end(), currentMode);
    if (current == modes.end() || current + 1 == modes.end()) {
        return modes.front();
    }
    return *(current + 1);
}

musicgraph::SectionFamily updateSelectedSectionFamily(DawViewModel& model) {
    musicgraph::SectionFamily family;
    family.id = "section-family:" + model.section.id + ":authored";
    family.name = model.section.name.empty() ? model.section.id + " family" : model.section.name + " family";
    family.purpose = model.section.purpose.empty() ? "unspecified" : model.section.purpose;
    family.mode = nextSectionFamilyMode(model.inspection.currentSectionFamilyMode);
    musicgraph::updateSectionFamily(model.project, model.section.id, family);
    refreshViewModel(model);
    return family;
}

std::string nextVariationFamilyType(const std::string& currentType) {
    const std::vector<std::string> types = {
        "motif_variation",
        "rhythmic_variation",
        "simplification"
    };
    const auto current = std::find(types.begin(), types.end(), currentType);
    if (current == types.end() || current + 1 == types.end()) {
        return types.front();
    }
    return *(current + 1);
}

musicgraph::VariationFamily updateSelectedTrackVariationFamily(DawViewModel& model) {
    if (model.inspection.currentTrackCanonicalPatternIds.empty()) {
        throw std::runtime_error("selected track has no canonical pattern");
    }
    const auto canonicalPatternId = model.inspection.currentTrackCanonicalPatternIds.front();
    const auto currentType = model.inspection.currentTrackVariationFamilies.empty()
        ? std::string{}
        : model.inspection.currentTrackVariationFamilies.front().variationType;
    musicgraph::VariationFamily family;
    family.id = "variation-family:" + canonicalPatternId + ":authored";
    family.name = model.track.role.empty() ? canonicalPatternId + " variations" : model.track.role + " variations";
    family.variationType = nextVariationFamilyType(currentType);
    musicgraph::updateCanonicalPatternVariationFamily(model.project, canonicalPatternId, family);
    refreshViewModel(model);
    return family;
}

musicgraph::PatternCollection updateSelectedTrackPatternCollection(DawViewModel& model) {
    if (model.inspection.currentTrackCanonicalPatternIds.empty()) {
        throw std::runtime_error("selected track has no canonical pattern");
    }
    const auto canonicalPatternId = model.inspection.currentTrackCanonicalPatternIds.front();
    musicgraph::PatternCollection collection;
    collection.id = "collection:" + canonicalPatternId + ":authored";
    collection.name = model.track.role.empty() ? canonicalPatternId + " collection" : model.track.role + " collection";
    musicgraph::updateCanonicalPatternCollection(model.project, canonicalPatternId, collection);
    refreshViewModel(model);
    return collection;
}

musicgraph::CallResponseGroup updateSelectedTrackCallResponseGroup(DawViewModel& model) {
    if (model.inspection.currentTrackSubsectionSkeletonId.empty()) {
        throw std::runtime_error("selected track has no subsection skeleton");
    }
    musicgraph::CallResponseGroup group;
    group.id = "call-response:" + model.inspection.currentTrackSubsectionSkeletonId + ":authored";
    group.name = model.track.role.empty() ? model.inspection.currentTrackSubsectionSkeletonId + " call response" : model.track.role + " call response";
    musicgraph::updateSubsectionSkeletonCallResponseGroup(model.project, model.inspection.currentTrackSubsectionSkeletonId, group);
    refreshViewModel(model);
    return group;
}

musicgraph::SectionAssetManifest selectedSectionAssetManifest(const DawViewModel& model) {
    musicgraph::SectionAssetManifest manifest;
    manifest.sectionId = model.section.id;
    for (const auto& track : model.project.tracks) {
        if (track.sectionId != model.section.id) {
            continue;
        }
        manifest.roleAssets.push_back({
            track.id,
            track.role,
            track.role.empty() ? track.id : track.role,
            true
        });
    }
    return manifest;
}

std::size_t refreshSelectedSectionAssetManifest(DawViewModel& model) {
    auto manifest = selectedSectionAssetManifest(model);
    const auto assetCount = manifest.roleAssets.size();
    musicgraph::updateSectionAssetManifest(model.project, manifest);
    refreshViewModel(model);
    return assetCount;
}

std::string nextSkeletonFunction(const std::string& currentFunction) {
    const std::vector<std::string> functions = {
        "loop",
        "fill",
        "call",
        "response",
        "motif_seed",
        "motif_variation"
    };
    const auto current = std::find(functions.begin(), functions.end(), currentFunction);
    if (current == functions.end() || current + 1 == functions.end()) {
        return functions.front();
    }
    return *(current + 1);
}

std::string cycleSelectedTrackSkeletonFunction(DawViewModel& model) {
    if (model.inspection.currentTrackSubsectionSkeletonId.empty()) {
        throw std::runtime_error("selected track has no subsection skeleton");
    }
    const auto function = nextSkeletonFunction(model.inspection.currentTrackSubsectionSkeletonFunction);
    musicgraph::updateSubsectionSkeletonFunction(model.project, model.inspection.currentTrackSubsectionSkeletonId, function);
    refreshViewModel(model);
    return function;
}

double currentProjectTempoBpm(const musicgraph::ProjectState& project) {
    return musicgraph::engine::tempoBpmAtBeat(project, 0.0);
}

double nextProjectTempoBpm(double currentBpm) {
    return currentBpm < 110.0 ? 128.0 : 96.0;
}

double cycleProjectTempo(DawViewModel& model) {
    const double bpm = nextProjectTempoBpm(currentProjectTempoBpm(model.project));
    musicgraph::updateProjectTempoAtBeat(model.project, 0.0, bpm);
    refreshViewModel(model);
    return bpm;
}

double nextQuantizeGridSize(double currentGridSize) {
    const std::vector<double> sizes = {1.0, 0.5, 0.25, 0.125};
    const auto current = std::find_if(sizes.begin(), sizes.end(), [&](double candidate) {
        return std::abs(candidate - currentGridSize) <= musicgraph::kBeatEpsilon;
    });
    if (current == sizes.end() || current + 1 == sizes.end()) {
        return sizes.front();
    }
    return *(current + 1);
}

juce::String quantizeGridLabel(double gridSize) {
    if (std::abs(gridSize - 1.0) <= musicgraph::kBeatEpsilon) {
        return "1/4";
    }
    if (std::abs(gridSize - 0.5) <= musicgraph::kBeatEpsilon) {
        return "1/8";
    }
    if (std::abs(gridSize - 0.25) <= musicgraph::kBeatEpsilon) {
        return "1/16";
    }
    if (std::abs(gridSize - 0.125) <= musicgraph::kBeatEpsilon) {
        return "1/32";
    }
    return juce::String(gridSize, 3) + " beat";
}

double cycleQuantizeGrid(DawViewModel& model) {
    model.gridSize = nextQuantizeGridSize(model.gridSize);
    return model.gridSize;
}

bool trackIsRecordArmed(const musicgraph::ProjectState& project, const std::string& trackId) {
    return trackById(project, trackId).recordArmed;
}

void requireTrackRecordArmed(const musicgraph::ProjectState& project, const std::string& trackId) {
    if (!trackIsRecordArmed(project, trackId)) {
        throw std::runtime_error("selected track is not record armed");
    }
}

musicgraph::engine::MidiNoteCommitDrainResult drainMidiInputQueueWithoutRecording(AppMidiQueue& queue) {
    musicgraph::engine::MidiNoteCommitDrainResult result;
    result.droppedEvents = queue.droppedCount();

    musicgraph::engine::RealtimeEvent event;
    while (queue.tryPop(event)) {
        ++result.consumedEvents;
        ++result.ignoredEvents;
    }
    return result;
}

musicgraph::NoteEvent recordSimulatedNextGridNote(DawViewModel& model) {
    requireTrackRecordArmed(model.project, model.track.id);
    const double rawOnBeat = model.section.loop.startBeat + 1.01;
    const double rawOffBeat = model.section.loop.startBeat + 1.37;
    const int pitch = model.track.role == "lead" ? 64 : 40;
    auto note = musicgraph::recordQuantizedMidiNote(
        model.project,
        model.section.id,
        model.track.id,
        pitch,
        92,
        rawOnBeat,
        rawOffBeat,
        model.gridSize);
    refreshViewModel(model);
    return note;
}

musicgraph::engine::MidiNoteCommitDrainResult drainMidiInputQueue(
    DawViewModel& model,
    AppMidiQueue& queue,
    musicgraph::engine::MidiRawNoteCommitter& committer) {
    const auto targetTrackId = model.activeLoopTransport.has_value()
        ? model.activeLoopTransport->trackId
        : model.track.id;
    if (!trackIsRecordArmed(model.project, targetTrackId)) {
        auto result = drainMidiInputQueueWithoutRecording(queue);
        refreshViewModel(model);
        return result;
    }
    auto result = model.activeLoopTransport.has_value()
        ? committer.drainQueuedMidiNotesIntoLoopTransport(queue, model.project, *model.activeLoopTransport)
        : committer.drainQueuedMidiNotesIntoProject(
            queue,
            model.project,
            model.section.id,
            model.track.id,
            model.gridSize);
    refreshViewModel(model);
    return result;
}

musicgraph::engine::MidiMonitorDrainResult drainMidiMonitorQueue(DawViewModel& model, AppMidiQueue& queue) {
    auto transport = model.activeLoopTransport.has_value()
        ? *model.activeLoopTransport
        : musicgraph::createLoopTransport(model.project, model.section.id, model.track.id, model.gridSize);
    if (!queue.empty()) {
        musicgraph::engine::RealtimeEvent firstEvent;
        if (queue.tryPop(firstEvent)) {
            transport.absoluteBeat = firstEvent.timestampBeats;
            AppMidiQueue replayQueue;
            replayQueue.tryPush(firstEvent);
            musicgraph::engine::RealtimeEvent nextEvent;
            while (queue.tryPop(nextEvent)) {
                replayQueue.tryPush(nextEvent);
            }
            return musicgraph::engine::drainMidiNoteOnsToMonitorNotes(replayQueue, model.project, transport);
        }
    }
    return musicgraph::engine::drainMidiNoteOnsToMonitorNotes(queue, model.project, transport);
}

musicgraph::LoopTransport startSelectedLoopTransport(DawViewModel& model) {
    model.activeLoopTransport = musicgraph::createLoopTransport(model.project, model.section.id, model.track.id, model.gridSize);
    return *model.activeLoopTransport;
}

void stopSelectedLoopTransport(DawViewModel& model) {
    model.activeLoopTransport.reset();
}

double elapsedBeatsForSeconds(const musicgraph::ProjectState& project, double startBeat, double elapsedSeconds) {
    if (elapsedSeconds < 0.0) {
        throw std::runtime_error("elapsed seconds must not be negative");
    }
    double remainingSeconds = elapsedSeconds;
    double beat = startBeat;
    while (remainingSeconds > musicgraph::kBeatEpsilon) {
        const double bpm = musicgraph::engine::tempoBpmAtBeat(project.tempoMap, beat);
        const double beatsPerSecond = bpm / 60.0;
        const double nextTempoBeat = musicgraph::engine::nextTempoChangeBeatAfter(project.tempoMap, beat);
        if (std::isfinite(nextTempoBeat)) {
            const double secondsToChange = std::max(0.0, (nextTempoBeat - beat) / beatsPerSecond);
            if (secondsToChange <= remainingSeconds + musicgraph::kBeatEpsilon) {
                beat = nextTempoBeat;
                remainingSeconds -= secondsToChange;
                continue;
            }
        }
        beat += remainingSeconds * beatsPerSecond;
        remainingSeconds = 0.0;
    }
    return std::max(0.0, beat - startBeat);
}

musicgraph::LoopTransportAdvance advanceActiveLoopTransportForSeconds(DawViewModel& model, double elapsedSeconds) {
    if (!model.activeLoopTransport.has_value()) {
        throw std::runtime_error("active loop transport is not running");
    }
    const double elapsedBeats = elapsedBeatsForSeconds(model.project, model.activeLoopTransport->absoluteBeat, elapsedSeconds);
    return musicgraph::advanceLoopTransport(model.project, *model.activeLoopTransport, elapsedBeats);
}

float pianoRollBeatX(juce::Rectangle<int> roll, double startBeat, double beatSpan, double beat) {
    return roll.getX() + static_cast<float>((beat - startBeat) / std::max(1.0, beatSpan) * roll.getWidth());
}

std::pair<float, float> pianoRollLoopBoundaryXs(juce::Rectangle<int> roll, const musicgraph::Section& section, double beatSpan) {
    return {
        pianoRollBeatX(roll, section.loop.startBeat, beatSpan, section.loop.startBeat),
        pianoRollBeatX(roll, section.loop.startBeat, beatSpan, section.loop.endBeat)
    };
}

float pianoRollPlayheadX(juce::Rectangle<int> roll, const DawViewModel& model, double beatSpan) {
    const double beat = model.activeLoopTransport.has_value()
        ? model.activeLoopTransport->cursorBeat
        : model.section.loop.startBeat;
    return pianoRollBeatX(roll, model.section.loop.startBeat, beatSpan, beat);
}

std::vector<AudioOutputDeviceChoice> audioOutputDeviceChoices(juce::AudioDeviceManager& manager) {
    std::vector<AudioOutputDeviceChoice> choices;
    auto& types = manager.getAvailableDeviceTypes();
    for (auto* type : types) {
        if (type == nullptr) {
            continue;
        }
        type->scanForDevices();
        for (const auto& deviceName : type->getDeviceNames(false)) {
            if (deviceName.isNotEmpty()) {
                choices.push_back({type->getTypeName(), deviceName});
            }
        }
    }
    return choices;
}

AudioOutputDeviceChoice currentAudioOutputDeviceChoice(juce::AudioDeviceManager& manager) {
    juce::String typeName = manager.getCurrentAudioDeviceType();
    juce::String deviceName;
    if (auto* device = manager.getCurrentAudioDevice()) {
        deviceName = device->getName();
    }
    if (deviceName.isEmpty()) {
        const auto setup = manager.getAudioDeviceSetup();
        deviceName = setup.outputDeviceName;
    }
    return {std::move(typeName), std::move(deviceName)};
}

AudioOutputDeviceChoice selectNextAudioOutputDevice(juce::AudioDeviceManager& manager) {
    const auto choices = audioOutputDeviceChoices(manager);
    if (choices.empty()) {
        throw std::runtime_error("no JUCE audio output devices available");
    }

    const auto current = currentAudioOutputDeviceChoice(manager);
    auto currentIndex = choices.end();
    if (current.deviceName.isNotEmpty()) {
        currentIndex = std::find_if(choices.begin(), choices.end(), [&](const auto& choice) {
            return choice.typeName == current.typeName && choice.deviceName == current.deviceName;
        });
    }
    const std::size_t nextIndex = currentIndex == choices.end()
        ? 0
        : (static_cast<std::size_t>(std::distance(choices.begin(), currentIndex)) + 1) % choices.size();
    const auto selected = choices[nextIndex];

    if (manager.getCurrentAudioDeviceType() != selected.typeName) {
        manager.setCurrentAudioDeviceType(selected.typeName, true);
    }
    auto setup = manager.getAudioDeviceSetup();
    setup.outputDeviceName = selected.deviceName;
    setup.inputDeviceName = {};
    setup.useDefaultOutputChannels = true;
    setup.useDefaultInputChannels = false;
    const auto error = manager.setAudioDeviceSetup(setup, true);
    if (error.isNotEmpty()) {
        throw std::runtime_error("failed to select JUCE audio output: " + error.toStdString());
    }
    return currentAudioOutputDeviceChoice(manager);
}

std::size_t nextMidiInputDeviceIndex(const std::vector<std::string>& deviceIds, const std::string& activeDeviceId) {
    if (deviceIds.empty()) {
        throw std::runtime_error("no MIDI input devices available");
    }
    const auto active = std::find(deviceIds.begin(), deviceIds.end(), activeDeviceId);
    if (active == deviceIds.end()) {
        return 0;
    }
    const auto next = static_cast<std::size_t>(std::distance(deviceIds.begin(), active)) + 1;
    return next < deviceIds.size() ? next : 0;
}

std::vector<std::string> midiInputDeviceIds(const juce::Array<juce::MidiDeviceInfo>& devices) {
    std::vector<std::string> ids;
    ids.reserve(static_cast<std::size_t>(devices.size()));
    for (const auto& device : devices) {
        ids.push_back(device.identifier.toStdString());
    }
    return ids;
}

void validateMidiInputSelectionPolicyForSmoke() {
    const std::vector<std::string> ids = {"midi:a", "midi:b", "midi:c"};
    if (nextMidiInputDeviceIndex(ids, "") != 0
            || nextMidiInputDeviceIndex(ids, "midi:a") != 1
            || nextMidiInputDeviceIndex(ids, "midi:b") != 2
            || nextMidiInputDeviceIndex(ids, "midi:c") != 0
            || nextMidiInputDeviceIndex(ids, "missing") != 0) {
        throw std::runtime_error("MIDI input selection policy did not choose first, next, and wrapped devices");
    }
}

void refreshSelectionAfterHistoryChange(
    DawViewModel& model,
    const std::string& preferredSectionId,
    const std::string& preferredTrackId) {
    const auto keepTrack = std::find_if(model.project.tracks.begin(), model.project.tracks.end(), [&](const auto& track) {
        return track.id == preferredTrackId;
    });
    if (keepTrack != model.project.tracks.end()) {
        model.track = *keepTrack;
        model.section = sectionById(model.project, model.track.sectionId);
    } else {
        const auto keepSection = std::find_if(model.project.sections.begin(), model.project.sections.end(), [&](const auto& section) {
            return section.id == preferredSectionId;
        });
        if (keepSection != model.project.sections.end()) {
            model.section = *keepSection;
        } else {
            model.section = firstSection(model.project);
        }
        model.track = firstTrackForSection(model.project, model.section.id);
    }
    model.proposal = activeProposalForSelection(model.project, model.section.id, model.track.id);
    refreshViewModel(model);
}

bool projectHasProposal(const musicgraph::ProjectState& project, const std::string& proposalId) {
    return std::any_of(project.proposals.begin(), project.proposals.end(), [&](const auto& proposal) {
        return proposal.id == proposalId;
    });
}

std::optional<musicgraph::Proposal> activeProposalForSelection(
    const musicgraph::ProjectState& project,
    const std::string& sectionId,
    const std::string& trackId) {
    const auto proposal = std::find_if(project.proposals.begin(), project.proposals.end(), [&](const auto& candidate) {
        return candidate.sectionId == sectionId
            && candidate.trackId == trackId
            && (candidate.status == musicgraph::ProposalStatus::Pending
                || candidate.status == musicgraph::ProposalStatus::Auditioned);
    });
    if (proposal == project.proposals.end()) {
        return std::nullopt;
    }
    return *proposal;
}

void ensureProposalInProject(DawViewModel& model) {
    if (!model.proposal.has_value()) {
        throw std::runtime_error("no proposal loaded");
    }
    if (!projectHasProposal(model.project, model.proposal->id)) {
        musicgraph::addPendingProposal(model.project, *model.proposal);
    }
}

void acceptActiveProposal(DawViewModel& model) {
    ensureProposalInProject(model);
    musicgraph::acceptProposalIntoProject(model.project, model.proposal->id);
    model.proposal->status = musicgraph::ProposalStatus::Accepted;
    model.proposalNotes.clear();
    model.mutedProposalNoteIndices.clear();
    refreshViewModel(model);
}

void rejectActiveProposal(DawViewModel& model) {
    ensureProposalInProject(model);
    musicgraph::rejectProposal(model.project, model.proposal->id);
    model.proposal = activeProposalForSelection(model.project, model.section.id, model.track.id);
    model.proposalNotes.clear();
    model.mutedProposalNoteIndices.clear();
    refreshViewModel(model);
}

std::optional<std::string> provenanceValue(const musicgraph::NoteEvent& note, const std::string& prefix) {
    for (const auto& provenance : note.provenanceIds) {
        if (provenance.rfind(prefix, 0) == 0) {
            return provenance.substr(prefix.size());
        }
    }
    return std::nullopt;
}

constexpr const char* kProposalContextDigestProvenancePrefix = "proposal-context-digest:";

bool noteHasProvenance(const musicgraph::NoteEvent& note, const std::string& provenance) {
    return std::find(note.provenanceIds.begin(), note.provenanceIds.end(), provenance) != note.provenanceIds.end();
}

bool noteHasProvenancePrefix(const musicgraph::NoteEvent& note, const std::string& prefix) {
    return provenanceValue(note, prefix).has_value();
}

void appendUniqueProvenance(musicgraph::NoteEvent& note, const std::string& provenance) {
    if (!noteHasProvenance(note, provenance)) {
        note.provenanceIds.push_back(provenance);
    }
}

void appendProposalContextDigestProvenance(musicgraph::Proposal& proposal, const std::string& digest) {
    const auto provenance = std::string(kProposalContextDigestProvenancePrefix) + digest;
    for (auto& note : proposal.notes) {
        appendUniqueProvenance(note, provenance);
    }
}

bool proposalRequiresCatalogContext(const musicgraph::Proposal& proposal) {
    if (!proposal.catalogEvidence.empty()) {
        return true;
    }
    return std::any_of(proposal.notes.begin(), proposal.notes.end(), [](const auto& note) {
        return provenanceValue(note, "source-catalog-pattern:").has_value()
            || provenanceValue(note, "source-catalog-start-tick:").has_value();
    });
}

void validateProposalImportForSelection(const DawViewModel& model, const musicgraph::Proposal& proposal) {
    musicgraph::validatePendingProposalImport(model.project, proposal, model.section.id, model.track.id, model.track.role);
}

void installProposalForSelection(DawViewModel& model, musicgraph::Proposal proposal) {
    validateProposalImportForSelection(model, proposal);
    model.mutedProposalNoteIndices.clear();
    model.proposal = std::move(proposal);
    refreshViewModel(model);
}

void loadProposalForSelection(DawViewModel& model, const std::string& path) {
    installProposalForSelection(model, musicgraph::parseProposalJson(readTextFile(path)));
}

std::filesystem::path codexBundleProposalPath(const std::string& directory) {
    return std::filesystem::path(directory) / "proposal.pending.json";
}

std::optional<std::string> manifestStringField(const std::string& manifest, const std::string& field) {
    const auto fieldToken = "\"" + field + "\"";
    const auto fieldPosition = manifest.find(fieldToken);
    if (fieldPosition == std::string::npos) {
        return std::nullopt;
    }
    const auto colonPosition = manifest.find(':', fieldPosition + fieldToken.size());
    if (colonPosition == std::string::npos) {
        return std::nullopt;
    }
    const auto quotePosition = manifest.find('"', colonPosition + 1);
    if (quotePosition == std::string::npos) {
        return std::nullopt;
    }
    std::string value;
    bool escaping = false;
    for (std::size_t index = quotePosition + 1; index < manifest.size(); ++index) {
        const auto ch = manifest[index];
        if (escaping) {
            value.push_back(ch);
            escaping = false;
            continue;
        }
        if (ch == '\\') {
            escaping = true;
            continue;
        }
        if (ch == '"') {
            return value;
        }
        value.push_back(ch);
    }
    return std::nullopt;
}

std::optional<std::string> validateCodexBundleManifestForSelection(
    const DawViewModel& model,
    const std::string& directory,
    const musicgraph::Proposal& proposal) {
    const auto root = std::filesystem::path(directory);
    const auto manifest = readTextFile((root / "workflow.manifest.json").string());
    const auto contextPath = root / "proposal-context.json";
    std::optional<std::string> contextText;
    std::optional<std::string> verifiedContextDigest;
    auto requireManifestText = [&](const std::string& text, const std::string& message) {
        if (manifest.find(text) == std::string::npos) {
            throw std::runtime_error(message);
        }
    };

    requireManifestText("\"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"",
        "Codex bundle manifest schemaVersion is not supported");
    requireManifestText("\"contextFile\": \"proposal-context.json\"",
        "Codex bundle manifest must reference proposal-context.json");
    requireManifestText("\"expectedProposalFile\": \"proposal.pending.json\"",
        "Codex bundle manifest must expect proposal.pending.json");
    requireManifestText("\"promptFile\": \"CODEX_PROMPT.md\"",
        "Codex bundle manifest must reference CODEX_PROMPT.md");
    requireManifestText("\"requestId\":",
        "Codex bundle manifest must include requestId");
    requireManifestText("\"request\":",
        "Codex bundle manifest must include request metadata");
    requireManifestText("\"structureContext\":",
        "Codex bundle manifest must include structureContext");
    requireManifestText("\"pipelineFunctions\":",
        "Codex bundle manifest structureContext must include pipelineFunctions");
    requireManifestText("\"recursiveRoot\":",
        "Codex bundle manifest structureContext must include recursiveRoot");
    requireManifestText("\"kind\": \"complete_song\"",
        "Codex bundle manifest recursiveRoot must be complete_song");
    requireManifestText("\"catalogContext\":",
        "Codex bundle manifest must include catalogContext");
    requireManifestText("\"hasMusicalQuery\":",
        "Codex bundle manifest catalogContext must include hasMusicalQuery");
    requireManifestText("\"hasQueryEvidence\":",
        "Codex bundle manifest catalogContext must include hasQueryEvidence");
    requireManifestText("\"hasDetailEvidence\":",
        "Codex bundle manifest catalogContext must include hasDetailEvidence");
    requireManifestText("\"hasNoteEvidence\":",
        "Codex bundle manifest catalogContext must include hasNoteEvidence");
    requireManifestText("\"rules\":",
        "Codex bundle manifest must include workflow rules");
    requireManifestText("\"sectionId\": " + jsonString(model.section.id),
        "Codex bundle manifest section does not match the active section");
    requireManifestText("\"trackId\": " + jsonString(model.track.id),
        "Codex bundle manifest track does not match the active track");
    requireManifestText("\"instrumentRole\": " + jsonString(model.track.role),
        "Codex bundle manifest role does not match the active track");
    if (!proposal.prompt.empty()) {
        requireManifestText("\"prompt\": " + jsonString(proposal.prompt),
            "Codex bundle manifest prompt does not match the proposal prompt");
    }
    if (const auto manifestDigest = manifestStringField(manifest, "contextDigest")) {
        if (!fileExists(contextPath.string())) {
            throw std::runtime_error("Codex bundle manifest contextDigest requires proposal-context.json");
        }
        contextText = readTextFile(contextPath.string());
        const auto actualDigest = sha1Hex(*contextText);
        if (*manifestDigest != actualDigest) {
            throw std::runtime_error("Codex bundle manifest contextDigest does not match proposal-context.json");
        }
        verifiedContextDigest = actualDigest;
    }
    if (proposalRequiresCatalogContext(proposal)) {
        if (!contextText.has_value()) {
            if (!fileExists(contextPath.string())) {
                throw std::runtime_error("Codex bundle proposal catalog references require proposal-context.json");
            }
            contextText = readTextFile(contextPath.string());
        }
        const auto evidenceIssues = musicgraph::validateProposalCatalogEvidenceAgainstContextJson(proposal, *contextText);
        if (!evidenceIssues.empty()) {
            throw std::runtime_error("Codex bundle proposal catalog references are not grounded in proposal-context.json: " + evidenceIssues.front());
        }
    }
    return verifiedContextDigest;
}

void loadCodexBundleProposalForSelection(DawViewModel& model, const std::string& directory) {
    const auto proposalPath = codexBundleProposalPath(directory);
    auto proposal = musicgraph::parseProposalJson(readTextFile(proposalPath.string()));
    if (const auto contextDigest = validateCodexBundleManifestForSelection(model, directory, proposal)) {
        appendProposalContextDigestProvenance(proposal, *contextDigest);
    }
    installProposalForSelection(model, std::move(proposal));
}

std::string defaultProposalLoadPath() {
    const auto bundleProposal = codexBundleProposalPath("codex_request").string();
    if (fileExists(bundleProposal)) {
        return bundleProposal;
    }
    return "proposal.pending.json";
}

void loadDefaultProposalForSelection(DawViewModel& model) {
    const auto path = defaultProposalLoadPath();
    if (path == codexBundleProposalPath("codex_request").string()
            && fileExists((std::filesystem::path("codex_request") / "workflow.manifest.json").string())) {
        loadCodexBundleProposalForSelection(model, "codex_request");
        return;
    }
    loadProposalForSelection(model, path);
}

void loadCatalogForModel(DawViewModel& model, const std::string& path) {
    model.catalog = musicgraph::parseCatalogPreviewJson(readTextFile(path));
    model.catalogLoaded = true;
}

void loadInstrumentCatalogForModel(DawViewModel& model, const std::string& path) {
    model.instrumentCatalog = musicgraph::parseInstrumentCatalogJson(readTextFile(path));
    model.instrumentCatalogLoaded = true;
}

void assignNextInstrumentToSelection(DawViewModel& model) {
    std::vector<std::string> instrumentIds;
    if (model.instrumentCatalogLoaded) {
        for (const auto& instrument : model.instrumentCatalog.instruments) {
            if (instrument.available) {
                instrumentIds.push_back(instrument.id);
            }
        }
    }
    const bool usingCatalogInstrument = !instrumentIds.empty();
    if (instrumentIds.empty()) {
        instrumentIds = {"instrument:builtin:sine", "instrument:builtin:square"};
    }

    auto current = std::find(instrumentIds.begin(), instrumentIds.end(), model.track.instrumentSlotId);
    if (current == instrumentIds.end() || ++current == instrumentIds.end()) {
        current = instrumentIds.begin();
    }
    if (usingCatalogInstrument) {
        musicgraph::assignTrackInstrumentSlot(model.project, model.track.id, *current, model.instrumentCatalog);
    } else {
        musicgraph::assignTrackInstrumentSlot(model.project, model.track.id, *current);
    }
    model.track = trackById(model.project, model.track.id);
    refreshViewModel(model);
}

void assignFirstAvailableSf2InstrumentToSelection(DawViewModel& model) {
    if (!model.instrumentCatalogLoaded) {
        throw std::runtime_error("SF2 assignment requires a loaded instrument catalog");
    }
    const auto instrument = std::find_if(
        model.instrumentCatalog.instruments.begin(),
        model.instrumentCatalog.instruments.end(),
        [](const musicgraph::InstrumentCatalogItem& candidate) {
            return candidate.kind == "sf2" && candidate.available && !candidate.path.empty();
        });
    if (instrument == model.instrumentCatalog.instruments.end()) {
        throw std::runtime_error("instrument catalog has no available SF2 entry");
    }

    musicgraph::assignTrackInstrumentSlot(model.project, model.track.id, instrument->id, model.instrumentCatalog);
    model.track = trackById(model.project, model.track.id);
    refreshViewModel(model);
}

void assignFirstAvailableVst3InstrumentToSelection(DawViewModel& model) {
    if (!model.instrumentCatalogLoaded) {
        throw std::runtime_error("VST3 assignment requires a loaded instrument catalog");
    }
    const auto instrument = std::find_if(
        model.instrumentCatalog.instruments.begin(),
        model.instrumentCatalog.instruments.end(),
        [](const musicgraph::InstrumentCatalogItem& candidate) {
            return candidate.kind == "vst3" && candidate.available && !candidate.path.empty();
        });
    if (instrument == model.instrumentCatalog.instruments.end()) {
        throw std::runtime_error("instrument catalog has no available VST3 entry");
    }

    musicgraph::assignTrackInstrumentSlot(model.project, model.track.id, instrument->id, model.instrumentCatalog);
    model.track = trackById(model.project, model.track.id);
    refreshViewModel(model);
}

musicgraph::TakeLane createTakeLaneForSelection(DawViewModel& model) {
    const auto* clip = clipForSelection(model.project, model);
    if (clip == nullptr) {
        throw std::runtime_error("selected track has no clip");
    }
    const auto index = clip->takeLanes.size() + 1;
    auto takeLane = musicgraph::createTakeLaneFromClip(
        model.project,
        clip->id,
        clip->id + ":take:" + std::to_string(index),
        "Take " + std::to_string(index));
    refreshViewModel(model);
    return takeLane;
}

musicgraph::PatternInstance promoteSelectionClipToPattern(DawViewModel& model) {
    const auto* clip = clipForSelection(model.project, model);
    if (clip == nullptr) {
        throw std::runtime_error("selected track has no clip");
    }
    const auto index = model.project.canonicalPatterns.size() + 1;
    const auto roleToken = idToken(model.track.role);
    auto instance = musicgraph::promoteClipNotesToCanonicalPattern(
        model.project,
        clip->id,
        "pattern:user:" + roleToken + ":" + std::to_string(index),
        "pattern-instance:user:" + roleToken + ":" + std::to_string(index),
        "User " + model.track.role + " idea " + std::to_string(index));
    refreshViewModel(model);
    return instance;
}

void saveProjectStateForSelection(const DawViewModel& model, const std::string& path) {
    writeTextFile(path, musicgraph::serializeProjectState(model.project));
}

std::vector<std::uint8_t> exportProjectMidi(const DawViewModel& model, const std::string& path) {
    auto midi = musicgraph::exportProjectToMidiFile(model.project);
    writeBinaryFile(path, midi);
    return midi;
}

std::uint32_t readMidiU32At(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 4 > bytes.size()) {
        throw std::runtime_error("MIDI parser reached truncated u32");
    }
    return (static_cast<std::uint32_t>(bytes[offset]) << 24)
        | (static_cast<std::uint32_t>(bytes[offset + 1]) << 16)
        | (static_cast<std::uint32_t>(bytes[offset + 2]) << 8)
        | static_cast<std::uint32_t>(bytes[offset + 3]);
}

std::uint32_t readMidiVariableLength(const std::vector<std::uint8_t>& bytes, std::size_t& offset, std::size_t limit) {
    std::uint32_t value = 0;
    for (int byteCount = 0; byteCount < 4; ++byteCount) {
        if (offset >= limit) {
            throw std::runtime_error("MIDI parser reached truncated variable-length value");
        }
        const auto byte = bytes[offset++];
        value = (value << 7) | static_cast<std::uint32_t>(byte & 0x7f);
        if ((byte & 0x80) == 0) {
            return value;
        }
    }
    throw std::runtime_error("MIDI parser found an overlong variable-length value");
}

std::size_t countMidiNoteOnEvents(const std::vector<std::uint8_t>& midi) {
    if (midi.size() < 14
            || std::string_view(reinterpret_cast<const char*>(midi.data()), 4) != "MThd"
            || readMidiU32At(midi, 4) != 6) {
        throw std::runtime_error("MIDI parser expected a Standard MIDI header");
    }

    std::size_t offset = 14;
    std::size_t noteOns = 0;
    while (offset < midi.size()) {
        if (offset + 8 > midi.size()
                || std::string_view(reinterpret_cast<const char*>(midi.data() + offset), 4) != "MTrk") {
            throw std::runtime_error("MIDI parser expected a track chunk");
        }
        const auto trackSize = static_cast<std::size_t>(readMidiU32At(midi, offset + 4));
        offset += 8;
        const auto trackEnd = offset + trackSize;
        if (trackEnd > midi.size()) {
            throw std::runtime_error("MIDI parser found truncated track data");
        }

        std::uint8_t runningStatus = 0;
        while (offset < trackEnd) {
            (void)readMidiVariableLength(midi, offset, trackEnd);
            if (offset >= trackEnd) {
                throw std::runtime_error("MIDI parser reached truncated event status");
            }
            std::uint8_t status = midi[offset++];
            if (status < 0x80) {
                if (runningStatus == 0) {
                    throw std::runtime_error("MIDI parser found running status without prior status");
                }
                --offset;
                status = runningStatus;
            } else if (status < 0xf0) {
                runningStatus = status;
            }

            if (status == 0xff) {
                if (offset >= trackEnd) {
                    throw std::runtime_error("MIDI parser reached truncated meta event");
                }
                ++offset;
                const auto length = static_cast<std::size_t>(readMidiVariableLength(midi, offset, trackEnd));
                if (offset + length > trackEnd) {
                    throw std::runtime_error("MIDI parser found truncated meta payload");
                }
                offset += length;
                runningStatus = 0;
                continue;
            }
            if (status == 0xf0 || status == 0xf7) {
                const auto length = static_cast<std::size_t>(readMidiVariableLength(midi, offset, trackEnd));
                if (offset + length > trackEnd) {
                    throw std::runtime_error("MIDI parser found truncated sysex payload");
                }
                offset += length;
                runningStatus = 0;
                continue;
            }

            const auto type = status & 0xf0;
            const int dataBytes = (type == 0xc0 || type == 0xd0) ? 1 : 2;
            if (offset + static_cast<std::size_t>(dataBytes) > trackEnd) {
                throw std::runtime_error("MIDI parser found truncated channel event");
            }
            const auto data1 = midi[offset++];
            const auto data2 = dataBytes == 2 ? midi[offset++] : 0;
            if (type == 0x90 && data1 <= 127 && data2 > 0) {
                ++noteOns;
            }
        }
        offset = trackEnd;
    }
    return noteOns;
}

void loadProjectStateForSelection(
    DawViewModel& model,
    const std::string& path,
    const std::string& preferredSectionId,
    const std::string& preferredTrackId) {
    auto loaded = musicgraph::parseProjectState(readTextFile(path));
    const auto issues = musicgraph::validateProjectState(loaded);
    if (!issues.empty()) {
        throw std::runtime_error("loaded project failed validation: " + issues.front().message);
    }

    model.project = std::move(loaded);
    const auto keepTrack = std::find_if(model.project.tracks.begin(), model.project.tracks.end(), [&](const auto& track) {
        return track.id == preferredTrackId;
    });
    if (keepTrack != model.project.tracks.end()) {
        model.track = *keepTrack;
        model.section = sectionById(model.project, model.track.sectionId);
    } else if (!preferredSectionId.empty()) {
        const auto keepSection = std::find_if(model.project.sections.begin(), model.project.sections.end(), [&](const auto& section) {
            return section.id == preferredSectionId;
        });
        if (keepSection != model.project.sections.end()) {
            model.section = *keepSection;
            model.track = firstTrackForSection(model.project, model.section.id);
        } else {
            model.section = firstSection(model.project);
            model.track = firstTrackForSection(model.project, model.section.id);
        }
    } else {
        model.section = firstSection(model.project);
        model.track = firstTrackForSection(model.project, model.section.id);
    }
    model.proposal = activeProposalForSelection(model.project, model.section.id, model.track.id);
    refreshViewModel(model);
}

void editActiveProposalNote(DawViewModel& model, std::size_t noteIndex, int pitchDelta, double startDeltaBeats, double durationDeltaBeats) {
    ensureProposalInProject(model);
    if (noteIndex >= model.proposal->notes.size()) {
        throw std::runtime_error("selected proposal note index is out of range");
    }
    auto editedNotes = model.proposal->notes;
    auto& note = editedNotes[noteIndex];
    note.pitch += pitchDelta;
    note.startBeat += startDeltaBeats;
    note.durationBeats += durationDeltaBeats;
    musicgraph::replaceProposalNotes(model.project, model.proposal->id, editedNotes);
    model.proposal->notes = editedNotes;
    refreshViewModel(model);
}

double quantizePianoRollBeatDelta(double rawDeltaBeats, double gridSize) {
    const double grid = std::max(0.0625, gridSize);
    return std::round(rawDeltaBeats / grid) * grid;
}

PianoRollDragDelta pianoRollDragDeltaForPoints(
    juce::Point<float> start,
    juce::Point<float> current,
    juce::Rectangle<int> roll,
    double beatSpan,
    double gridSize,
    PianoRollDragMode mode) {
    if (roll.getWidth() <= 0 || roll.getHeight() <= 0 || beatSpan <= 0.0) {
        return {};
    }
    const double rawBeatDelta = static_cast<double>(current.x - start.x) / static_cast<double>(roll.getWidth()) * beatSpan;
    const double beatDelta = quantizePianoRollBeatDelta(rawBeatDelta, gridSize);
    PianoRollDragDelta delta;
    if (mode == PianoRollDragMode::ResizeEnd) {
        delta.durationDelta = beatDelta;
        return delta;
    }

    delta.beatDelta = beatDelta;
    constexpr double pitchRange = 48.0;
    const double semitoneHeight = static_cast<double>(roll.getHeight()) / pitchRange;
    delta.pitchDelta = semitoneHeight > 0.0
        ? static_cast<int>(std::llround(static_cast<double>(start.y - current.y) / semitoneHeight))
        : 0;
    return delta;
}

PianoRollDragDelta incrementalPianoRollDragDelta(PianoRollDragDelta target, PianoRollDragDelta applied) {
    return {
        target.beatDelta - applied.beatDelta,
        target.durationDelta - applied.durationDelta,
        target.pitchDelta - applied.pitchDelta
    };
}

bool hasPianoRollDragDelta(PianoRollDragDelta delta) {
    return std::abs(delta.beatDelta) > musicgraph::kBeatEpsilon
        || std::abs(delta.durationDelta) > musicgraph::kBeatEpsilon
        || delta.pitchDelta != 0;
}

PianoRollDrawPlacement pianoRollDrawPlacementForPoint(
    juce::Point<float> point,
    juce::Rectangle<int> roll,
    const musicgraph::Section& section,
    double beatSpan,
    double gridSize) {
    if (roll.getWidth() <= 0 || roll.getHeight() <= 0 || beatSpan <= 0.0) {
        throw std::runtime_error("piano roll draw area is invalid");
    }
    if (section.loop.endBeat <= section.loop.startBeat) {
        throw std::runtime_error("selected section loop is invalid");
    }

    constexpr int minPitch = 36;
    constexpr int maxPitch = 84;
    const double pitchRatio = std::clamp(
        static_cast<double>(roll.getBottom() - point.y) / static_cast<double>(roll.getHeight()),
        0.0,
        1.0);
    const int pitch = std::clamp(
        static_cast<int>(std::llround(static_cast<double>(minPitch) + pitchRatio * static_cast<double>(maxPitch - minPitch))),
        minPitch,
        maxPitch);

    const double grid = std::max(0.0625, gridSize);
    const double loopLength = section.loop.endBeat - section.loop.startBeat;
    const double rawBeat = section.loop.startBeat
        + std::clamp(static_cast<double>(point.x - roll.getX()) / static_cast<double>(roll.getWidth()), 0.0, 1.0) * beatSpan;
    const double relative = std::floor((rawBeat - section.loop.startBeat) / grid) * grid;
    const double latestStart = section.loop.endBeat - std::min(grid, loopLength);
    const double startBeat = std::clamp(section.loop.startBeat + relative, section.loop.startBeat, latestStart);
    const double durationBeats = std::min(grid, section.loop.endBeat - startBeat);
    if (durationBeats <= musicgraph::kBeatEpsilon) {
        throw std::runtime_error("drawn note duration is empty");
    }
    return {pitch, startBeat, durationBeats};
}

musicgraph::NoteEvent drawNoteAtPianoRollPoint(
    DawViewModel& model,
    juce::Point<float> point,
    juce::Rectangle<int> roll,
    double beatSpan) {
    const auto placement = pianoRollDrawPlacementForPoint(point, roll, model.section, beatSpan, model.gridSize);
    auto note = musicgraph::drawNoteIntoClip(
        model.project,
        model.section.id,
        model.track.id,
        placement.pitch,
        88,
        placement.startBeat,
        placement.durationBeats);
    refreshViewModel(model);
    return note;
}

void applyCommittedPianoRollDragDelta(
    DawViewModel& model,
    const std::string& noteId,
    PianoRollDragDelta delta) {
    if (delta.pitchDelta != 0) {
        musicgraph::transposeNoteEvents(model.project, {noteId}, delta.pitchDelta);
    }
    if (std::abs(delta.beatDelta) > musicgraph::kBeatEpsilon) {
        musicgraph::moveNoteEvents(model.project, {noteId}, delta.beatDelta);
    }
    if (std::abs(delta.durationDelta) > musicgraph::kBeatEpsilon) {
        musicgraph::resizeNoteEvents(model.project, {noteId}, delta.durationDelta);
    }
    refreshViewModel(model);
}

void applyProposalPianoRollDragDelta(
    DawViewModel& model,
    std::size_t noteIndex,
    PianoRollDragDelta delta) {
    editActiveProposalNote(model, noteIndex, delta.pitchDelta, delta.beatDelta, delta.durationDelta);
}

void partialAcceptActiveProposalNote(DawViewModel& model, std::size_t noteIndex) {
    ensureProposalInProject(model);
    if (noteIndex >= model.proposal->notes.size()) {
        throw std::runtime_error("selected proposal note index is out of range");
    }
    musicgraph::acceptProposalNotesIntoProject(model.project, model.proposal->id, {noteIndex});
    model.proposal->status = musicgraph::ProposalStatus::PartiallyAccepted;
    model.proposalNotes.clear();
    refreshViewModel(model);
}

void transposeFirstCommittedNote(DawViewModel& model, int semitones) {
    if (model.committedNotes.empty()) {
        throw std::runtime_error("no committed notes to transpose");
    }
    musicgraph::transposeNoteEvents(model.project, {model.committedNotes.front().id}, semitones);
    refreshViewModel(model);
}

void moveFirstCommittedNote(DawViewModel& model, double deltaBeats) {
    if (model.committedNotes.empty()) {
        throw std::runtime_error("no committed notes to move");
    }
    musicgraph::moveNoteEvents(model.project, {model.committedNotes.front().id}, deltaBeats);
    refreshViewModel(model);
}

void resizeFirstCommittedNote(DawViewModel& model, double deltaDurationBeats) {
    if (model.committedNotes.empty()) {
        throw std::runtime_error("no committed notes to resize");
    }
    musicgraph::resizeNoteEvents(model.project, {model.committedNotes.front().id}, deltaDurationBeats);
    refreshViewModel(model);
}

void deleteFirstCommittedNote(DawViewModel& model) {
    if (model.committedNotes.empty()) {
        throw std::runtime_error("no committed notes to delete");
    }
    musicgraph::deleteNoteEvent(model.project, model.committedNotes.front().id);
    refreshViewModel(model);
}

double midiPitchFrequency(int pitch) {
    return 440.0 * std::pow(2.0, (static_cast<double>(pitch) - 69.0) / 12.0);
}

float oscillatorSample(const std::string& instrumentSlotId, double phase) {
    if (instrumentSlotId == "instrument:builtin:square") {
        return std::sin(phase) >= 0.0 ? 1.0f : -1.0f;
    }
    return static_cast<float>(std::sin(phase));
}

bool isBuiltinPreviewSlot(const std::string& instrumentSlotId) {
    return instrumentSlotId == "instrument:builtin:sine"
        || instrumentSlotId == "instrument:builtin:square";
}

int previewSampleForLoopBeatOffset(
    const musicgraph::ProjectState& project,
    const musicgraph::LoopRange& loop,
    int loopIndex,
    double loopRelativeBeat,
    double sampleRate);

bool renderBuiltinNoteIntoPreview(
    PreviewAudioResult& result,
    const std::string& instrumentSlotId,
    const musicgraph::NoteEvent& note,
    int startSample,
    int endSample,
    double sampleRate) {
    if (result.buffer == nullptr) {
        throw std::runtime_error("preview buffer is not initialized");
    }

    startSample = std::max(0, startSample);
    endSample = std::min(result.buffer->getNumSamples(), endSample);
    const int durationSamples = std::max(1, endSample - startSample);
    if (startSample >= result.buffer->getNumSamples() || endSample <= startSample) {
        return false;
    }

    const double frequency = midiPitchFrequency(note.pitch);
    const double phaseStep = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    const float gain = static_cast<float>(std::clamp(note.velocity, 1, 127)) / 127.0f * 0.20f;
    const int fadeSamples = std::min(durationSamples / 2, static_cast<int>(sampleRate * 0.005));

    double phase = 0.0;
    for (int sample = startSample; sample < endSample; ++sample) {
        float envelope = 1.0f;
        const int relative = sample - startSample;
        if (fadeSamples > 0 && relative < fadeSamples) {
            envelope = static_cast<float>(relative) / static_cast<float>(fadeSamples);
        } else if (fadeSamples > 0 && endSample - sample < fadeSamples) {
            envelope = static_cast<float>(endSample - sample) / static_cast<float>(fadeSamples);
        }

        const float value = oscillatorSample(instrumentSlotId, phase) * gain * envelope;
        for (int channel = 0; channel < result.buffer->getNumChannels(); ++channel) {
            result.buffer->addSample(channel, sample, value);
        }
        result.peak = std::max(result.peak, std::abs(value));
        phase += phaseStep;
    }
    ++result.renderedNotes;
    return true;
}

std::vector<std::pair<double, bool>> metronomeClickBeats(musicgraph::LoopRange loop) {
    if (loop.endBeat <= loop.startBeat) {
        throw std::runtime_error("metronome loop range is invalid");
    }

    std::vector<std::pair<double, bool>> beats;
    beats.push_back({loop.startBeat, true});
    const int firstWholeBeat = static_cast<int>(std::ceil(loop.startBeat - musicgraph::kBeatEpsilon));
    const int lastWholeBeat = static_cast<int>(std::floor(loop.endBeat - musicgraph::kBeatEpsilon));
    for (int beat = firstWholeBeat; beat <= lastWholeBeat; ++beat) {
        const double beatValue = static_cast<double>(beat);
        if (std::abs(beatValue - loop.startBeat) <= musicgraph::kBeatEpsilon) {
            continue;
        }
        beats.push_back({beatValue, false});
    }
    std::sort(beats.begin(), beats.end(), [](const auto& left, const auto& right) {
        return left.first < right.first;
    });
    return beats;
}

void renderMetronomeClickIntoPreview(PreviewAudioResult& result, int startSample, bool accent, double sampleRate) {
    if (result.buffer == nullptr) {
        throw std::runtime_error("metronome preview buffer is not initialized");
    }

    startSample = std::max(0, startSample);
    if (startSample >= result.buffer->getNumSamples()) {
        return;
    }
    const int durationSamples = std::max(1, static_cast<int>(std::round(sampleRate * 0.035)));
    const int endSample = std::min(result.buffer->getNumSamples(), startSample + durationSamples);
    const double frequency = accent ? 1760.0 : 1320.0;
    const double phaseStep = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate;
    const float gain = accent ? 0.32f : 0.20f;
    double phase = 0.0;
    for (int sample = startSample; sample < endSample; ++sample) {
        const float progress = static_cast<float>(sample - startSample) / static_cast<float>(std::max(1, endSample - startSample));
        const float envelope = std::max(0.0f, 1.0f - progress);
        const float value = static_cast<float>(std::sin(phase)) * gain * envelope;
        for (int channel = 0; channel < result.buffer->getNumChannels(); ++channel) {
            result.buffer->addSample(channel, sample, value);
        }
        result.peak = std::max(result.peak, std::abs(value));
        phase += phaseStep;
    }
    ++result.metronomeClicks;
}

void renderMetronomeClicksIntoLoopPreview(
    PreviewAudioResult& result,
    const musicgraph::ProjectState& project,
    musicgraph::LoopRange loop,
    int loopIterations,
    double sampleRate) {
    for (int loopIndex = 0; loopIndex < loopIterations; ++loopIndex) {
        for (const auto& [beat, accent] : metronomeClickBeats(loop)) {
            const double loopRelativeBeat = beat - loop.startBeat;
            const int startSample = previewSampleForLoopBeatOffset(project, loop, loopIndex, loopRelativeBeat, sampleRate);
            renderMetronomeClickIntoPreview(result, startSample, accent, sampleRate);
        }
    }
}

PreviewAudioResult renderBuiltinMonitorPreview(const DawViewModel& model, const musicgraph::QuantizedMonitorNote& monitor) {
    constexpr double sampleRate = 44100.0;
    const double bpm = musicgraph::engine::tempoBpmAtBeat(model.project, monitor.rawAbsoluteBeat);
    const double secondsPerBeat = 60.0 / std::max(1.0, bpm);
    const int startSample = static_cast<int>(std::round(monitor.triggerOffsetBeats * secondsPerBeat * sampleRate));
    const int durationSamples = std::max(1, static_cast<int>(std::round(std::max(0.125, model.gridSize) * secondsPerBeat * sampleRate)));
    const int totalSamples = std::max(1, startSample + durationSamples + static_cast<int>(std::ceil(0.05 * sampleRate)));

    PreviewAudioResult result;
    result.sampleRate = sampleRate;
    result.samples = totalSamples;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();

    musicgraph::NoteEvent note{
        "monitor:" + model.track.id,
        monitor.pitch,
        monitor.velocity,
        monitor.scheduledBeat,
        std::max(0.125, model.gridSize),
        "monitor",
        {},
        {}
    };
    renderBuiltinNoteIntoPreview(result, model.track.instrumentSlotId, note, startSample, startSample + durationSamples, sampleRate);
    return result;
}

int previewSampleForProjectBeat(const musicgraph::ProjectState& project, double beat, double sampleRate) {
    return musicgraph::engine::samplePositionForBeat(project, beat, sampleRate);
}

int previewSampleForLoopBeatOffset(
    const musicgraph::ProjectState& project,
    const musicgraph::LoopRange& loop,
    int loopIndex,
    double relativeBeat,
    double sampleRate) {
    const int loopStartSample = musicgraph::engine::samplePositionForBeat(project, loop.startBeat, sampleRate);
    const int loopEndSample = musicgraph::engine::samplePositionForBeat(project, loop.endBeat, sampleRate);
    const int loopDurationSamples = std::max(1, loopEndSample - loopStartSample);
    const int relativeSample = musicgraph::engine::samplePositionForBeat(project, loop.startBeat + relativeBeat, sampleRate) - loopStartSample;
    return std::max(0, loopIndex * loopDurationSamples + std::max(0, relativeSample));
}

int previewSamplesForLoopIterations(
    const musicgraph::ProjectState& project,
    const musicgraph::LoopRange& loop,
    int loopIterations,
    double tailSeconds,
    double sampleRate) {
    const int loopStartSample = musicgraph::engine::samplePositionForBeat(project, loop.startBeat, sampleRate);
    const int loopEndSample = musicgraph::engine::samplePositionForBeat(project, loop.endBeat, sampleRate);
    const int loopDurationSamples = std::max(1, loopEndSample - loopStartSample);
    return std::max(1, loopDurationSamples * loopIterations + static_cast<int>(std::ceil(tailSeconds * sampleRate)));
}

bool isVst3Slot(const std::string& instrumentSlotId) {
    return instrumentSlotId.rfind("instrument:vst3:", 0) == 0;
}

bool isSf2Slot(const std::string& instrumentSlotId) {
    return instrumentSlotId.rfind("instrument:sf2:", 0) == 0;
}

const musicgraph::InstrumentCatalogItem* instrumentCatalogItemForSlot(
    const DawViewModel& model,
    const std::string& instrumentSlotId) {
    if (!model.instrumentCatalogLoaded) {
        return nullptr;
    }
    const auto instrument = std::find_if(
        model.instrumentCatalog.instruments.begin(),
        model.instrumentCatalog.instruments.end(),
        [&](const musicgraph::InstrumentCatalogItem& candidate) {
            return candidate.id == instrumentSlotId;
        });
    return instrument == model.instrumentCatalog.instruments.end() ? nullptr : &*instrument;
}

const musicgraph::InstrumentCatalogItem& sf2InstrumentForSelection(const DawViewModel& model) {
    const auto* instrument = instrumentCatalogItemForSlot(model, model.track.instrumentSlotId);
    if (instrument == nullptr) {
        throw std::runtime_error("selected SF2 track has no matching loaded instrument catalog entry");
    }
    if (instrument->kind != "sf2" || !instrument->available || instrument->path.empty()) {
        throw std::runtime_error("selected instrument catalog entry is not an available SF2 SoundFont");
    }
    return *instrument;
}

musicgraph::SoundFontPreset sf2PresetForInstrument(const musicgraph::InstrumentCatalogItem& instrument) {
    if (!instrument.sf2Presets.empty()) {
        return instrument.sf2Presets.front();
    }
    return {"Default", 0, 0};
}

juce::File normalizedVst3PluginPath(const std::string& path) {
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

std::unique_ptr<juce::AudioPluginInstance> loadVst3PluginForPreview(
    const std::string& pluginPath,
    double sampleRate,
    int blockSize,
    juce::String& pluginName) {
    if (pluginPath.empty()) {
        throw std::runtime_error("VST3 preview requires a plugin path");
    }

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> descriptions;
    const auto pluginFile = normalizedVst3PluginPath(pluginPath);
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

std::string vst3PluginPathForSelection(const DawViewModel& model, const std::string& explicitPluginPath) {
    if (!explicitPluginPath.empty()) {
        return explicitPluginPath;
    }

    const auto* instrument = instrumentCatalogItemForSlot(model, model.track.instrumentSlotId);
    if (instrument == nullptr) {
        throw std::runtime_error("selected VST3 track has no matching loaded instrument catalog entry");
    }
    if (instrument->kind != "vst3" || !instrument->available || instrument->path.empty()) {
        throw std::runtime_error("selected instrument catalog entry is not an available VST3 plugin");
    }
    return instrument->path;
}

struct Vst3PreviewMidiEvent {
    int samplePosition = 0;
    int pitch = 60;
    int velocity = 100;
    bool noteOn = true;
};

PreviewAudioResult renderVst3PreviewEvents(
    const DawViewModel& model,
    std::vector<Vst3PreviewMidiEvent> events,
    int totalSamples,
    int renderedNotes,
    int loopIterations,
    const std::string& explicitPluginPath,
    double sampleRate = 44100.0,
    int blockSize = 512) {
    if (blockSize <= 0 || blockSize > 8192) {
        throw std::runtime_error("invalid VST3 preview block size");
    }
    if (events.empty() || totalSamples <= 0 || renderedNotes <= 0) {
        throw std::runtime_error("VST3 preview requires scheduled MIDI events");
    }

    std::sort(events.begin(), events.end(), [](const Vst3PreviewMidiEvent& left, const Vst3PreviewMidiEvent& right) {
        if (left.samplePosition != right.samplePosition) {
            return left.samplePosition < right.samplePosition;
        }
        return left.noteOn && !right.noteOn;
    });

    juce::String pluginName;
    auto plugin = loadVst3PluginForPreview(
        vst3PluginPathForSelection(model, explicitPluginPath),
        sampleRate,
        blockSize,
        pluginName);
    plugin->setPlayConfigDetails(0, 2, sampleRate, blockSize);
    plugin->prepareToPlay(sampleRate, blockSize);

    PreviewAudioResult result;
    result.samples = totalSamples;
    result.sampleRate = sampleRate;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();

    juce::AudioBuffer<float> blockBuffer(2, blockSize);
    std::size_t eventIndex = 0;
    int renderedSamples = 0;
    while (renderedSamples < totalSamples) {
        const int blockSamples = std::min(blockSize, totalSamples - renderedSamples);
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
        for (int channel = 0; channel < result.buffer->getNumChannels(); ++channel) {
            result.buffer->copyFrom(channel, renderedSamples, blockBuffer, channel, 0, blockSamples);
            result.peak = std::max(result.peak, blockBuffer.getMagnitude(channel, 0, blockSamples));
        }
        renderedSamples += blockSamples;
    }
    plugin->releaseResources();

    result.renderedNotes = renderedNotes;
    result.renderedTracks = renderedNotes > 0 ? 1 : 0;
    result.loopIterations = loopIterations;
    if (result.renderedNotes == 0 || result.peak <= 0.0f) {
        throw std::runtime_error("VST3 preview renderer produced silence");
    }
    return result;
}

PreviewAudioResult renderSelectedTrackVst3Preview(
    const DawViewModel& model,
    const std::string& explicitPluginPath = {},
    double sampleRate = 44100.0,
    int blockSize = 512) {
    if (!isVst3Slot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not assigned to a VST3 instrument");
    }
    if (model.committedNotes.empty()) {
        throw std::runtime_error("selected VST3 track has no committed notes to preview");
    }

    double endBeat = model.section.loop.endBeat;
    for (const auto& note : model.committedNotes) {
        endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
    }

    const int totalSamples = std::max(
        1,
        previewSampleForProjectBeat(model.project, endBeat, sampleRate)
            + static_cast<int>(std::ceil(0.50 * sampleRate)));
    std::vector<Vst3PreviewMidiEvent> events;
    events.reserve(model.committedNotes.size() * 2);
    for (const auto& note : model.committedNotes) {
        const int startSample = previewSampleForProjectBeat(model.project, note.startBeat, sampleRate);
        const int endSample = std::max(startSample + 1, previewSampleForProjectBeat(model.project, note.startBeat + note.durationBeats, sampleRate));
        events.push_back({startSample, note.pitch, note.velocity, true});
        events.push_back({endSample, note.pitch, 0, false});
    }

    return renderVst3PreviewEvents(
        model,
        std::move(events),
        totalSamples,
        static_cast<int>(model.committedNotes.size()),
        1,
        explicitPluginPath,
        sampleRate,
        blockSize);
}

PreviewAudioResult renderSelectedTrackVst3LoopPreview(
    const DawViewModel& model,
    const std::string& explicitPluginPath = {},
    int loopIterations = 2,
    double sampleRate = 44100.0,
    int blockSize = 512) {
    if (!isVst3Slot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not assigned to a VST3 instrument");
    }
    if (model.committedNotes.empty()) {
        throw std::runtime_error("selected VST3 track has no committed notes to loop");
    }
    if (model.section.loop.endBeat <= model.section.loop.startBeat) {
        throw std::runtime_error("selected section has invalid loop bounds");
    }
    if (loopIterations < 2) {
        throw std::runtime_error("VST3 loop preview requires at least two loop iterations");
    }

    const int totalSamples = previewSamplesForLoopIterations(model.project, model.section.loop, loopIterations, 0.50, sampleRate);
    std::vector<Vst3PreviewMidiEvent> events;
    int renderedNotes = 0;

    for (int loopIndex = 0; loopIndex < loopIterations; ++loopIndex) {
        for (const auto& note : model.committedNotes) {
            if (note.startBeat < model.section.loop.startBeat || note.startBeat >= model.section.loop.endBeat) {
                continue;
            }

            const double loopRelativeBeat = note.startBeat - model.section.loop.startBeat;
            const int startSample = previewSampleForLoopBeatOffset(model.project, model.section.loop, loopIndex, loopRelativeBeat, sampleRate);
            const int endSample = std::max(
                startSample + 1,
                previewSampleForLoopBeatOffset(model.project, model.section.loop, loopIndex, loopRelativeBeat + note.durationBeats, sampleRate));
            events.push_back({startSample, note.pitch, note.velocity, true});
            events.push_back({endSample, note.pitch, 0, false});
            ++renderedNotes;
        }
    }

    return renderVst3PreviewEvents(
        model,
        std::move(events),
        totalSamples,
        renderedNotes,
        loopIterations,
        explicitPluginPath,
        sampleRate,
        blockSize);
}

PreviewAudioResult renderProposalVst3Preview(
    const DawViewModel& model,
    const std::string& explicitPluginPath = {},
    double sampleRate = 44100.0,
    int blockSize = 512) {
    if (!isVst3Slot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not assigned to a VST3 instrument");
    }
    if (model.proposalNotes.empty()) {
        throw std::runtime_error("selected VST3 track has no pending proposal notes to audition");
    }

    double endBeat = model.section.loop.endBeat;
    for (const auto& note : model.proposalNotes) {
        endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
    }

    const int totalSamples = std::max(
        1,
        previewSampleForProjectBeat(model.project, endBeat, sampleRate)
            + static_cast<int>(std::ceil(0.50 * sampleRate)));
    std::vector<Vst3PreviewMidiEvent> events;
    events.reserve(model.proposalNotes.size() * 2);
    for (const auto& note : model.proposalNotes) {
        const int startSample = previewSampleForProjectBeat(model.project, note.startBeat, sampleRate);
        const int endSample = std::max(startSample + 1, previewSampleForProjectBeat(model.project, note.startBeat + note.durationBeats, sampleRate));
        events.push_back({startSample, note.pitch, note.velocity, true});
        events.push_back({endSample, note.pitch, 0, false});
    }

    return renderVst3PreviewEvents(
        model,
        std::move(events),
        totalSamples,
        static_cast<int>(model.proposalNotes.size()),
        1,
        explicitPluginPath,
        sampleRate,
        blockSize);
}

PreviewAudioResult renderVst3MonitorPreview(
    const DawViewModel& model,
    const musicgraph::QuantizedMonitorNote& monitor,
    const std::string& explicitPluginPath = {},
    double sampleRate = 44100.0,
    int blockSize = 512) {
    if (!isVst3Slot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not assigned to a VST3 instrument");
    }

    const double bpm = musicgraph::engine::tempoBpmAtBeat(model.project, monitor.rawAbsoluteBeat);
    const double secondsPerBeat = 60.0 / std::max(1.0, bpm);
    const int startSample = static_cast<int>(std::round(monitor.triggerOffsetBeats * secondsPerBeat * sampleRate));
    const int durationSamples = std::max(1, static_cast<int>(std::round(std::max(0.125, model.gridSize) * secondsPerBeat * sampleRate)));
    const int totalSamples = std::max(1, startSample + durationSamples + static_cast<int>(std::ceil(0.05 * sampleRate)));

    std::vector<Vst3PreviewMidiEvent> events{
        {startSample, monitor.pitch, monitor.velocity, true},
        {startSample + durationSamples, monitor.pitch, 0, false}
    };
    return renderVst3PreviewEvents(
        model,
        std::move(events),
        totalSamples,
        1,
        1,
        explicitPluginPath,
        sampleRate,
        blockSize);
}

PreviewAudioResult renderMonitorPreview(
    const DawViewModel& model,
    const musicgraph::QuantizedMonitorNote& monitor,
    const std::string& explicitPluginPath = {}) {
    if (isBuiltinPreviewSlot(model.track.instrumentSlotId)) {
        return renderBuiltinMonitorPreview(model, monitor);
    }
    if (isVst3Slot(model.track.instrumentSlotId)) {
        return renderVst3MonitorPreview(model, monitor, explicitPluginPath);
    }
    throw std::runtime_error("MIDI monitor preview requires a built-in or VST3 instrument slot");
}

bool renderSf2NoteIntoPreview(
    PreviewAudioResult& result,
    const musicgraph::engine::SoundFont& sf2,
    int bank,
    int preset,
    const musicgraph::NoteEvent& note,
    int startSample,
    int endSample,
    double sampleRate) {
    if (result.buffer == nullptr) {
        throw std::runtime_error("preview buffer is not initialized");
    }

    startSample = std::max(0, startSample);
    endSample = std::min(result.buffer->getNumSamples(), endSample);
    const int durationSamples = std::max(1, endSample - startSample);
    if (startSample >= result.buffer->getNumSamples() || endSample <= startSample) {
        return false;
    }

    const auto selection = musicgraph::engine::selectSoundFontSample(sf2, bank, preset, note.pitch);
    const auto rendered = musicgraph::engine::renderSoundFontSelection(
        selection,
        note.pitch,
        note.velocity,
        static_cast<double>(durationSamples) / sampleRate,
        static_cast<int>(std::round(sampleRate)));
    const int copySamples = std::min(static_cast<int>(rendered.size()), result.buffer->getNumSamples() - startSample);
    for (int index = 0; index < copySamples; ++index) {
        const float value = static_cast<float>(rendered[static_cast<std::size_t>(index)]) / 32768.0f;
        for (int channel = 0; channel < result.buffer->getNumChannels(); ++channel) {
            result.buffer->addSample(channel, startSample + index, value);
        }
        result.peak = std::max(result.peak, std::abs(value));
    }
    ++result.renderedNotes;
    return true;
}

PreviewAudioResult renderSelectedTrackSf2Preview(
    const DawViewModel& model,
    double sampleRate = 44100.0) {
    if (!isSf2Slot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not assigned to an SF2 instrument");
    }
    if (model.committedNotes.empty()) {
        throw std::runtime_error("selected SF2 track has no committed notes to preview");
    }

    const auto& instrument = sf2InstrumentForSelection(model);
    const auto preset = sf2PresetForInstrument(instrument);
    const auto sf2 = musicgraph::engine::parseSoundFont(instrument.path);

    double endBeat = model.section.loop.endBeat;
    for (const auto& note : model.committedNotes) {
        endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
    }

    const int totalSamples = std::max(
        1,
        previewSampleForProjectBeat(model.project, endBeat, sampleRate)
            + static_cast<int>(std::ceil(0.25 * sampleRate)));
    PreviewAudioResult result;
    result.samples = totalSamples;
    result.sampleRate = sampleRate;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();
    for (const auto& note : model.committedNotes) {
        const int startSample = previewSampleForProjectBeat(model.project, note.startBeat, sampleRate);
        const int endSample = std::max(startSample + 1, previewSampleForProjectBeat(model.project, note.startBeat + note.durationBeats, sampleRate));
        renderSf2NoteIntoPreview(result, sf2, preset.bank, preset.preset, note, startSample, endSample, sampleRate);
    }
    result.renderedTracks = result.renderedNotes > 0 ? 1 : 0;

    if (result.renderedNotes == 0 || result.peak <= 0.0f) {
        throw std::runtime_error("SF2 preview renderer produced silence");
    }
    return result;
}

PreviewAudioResult renderProposalSf2Preview(
    const DawViewModel& model,
    double sampleRate = 44100.0) {
    if (!isSf2Slot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not assigned to an SF2 instrument");
    }
    if (model.proposalNotes.empty()) {
        throw std::runtime_error("selected SF2 track has no pending proposal notes to audition");
    }

    const auto& instrument = sf2InstrumentForSelection(model);
    const auto preset = sf2PresetForInstrument(instrument);
    const auto sf2 = musicgraph::engine::parseSoundFont(instrument.path);

    double endBeat = model.section.loop.endBeat;
    for (const auto& note : model.proposalNotes) {
        endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
    }

    const int totalSamples = std::max(
        1,
        previewSampleForProjectBeat(model.project, endBeat, sampleRate)
            + static_cast<int>(std::ceil(0.25 * sampleRate)));
    PreviewAudioResult result;
    result.samples = totalSamples;
    result.sampleRate = sampleRate;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();
    for (const auto& note : model.proposalNotes) {
        const int startSample = previewSampleForProjectBeat(model.project, note.startBeat, sampleRate);
        const int endSample = std::max(startSample + 1, previewSampleForProjectBeat(model.project, note.startBeat + note.durationBeats, sampleRate));
        renderSf2NoteIntoPreview(result, sf2, preset.bank, preset.preset, note, startSample, endSample, sampleRate);
    }
    result.renderedTracks = result.renderedNotes > 0 ? 1 : 0;

    if (result.renderedNotes == 0 || result.peak <= 0.0f) {
        throw std::runtime_error("SF2 proposal audition renderer produced silence");
    }
    return result;
}

PreviewAudioResult renderSelectedTrackPreview(
    const DawViewModel& model,
    double sampleRate = 44100.0) {
    if (!isBuiltinPreviewSlot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not a built-in preview instrument");
    }
    if (model.committedNotes.empty()) {
        throw std::runtime_error("selected track has no committed notes to preview");
    }

    double endBeat = model.section.loop.endBeat;
    for (const auto& note : model.committedNotes) {
        endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
    }

    const int totalSamples = std::max(
        1,
        previewSampleForProjectBeat(model.project, endBeat, sampleRate)
            + static_cast<int>(std::ceil(0.25 * sampleRate)));
    PreviewAudioResult result;
    result.samples = totalSamples;
    result.sampleRate = sampleRate;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();
    for (const auto& note : model.committedNotes) {
        const int startSample = previewSampleForProjectBeat(model.project, note.startBeat, sampleRate);
        const int endSample = std::max(startSample + 1, previewSampleForProjectBeat(model.project, note.startBeat + note.durationBeats, sampleRate));
        renderBuiltinNoteIntoPreview(result, model.track.instrumentSlotId, note, startSample, endSample, sampleRate);
    }
    result.renderedTracks = result.renderedNotes > 0 ? 1 : 0;

    if (result.renderedNotes == 0 || result.peak <= 0.0f) {
        throw std::runtime_error("preview renderer produced silence");
    }
    return result;
}

PreviewAudioResult renderSelectedTrackLoopPreview(
    const DawViewModel& model,
    int loopIterations = 2,
    double sampleRate = 44100.0) {
    if (!isBuiltinPreviewSlot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not a built-in preview instrument");
    }
    if (model.committedNotes.empty()) {
        throw std::runtime_error("selected track has no committed notes to loop");
    }
    if (model.section.loop.endBeat <= model.section.loop.startBeat) {
        throw std::runtime_error("selected section has invalid loop bounds");
    }
    if (loopIterations < 2) {
        throw std::runtime_error("loop preview requires at least two loop iterations");
    }

    const int totalSamples = previewSamplesForLoopIterations(model.project, model.section.loop, loopIterations, 0.25, sampleRate);

    PreviewAudioResult result;
    result.samples = totalSamples;
    result.sampleRate = sampleRate;
    result.loopIterations = loopIterations;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();

    for (int loopIndex = 0; loopIndex < loopIterations; ++loopIndex) {
        for (const auto& note : model.committedNotes) {
            if (note.startBeat < model.section.loop.startBeat || note.startBeat >= model.section.loop.endBeat) {
                continue;
            }

            const double loopRelativeBeat = note.startBeat - model.section.loop.startBeat;
            const int startSample = previewSampleForLoopBeatOffset(model.project, model.section.loop, loopIndex, loopRelativeBeat, sampleRate);
            const int endSample = std::max(
                startSample + 1,
                previewSampleForLoopBeatOffset(model.project, model.section.loop, loopIndex, loopRelativeBeat + note.durationBeats, sampleRate));
            renderBuiltinNoteIntoPreview(result, model.track.instrumentSlotId, note, startSample, endSample, sampleRate);
        }
    }
    result.renderedTracks = result.renderedNotes > 0 ? 1 : 0;

    if (result.renderedNotes < loopIterations || result.peak <= 0.0f) {
        throw std::runtime_error("loop preview renderer produced silence");
    }
    return result;
}

PreviewAudioResult renderSelectedSectionLoopPreview(
    const DawViewModel& model,
    int loopIterations = 2,
    double sampleRate = 44100.0) {
    if (model.section.loop.endBeat <= model.section.loop.startBeat) {
        throw std::runtime_error("selected section has invalid loop bounds");
    }
    if (loopIterations < 2) {
        throw std::runtime_error("section loop preview requires at least two loop iterations");
    }

    const int totalSamples = previewSamplesForLoopIterations(model.project, model.section.loop, loopIterations, 0.25, sampleRate);

    PreviewAudioResult result;
    result.samples = totalSamples;
    result.sampleRate = sampleRate;
    result.loopIterations = loopIterations;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();
    if (model.metronomeEnabled) {
        renderMetronomeClicksIntoLoopPreview(result, model.project, model.section.loop, loopIterations, sampleRate);
    }

    for (const auto& track : model.project.tracks) {
        if (track.sectionId != model.section.id
                || !musicgraph::trackIsAudibleForSection(model.project, track)
                || !isBuiltinPreviewSlot(track.instrumentSlotId)) {
            continue;
        }

        const auto notes = notesForTrack(model.project, track.id);
        int trackRenderedNotes = 0;
        for (int loopIndex = 0; loopIndex < loopIterations; ++loopIndex) {
            for (const auto& note : notes) {
                if (note.startBeat < model.section.loop.startBeat || note.startBeat >= model.section.loop.endBeat) {
                    continue;
                }

                const double loopRelativeBeat = note.startBeat - model.section.loop.startBeat;
                const int startSample = previewSampleForLoopBeatOffset(model.project, model.section.loop, loopIndex, loopRelativeBeat, sampleRate);
                const int endSample = std::max(
                    startSample + 1,
                    previewSampleForLoopBeatOffset(model.project, model.section.loop, loopIndex, loopRelativeBeat + note.durationBeats, sampleRate));
                if (renderBuiltinNoteIntoPreview(result, track.instrumentSlotId, note, startSample, endSample, sampleRate)) {
                    ++trackRenderedNotes;
                }
            }
        }
        if (trackRenderedNotes > 0) {
            ++result.renderedTracks;
        }
    }

    if ((result.renderedTracks == 0 && result.metronomeClicks == 0)
            || result.renderedNotes < result.renderedTracks
            || result.peak <= 0.0f) {
        throw std::runtime_error("section loop preview renderer produced silence");
    }
    return result;
}

PreviewAudioResult renderProposalBuiltinPreview(
    const DawViewModel& model,
    double sampleRate = 44100.0) {
    if (!isBuiltinPreviewSlot(model.track.instrumentSlotId)) {
        throw std::runtime_error("selected track is not a built-in preview instrument");
    }
    if (model.proposalNotes.empty()) {
        throw std::runtime_error("selected track has no pending proposal notes to audition");
    }

    double endBeat = model.section.loop.endBeat;
    for (const auto& note : model.proposalNotes) {
        endBeat = std::max(endBeat, note.startBeat + note.durationBeats);
    }

    const int totalSamples = std::max(
        1,
        previewSampleForProjectBeat(model.project, endBeat, sampleRate)
            + static_cast<int>(std::ceil(0.25 * sampleRate)));
    PreviewAudioResult result;
    result.samples = totalSamples;
    result.sampleRate = sampleRate;
    result.buffer = std::make_shared<juce::AudioBuffer<float>>(2, totalSamples);
    result.buffer->clear();
    for (const auto& note : model.proposalNotes) {
        const int startSample = previewSampleForProjectBeat(model.project, note.startBeat, sampleRate);
        const int endSample = std::max(startSample + 1, previewSampleForProjectBeat(model.project, note.startBeat + note.durationBeats, sampleRate));
        renderBuiltinNoteIntoPreview(result, model.track.instrumentSlotId, note, startSample, endSample, sampleRate);
    }
    result.renderedTracks = result.renderedNotes > 0 ? 1 : 0;

    if (result.renderedNotes == 0 || result.peak <= 0.0f) {
        throw std::runtime_error("proposal audition renderer produced silence");
    }
    return result;
}

class PreviewBufferAudioSource final : public juce::AudioSource {
public:
    explicit PreviewBufferAudioSource(std::shared_ptr<juce::AudioBuffer<float>> buffer, bool loop = false)
        : buffer_(std::move(buffer)), loop_(loop) {}

    void prepareToPlay(int, double) override {
        position_ = 0;
        callbacks_ = 0;
        copiedSamples_ = 0;
        completedLoops_ = 0;
        peak_ = 0.0f;
    }

    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override {
        if (info.buffer == nullptr) {
            return;
        }
        info.clearActiveBufferRegion();
        ++callbacks_;
        if (buffer_ == nullptr || buffer_->getNumSamples() <= 0 || (!loop_ && position_ >= buffer_->getNumSamples())) {
            return;
        }

        int remaining = info.numSamples;
        int destinationStart = info.startSample;
        while (remaining > 0 && (loop_ || position_ < buffer_->getNumSamples())) {
            if (loop_ && position_ >= buffer_->getNumSamples()) {
                position_ = 0;
                ++completedLoops_;
            }

            const int samplesToCopy = std::min(remaining, buffer_->getNumSamples() - position_);
            for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel) {
                const int sourceChannel = std::min(channel, buffer_->getNumChannels() - 1);
                info.buffer->copyFrom(
                    channel,
                    destinationStart,
                    *buffer_,
                    sourceChannel,
                    position_,
                    samplesToCopy);
            }
            for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel) {
                peak_ = std::max(peak_, info.buffer->getMagnitude(channel, destinationStart, samplesToCopy));
            }
            position_ += samplesToCopy;
            copiedSamples_ += samplesToCopy;
            destinationStart += samplesToCopy;
            remaining -= samplesToCopy;
        }
    }

    bool isFinished() const {
        return buffer_ == nullptr || position_ >= buffer_->getNumSamples();
    }

    int callbacks() const { return callbacks_; }
    int copiedSamples() const { return copiedSamples_; }
    int completedLoops() const { return completedLoops_; }
    float peak() const { return peak_; }

private:
    std::shared_ptr<juce::AudioBuffer<float>> buffer_;
    bool loop_ = false;
    int position_ = 0;
    int callbacks_ = 0;
    int copiedSamples_ = 0;
    int completedLoops_ = 0;
    float peak_ = 0.0f;
};

struct MetronomeWindowClick {
    int sampleOffset = 0;
    bool accent = false;
};

std::vector<MetronomeWindowClick> metronomeClicksForSnapshotWindow(
    const musicgraph::engine::LoopPlaybackSnapshot& snapshot,
    double windowStartBeat,
    double windowEndBeat,
    double sampleRate,
    int sampleCount) {
    std::vector<MetronomeWindowClick> clicks;
    if (snapshot.loop.endBeat <= snapshot.loop.startBeat) {
        return clicks;
    }

    const double start = musicgraph::engine::normalizeBeatToLoop(windowStartBeat, snapshot.loop);
    const double end = musicgraph::engine::normalizeBeatToLoop(windowEndBeat, snapshot.loop);
    const bool wraps = end <= start + musicgraph::kBeatEpsilon;
    for (const auto& [beat, accent] : metronomeClickBeats(snapshot.loop)) {
        bool inWindow = false;
        double triggerOffset = 0.0;
        if (wraps) {
            if (musicgraph::engine::beatInHalfOpenWindow(beat, start, snapshot.loop.endBeat)) {
                inWindow = true;
                triggerOffset = beat - start;
            } else if (musicgraph::engine::beatInHalfOpenWindow(beat, snapshot.loop.startBeat, end)) {
                inWindow = true;
                triggerOffset = (snapshot.loop.endBeat - start) + (beat - snapshot.loop.startBeat);
            }
        } else if (musicgraph::engine::beatInHalfOpenWindow(beat, start, end)) {
            inWindow = true;
            triggerOffset = beat - start;
        }
        if (!inWindow) {
            continue;
        }
        const double absoluteTriggerBeat = windowStartBeat + triggerOffset;
        const int sampleOffset = std::clamp(
            musicgraph::engine::beatOffsetToSamples(snapshot.tempoMap, windowStartBeat, absoluteTriggerBeat, sampleRate),
            0,
            sampleCount);
        clicks.push_back({sampleOffset, accent});
    }
    return clicks;
}

class SnapshotLoopAudioSource final : public juce::AudioSource {
public:
    explicit SnapshotLoopAudioSource(
        musicgraph::engine::LoopPlaybackSnapshot snapshot,
        double startBeat = -1.0,
        bool includeMetronome = false)
        : snapshot_(std::move(snapshot)), startBeat_(startBeat), includeMetronome_(includeMetronome) {}

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
        const double startBeat = startBeat_ >= 0.0 ? startBeat_ : snapshot_.loop.startBeat;
        musicgraph::engine::prepareSampleClockTransport(transport_, sampleRate_, startBeat);
        musicgraph::engine::startSampleClockTransport(transport_);
        scheduledScratch_.clear();
        scheduledScratch_.reserve(std::max<std::size_t>(snapshot_.notes.size(), 8));
        voices_.clear();
        voices_.reserve(std::max<std::size_t>(snapshot_.notes.size(), 8));
        callbacks_ = 0;
        renderedNotes_ = 0;
        renderedSamples_ = 0;
        metronomeClicks_ = 0;
        completedLoops_ = 0;
        peak_ = 0.0f;
        juce::ignoreUnused(samplesPerBlockExpected);
    }

    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override {
        if (info.buffer == nullptr) {
            return;
        }
        info.clearActiveBufferRegion();
        ++callbacks_;

        const double previousAbsoluteBeat = transport_.absoluteBeat;
        const auto clock = musicgraph::engine::advanceSampleClockLoopPlaybackInto(
            snapshot_,
            transport_,
            info.numSamples,
            scheduledScratch_);
        if (clock.elapsedBeats <= musicgraph::kBeatEpsilon && voices_.empty()) {
            return;
        }

        renderActiveVoices(info, 0);
        for (const auto& scheduled : scheduledScratch_) {
            if (!isBuiltinPreviewSlot(scheduled.instrumentSlotId)) {
                continue;
            }
            ActiveVoice voice;
            voice.instrumentSlotId = scheduled.instrumentSlotId;
            voice.pitch = scheduled.note.pitch;
            voice.velocity = scheduled.note.velocity;
            voice.remainingSamples = std::max(1, scheduled.durationSamples);
            renderVoice(info, voice, std::clamp(scheduled.triggerSampleOffset, 0, info.numSamples));
            if (voice.remainingSamples > 0) {
                voices_.push_back(voice);
            }
            ++renderedNotes_;
        }
        if (includeMetronome_) {
            renderMetronomeClicks(info, clock.previousBeat, clock.currentBeat);
        }

        const double loopLength = snapshot_.loop.endBeat - snapshot_.loop.startBeat;
        if (loopLength > musicgraph::kBeatEpsilon) {
            const auto previousLoop = static_cast<int>(std::floor((previousAbsoluteBeat - snapshot_.loop.startBeat) / loopLength));
            const auto currentLoop = static_cast<int>(std::floor((transport_.absoluteBeat - snapshot_.loop.startBeat) / loopLength));
            completedLoops_ += std::max(0, currentLoop - previousLoop);
        }
    }

    int callbacks() const { return callbacks_; }
    int renderedNotes() const { return renderedNotes_; }
    int metronomeClicks() const { return metronomeClicks_; }
    int renderedSamples() const { return renderedSamples_; }
    int completedLoops() const { return completedLoops_; }
    float peak() const { return peak_; }

private:
    struct ActiveVoice {
        std::string instrumentSlotId;
        int pitch = 60;
        int velocity = 100;
        int remainingSamples = 0;
        double phase = 0.0;
    };

    void renderActiveVoices(const juce::AudioSourceChannelInfo& info, int startSample) {
        auto write = voices_.begin();
        for (auto read = voices_.begin(); read != voices_.end(); ++read) {
            auto voice = *read;
            renderVoice(info, voice, startSample);
            if (voice.remainingSamples > 0) {
                *write++ = voice;
            }
        }
        voices_.erase(write, voices_.end());
    }

    void renderVoice(const juce::AudioSourceChannelInfo& info, ActiveVoice& voice, int relativeStartSample) {
        if (voice.remainingSamples <= 0 || relativeStartSample >= info.numSamples) {
            return;
        }
        relativeStartSample = std::max(0, relativeStartSample);
        const int samplesToRender = std::min(voice.remainingSamples, info.numSamples - relativeStartSample);
        if (samplesToRender <= 0) {
            return;
        }

        const double frequency = midiPitchFrequency(voice.pitch);
        const double phaseStep = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate_;
        const float gain = static_cast<float>(std::clamp(voice.velocity, 1, 127)) / 127.0f * 0.20f;
        const int startSample = info.startSample + relativeStartSample;
        for (int offset = 0; offset < samplesToRender; ++offset) {
            const float value = oscillatorSample(voice.instrumentSlotId, voice.phase) * gain;
            for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel) {
                info.buffer->addSample(channel, startSample + offset, value);
            }
            peak_ = std::max(peak_, std::abs(value));
            voice.phase += phaseStep;
        }
        voice.remainingSamples -= samplesToRender;
        renderedSamples_ += samplesToRender;
    }

    void renderMetronomeClicks(
        const juce::AudioSourceChannelInfo& info,
        double previousAbsoluteBeat,
        double currentAbsoluteBeat) {
        constexpr int clickSamples = 1544;
        for (const auto& click : metronomeClicksForSnapshotWindow(
                 snapshot_,
                 previousAbsoluteBeat,
                 currentAbsoluteBeat,
                 sampleRate_,
                 info.numSamples)) {
            const int startSample = info.startSample + std::clamp(click.sampleOffset, 0, info.numSamples);
            const int endSample = std::min(info.startSample + info.numSamples, startSample + clickSamples);
            const double frequency = click.accent ? 1760.0 : 1320.0;
            const double phaseStep = 2.0 * juce::MathConstants<double>::pi * frequency / sampleRate_;
            const float gain = click.accent ? 0.32f : 0.20f;
            double phase = 0.0;
            for (int sample = startSample; sample < endSample; ++sample) {
                const float progress = static_cast<float>(sample - startSample) / static_cast<float>(std::max(1, endSample - startSample));
                const float envelope = std::max(0.0f, 1.0f - progress);
                const float value = static_cast<float>(std::sin(phase)) * gain * envelope;
                for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel) {
                    info.buffer->addSample(channel, sample, value);
                }
                peak_ = std::max(peak_, std::abs(value));
                phase += phaseStep;
            }
            ++metronomeClicks_;
            renderedSamples_ += std::max(0, endSample - startSample);
        }
    }

    musicgraph::engine::LoopPlaybackSnapshot snapshot_;
    musicgraph::engine::SampleClockTransport transport_;
    std::vector<musicgraph::engine::SampleClockScheduledNote> scheduledScratch_;
    std::vector<ActiveVoice> voices_;
    double sampleRate_ = 44100.0;
    double startBeat_ = -1.0;
    bool includeMetronome_ = false;
    int callbacks_ = 0;
    int renderedNotes_ = 0;
    int metronomeClicks_ = 0;
    int renderedSamples_ = 0;
    int completedLoops_ = 0;
    float peak_ = 0.0f;
};

class Sf2SnapshotLoopAudioSource final : public juce::AudioSource {
public:
    Sf2SnapshotLoopAudioSource(
        musicgraph::engine::LoopPlaybackSnapshot snapshot,
        musicgraph::engine::SoundFont soundFont,
        int bank,
        int preset,
        double startBeat = -1.0)
        : snapshot_(std::move(snapshot)),
          soundFont_(std::move(soundFont)),
          bank_(bank),
          preset_(preset),
          startBeat_(startBeat) {
        prepareScheduledSamples();
    }

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
        const double startBeat = startBeat_ >= 0.0 ? startBeat_ : snapshot_.loop.startBeat;
        musicgraph::engine::prepareSampleClockTransport(transport_, sampleRate_, startBeat);
        musicgraph::engine::startSampleClockTransport(transport_);
        scheduledScratch_.clear();
        scheduledScratch_.reserve(std::max<std::size_t>(snapshot_.notes.size(), 8));
        voices_.clear();
        voices_.reserve(std::max<std::size_t>(preparedNotes_.size(), 8));
        callbacks_ = 0;
        renderedNotes_ = 0;
        renderedSamples_ = 0;
        completedLoops_ = 0;
        peak_ = 0.0f;
        juce::ignoreUnused(samplesPerBlockExpected);
    }

    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override {
        if (info.buffer == nullptr) {
            return;
        }
        info.clearActiveBufferRegion();
        ++callbacks_;

        const double previousAbsoluteBeat = transport_.absoluteBeat;
        const auto clock = musicgraph::engine::advanceSampleClockLoopPlaybackInto(
            snapshot_,
            transport_,
            info.numSamples,
            scheduledScratch_);
        if (clock.elapsedBeats <= musicgraph::kBeatEpsilon && voices_.empty()) {
            return;
        }

        renderActiveVoices(info, 0);
        for (const auto& scheduled : scheduledScratch_) {
            if (!isSf2Slot(scheduled.instrumentSlotId)) {
                continue;
            }
            const auto* prepared = preparedNoteFor(scheduled.note.noteId);
            if (prepared == nullptr) {
                continue;
            }
            ActiveVoice voice;
            voice.prepared = prepared;
            voice.remainingSamples = std::max(1, scheduled.durationSamples);
            voice.sourceStep = sourceStepFor(*prepared, sampleRate_);
            voice.gain = static_cast<float>(std::clamp(scheduled.note.velocity, 1, 127)) / 127.0f * 0.70f;
            voice.fadeSamples = std::max(1, static_cast<int>(sampleRate_ * 0.005));
            voice.totalSamples = voice.remainingSamples;
            renderVoice(info, voice, std::clamp(scheduled.triggerSampleOffset, 0, info.numSamples));
            if (voice.remainingSamples > 0) {
                voices_.push_back(voice);
            }
            ++renderedNotes_;
        }

        const double loopLength = snapshot_.loop.endBeat - snapshot_.loop.startBeat;
        if (loopLength > musicgraph::kBeatEpsilon) {
            const auto previousLoop = static_cast<int>(std::floor((previousAbsoluteBeat - snapshot_.loop.startBeat) / loopLength));
            const auto currentLoop = static_cast<int>(std::floor((transport_.absoluteBeat - snapshot_.loop.startBeat) / loopLength));
            completedLoops_ += std::max(0, currentLoop - previousLoop);
        }
    }

    int callbacks() const { return callbacks_; }
    int renderedNotes() const { return renderedNotes_; }
    int renderedSamples() const { return renderedSamples_; }
    int completedLoops() const { return completedLoops_; }
    float peak() const { return peak_; }

private:
    struct PreparedNote {
        std::string noteId;
        int pitch = 60;
        int sampleRate = 44100;
        int rootKey = 60;
        std::vector<std::int16_t> samples;
    };

    struct ActiveVoice {
        const PreparedNote* prepared = nullptr;
        int remainingSamples = 0;
        int totalSamples = 0;
        int fadeSamples = 1;
        double sourcePosition = 0.0;
        double sourceStep = 1.0;
        float gain = 0.70f;
    };

    void prepareScheduledSamples() {
        preparedNotes_.clear();
        preparedNotes_.reserve(snapshot_.notes.size());
        for (const auto& scheduled : snapshot_.notes) {
            if (!isSf2Slot(scheduled.instrumentSlotId)) {
                continue;
            }
            const auto selection = musicgraph::engine::selectSoundFontSample(
                soundFont_,
                bank_,
                preset_,
                scheduled.note.pitch);
            preparedNotes_.push_back({
                scheduled.note.noteId,
                scheduled.note.pitch,
                selection.sampleRate,
                selection.rootKey,
                selection.samples
            });
        }
        if (preparedNotes_.empty()) {
            throw std::runtime_error("SF2 snapshot loop playback has no prepared SoundFont notes");
        }
    }

    const PreparedNote* preparedNoteFor(const std::string& noteId) const {
        const auto note = std::find_if(preparedNotes_.begin(), preparedNotes_.end(), [&](const PreparedNote& candidate) {
            return candidate.noteId == noteId;
        });
        return note == preparedNotes_.end() ? nullptr : &*note;
    }

    double sourceStepFor(const PreparedNote& prepared, double outputSampleRate) const {
        const double pitchRatio = std::pow(2.0, (static_cast<double>(prepared.pitch - prepared.rootKey)) / 12.0);
        return (static_cast<double>(prepared.sampleRate) / outputSampleRate) * pitchRatio;
    }

    void renderActiveVoices(const juce::AudioSourceChannelInfo& info, int startSample) {
        auto write = voices_.begin();
        for (auto read = voices_.begin(); read != voices_.end(); ++read) {
            auto voice = *read;
            renderVoice(info, voice, startSample);
            if (voice.remainingSamples > 0) {
                *write++ = voice;
            }
        }
        voices_.erase(write, voices_.end());
    }

    void renderVoice(const juce::AudioSourceChannelInfo& info, ActiveVoice& voice, int relativeStartSample) {
        if (voice.prepared == nullptr || voice.remainingSamples <= 0 || relativeStartSample >= info.numSamples) {
            return;
        }
        relativeStartSample = std::max(0, relativeStartSample);
        const int samplesToRender = std::min(voice.remainingSamples, info.numSamples - relativeStartSample);
        if (samplesToRender <= 0) {
            return;
        }

        const int startSample = info.startSample + relativeStartSample;
        for (int offset = 0; offset < samplesToRender; ++offset) {
            const auto sourceIndex = static_cast<std::size_t>(voice.sourcePosition);
            if (sourceIndex + 1 >= voice.prepared->samples.size()) {
                voice.remainingSamples = 0;
                break;
            }
            const double fraction = voice.sourcePosition - static_cast<double>(sourceIndex);
            const double interpolated = static_cast<double>(voice.prepared->samples[sourceIndex]) * (1.0 - fraction)
                + static_cast<double>(voice.prepared->samples[sourceIndex + 1]) * fraction;
            const int renderedForVoice = voice.totalSamples - voice.remainingSamples;
            float envelope = 1.0f;
            if (renderedForVoice < voice.fadeSamples) {
                envelope = static_cast<float>(renderedForVoice) / static_cast<float>(voice.fadeSamples);
            } else if (voice.remainingSamples < voice.fadeSamples) {
                envelope = static_cast<float>(voice.remainingSamples) / static_cast<float>(voice.fadeSamples);
            }
            const float value = static_cast<float>(interpolated / 32768.0) * voice.gain * envelope;
            for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel) {
                info.buffer->addSample(channel, startSample + offset, value);
            }
            peak_ = std::max(peak_, std::abs(value));
            voice.sourcePosition += voice.sourceStep;
            --voice.remainingSamples;
            ++renderedSamples_;
        }
    }

    musicgraph::engine::LoopPlaybackSnapshot snapshot_;
    musicgraph::engine::SoundFont soundFont_;
    musicgraph::engine::SampleClockTransport transport_;
    std::vector<musicgraph::engine::SampleClockScheduledNote> scheduledScratch_;
    std::vector<PreparedNote> preparedNotes_;
    std::vector<ActiveVoice> voices_;
    int bank_ = 0;
    int preset_ = 0;
    double sampleRate_ = 44100.0;
    double startBeat_ = -1.0;
    int callbacks_ = 0;
    int renderedNotes_ = 0;
    int renderedSamples_ = 0;
    int completedLoops_ = 0;
    float peak_ = 0.0f;
};

class Vst3SnapshotLoopAudioSource final : public juce::AudioSource {
public:
    Vst3SnapshotLoopAudioSource(
        musicgraph::engine::LoopPlaybackSnapshot snapshot,
        std::unique_ptr<juce::AudioPluginInstance> plugin,
        double startBeat = -1.0)
        : snapshot_(std::move(snapshot)), plugin_(std::move(plugin)), startBeat_(startBeat) {
        if (plugin_ == nullptr) {
            throw std::runtime_error("VST3 snapshot loop playback requires a plugin instance");
        }
    }

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
        blockSize_ = std::clamp(samplesPerBlockExpected, 1, 8192);
        const double startBeat = startBeat_ >= 0.0 ? startBeat_ : snapshot_.loop.startBeat;
        musicgraph::engine::prepareSampleClockTransport(transport_, sampleRate_, startBeat);
        musicgraph::engine::startSampleClockTransport(transport_);
        plugin_->setPlayConfigDetails(0, 2, sampleRate_, blockSize_);
        plugin_->prepareToPlay(sampleRate_, blockSize_);
        blockBuffer_.setSize(2, blockSize_, false, false, true);
        scheduledScratch_.clear();
        scheduledScratch_.reserve(std::max<std::size_t>(snapshot_.notes.size(), 8));
        activeNotes_.clear();
        activeNotes_.reserve(std::max<std::size_t>(snapshot_.notes.size(), 8));
        callbacks_ = 0;
        renderedNotes_ = 0;
        renderedSamples_ = 0;
        completedLoops_ = 0;
        peak_ = 0.0f;
    }

    void releaseResources() override {
        if (plugin_ != nullptr) {
            plugin_->releaseResources();
        }
    }

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override {
        if (info.buffer == nullptr) {
            return;
        }
        info.clearActiveBufferRegion();
        ++callbacks_;

        const double previousAbsoluteBeat = transport_.absoluteBeat;
        const auto clock = musicgraph::engine::advanceSampleClockLoopPlaybackInto(
            snapshot_,
            transport_,
            info.numSamples,
            scheduledScratch_);

        juce::MidiBuffer midi;
        drainActiveNoteOffs(midi, info.numSamples);
        for (const auto& scheduled : scheduledScratch_) {
            if (!isVst3Slot(scheduled.instrumentSlotId)) {
                continue;
            }
            const int noteOnOffset = std::clamp(scheduled.triggerSampleOffset, 0, std::max(0, info.numSamples - 1));
            const int durationSamples = std::max(1, scheduled.durationSamples);
            midi.addEvent(
                juce::MidiMessage::noteOn(1, scheduled.note.pitch, static_cast<juce::uint8>(std::clamp(scheduled.note.velocity, 1, 127))),
                noteOnOffset);

            const int samplesRemainingInBlock = info.numSamples - noteOnOffset;
            if (durationSamples <= samplesRemainingInBlock) {
                midi.addEvent(juce::MidiMessage::noteOff(1, scheduled.note.pitch), std::max(noteOnOffset, noteOnOffset + durationSamples - 1));
            } else {
                activeNotes_.push_back({
                    scheduled.note.pitch,
                    durationSamples - samplesRemainingInBlock
                });
            }
            ++renderedNotes_;
        }

        if (clock.elapsedBeats <= musicgraph::kBeatEpsilon && midi.isEmpty()) {
            return;
        }

        blockBuffer_.setSize(2, info.numSamples, false, false, true);
        blockBuffer_.clear();
        plugin_->processBlock(blockBuffer_, midi);
        for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel) {
            const int sourceChannel = std::min(channel, blockBuffer_.getNumChannels() - 1);
            info.buffer->copyFrom(channel, info.startSample, blockBuffer_, sourceChannel, 0, info.numSamples);
            peak_ = std::max(peak_, blockBuffer_.getMagnitude(sourceChannel, 0, info.numSamples));
        }
        renderedSamples_ += info.numSamples;

        const double loopLength = snapshot_.loop.endBeat - snapshot_.loop.startBeat;
        if (loopLength > musicgraph::kBeatEpsilon) {
            const auto previousLoop = static_cast<int>(std::floor((previousAbsoluteBeat - snapshot_.loop.startBeat) / loopLength));
            const auto currentLoop = static_cast<int>(std::floor((transport_.absoluteBeat - snapshot_.loop.startBeat) / loopLength));
            completedLoops_ += std::max(0, currentLoop - previousLoop);
        }
    }

    int callbacks() const { return callbacks_; }
    int renderedNotes() const { return renderedNotes_; }
    int renderedSamples() const { return renderedSamples_; }
    int completedLoops() const { return completedLoops_; }
    float peak() const { return peak_; }

private:
    struct ActiveNote {
        int pitch = 60;
        int remainingSamples = 0;
    };

    void drainActiveNoteOffs(juce::MidiBuffer& midi, int blockSamples) {
        auto write = activeNotes_.begin();
        for (auto read = activeNotes_.begin(); read != activeNotes_.end(); ++read) {
            auto active = *read;
            if (active.remainingSamples <= blockSamples) {
                midi.addEvent(juce::MidiMessage::noteOff(1, active.pitch), std::max(0, active.remainingSamples - 1));
            } else {
                active.remainingSamples -= blockSamples;
                *write++ = active;
            }
        }
        activeNotes_.erase(write, activeNotes_.end());
    }

    musicgraph::engine::LoopPlaybackSnapshot snapshot_;
    std::unique_ptr<juce::AudioPluginInstance> plugin_;
    musicgraph::engine::SampleClockTransport transport_;
    std::vector<musicgraph::engine::SampleClockScheduledNote> scheduledScratch_;
    std::vector<ActiveNote> activeNotes_;
    juce::AudioBuffer<float> blockBuffer_;
    double sampleRate_ = 44100.0;
    double startBeat_ = -1.0;
    int blockSize_ = 512;
    int callbacks_ = 0;
    int renderedNotes_ = 0;
    int renderedSamples_ = 0;
    int completedLoops_ = 0;
    float peak_ = 0.0f;
};

class AppMidiInputCallback final : public juce::MidiInputCallback {
public:
    AppMidiInputCallback(AppMidiQueue& captureQueue, AppMidiQueue& monitorQueue)
        : captureQueue_(captureQueue), monitorQueue_(monitorQueue) {}

    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override {
        juce::ignoreUnused(source);
        ++messageCount_;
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
        double timestampBeats = message.getTimeStamp();
        if (timestampBeats <= 0.0) {
            timestampBeats = 1.0 + 0.25 * static_cast<double>(messageCount_.load());
        }
        const auto event = musicgraph::engine::makeMidiShortRealtimeEvent(0, packed, timestampBeats);
        if (!captureQueue_.tryPush(event)) {
            ++captureDroppedPushCount_;
        }
        if (!monitorQueue_.tryPush(event)) {
            ++monitorDroppedPushCount_;
        }
        if (message.isNoteOn()) {
            ++noteOnCount_;
        }
    }

    void injectTestNotePair() {
        auto noteOn = juce::MidiMessage::noteOn(1, 40, static_cast<juce::uint8>(92));
        noteOn.setTimeStamp(1.01);
        handleIncomingMidiMessage(nullptr, noteOn);

        auto noteOff = juce::MidiMessage::noteOff(1, 40);
        noteOff.setTimeStamp(1.37);
        handleIncomingMidiMessage(nullptr, noteOff);
    }

    int messageCount() const { return messageCount_.load(); }
    int noteOnCount() const { return noteOnCount_.load(); }
    int ignoredLongMessageCount() const { return ignoredLongMessageCount_.load(); }
    int captureDroppedPushCount() const { return captureDroppedPushCount_.load(); }
    int monitorDroppedPushCount() const { return monitorDroppedPushCount_.load(); }
    int droppedPushCount() const { return captureDroppedPushCount_.load() + monitorDroppedPushCount_.load(); }

private:
    AppMidiQueue& captureQueue_;
    AppMidiQueue& monitorQueue_;
    std::atomic<int> messageCount_{0};
    std::atomic<int> noteOnCount_{0};
    std::atomic<int> ignoredLongMessageCount_{0};
    std::atomic<int> captureDroppedPushCount_{0};
    std::atomic<int> monitorDroppedPushCount_{0};
};

PreviewCallbackResult exercisePreviewAudioSource(const PreviewAudioResult& preview) {
    if (preview.buffer == nullptr || preview.samples <= 0) {
        throw std::runtime_error("preview render has no audio buffer");
    }

    PreviewBufferAudioSource source(preview.buffer);
    source.prepareToPlay(512, preview.sampleRate);
    juce::AudioBuffer<float> output(2, 512);
    while (!source.isFinished()) {
        juce::AudioSourceChannelInfo info(&output, 0, output.getNumSamples());
        source.getNextAudioBlock(info);
    }
    source.releaseResources();

    PreviewCallbackResult result;
    result.callbacks = source.callbacks();
    result.samples = source.copiedSamples();
    result.completedLoops = source.completedLoops();
    result.peak = source.peak();
    if (result.callbacks <= 0 || result.samples <= 0 || result.peak <= 0.0f) {
        throw std::runtime_error("preview audio source callback produced silence");
    }
    return result;
}

PreviewCallbackResult exerciseLoopingPreviewAudioSource(const PreviewAudioResult& preview, int extraSamples) {
    if (preview.buffer == nullptr || preview.samples <= 0) {
        throw std::runtime_error("loop preview render has no audio buffer");
    }

    PreviewBufferAudioSource source(preview.buffer, true);
    source.prepareToPlay(512, preview.sampleRate);
    juce::AudioBuffer<float> output(2, 512);
    const int totalSamples = preview.samples + std::max(1, extraSamples);
    for (int rendered = 0; rendered < totalSamples; rendered += output.getNumSamples()) {
        juce::AudioSourceChannelInfo info(&output, 0, output.getNumSamples());
        source.getNextAudioBlock(info);
    }
    source.releaseResources();

    PreviewCallbackResult result;
    result.callbacks = source.callbacks();
    result.samples = source.copiedSamples();
    result.completedLoops = source.completedLoops();
    result.peak = source.peak();
    if (result.completedLoops <= 0 || result.samples <= preview.samples || result.peak <= 0.0f) {
        throw std::runtime_error("looping preview audio source did not continue past the first buffer");
    }
    return result;
}

PreviewCallbackResult exerciseSnapshotLoopAudioSource(const DawViewModel& model, int extraSamples, bool includeMetronome = false) {
    auto snapshot = musicgraph::engine::createLoopPlaybackSnapshot(model.project, model.section.id);
    if (snapshot.notes.empty()) {
        throw std::runtime_error("snapshot loop playback has no scheduled notes");
    }

    constexpr double sampleRate = 44100.0;
    SnapshotLoopAudioSource source(std::move(snapshot), -1.0, includeMetronome);
    source.prepareToPlay(512, sampleRate);
    juce::AudioBuffer<float> output(2, 512);

    const double loopLength = model.section.loop.endBeat - model.section.loop.startBeat;
    const int loopSamples = musicgraph::engine::samplePositionForBeat(
        model.project.tempoMap,
        model.section.loop.startBeat + loopLength * 2.0,
        sampleRate)
        - musicgraph::engine::samplePositionForBeat(model.project.tempoMap, model.section.loop.startBeat, sampleRate);
    const int totalSamples = std::max(1, loopSamples + std::max(1, extraSamples));
    for (int rendered = 0; rendered < totalSamples; rendered += output.getNumSamples()) {
        juce::AudioSourceChannelInfo info(&output, 0, output.getNumSamples());
        source.getNextAudioBlock(info);
    }
    source.releaseResources();

    PreviewCallbackResult result;
    result.callbacks = source.callbacks();
    result.samples = source.renderedSamples();
    result.completedLoops = source.completedLoops();
    result.peak = source.peak();
    if (source.renderedNotes() <= 0
            || result.completedLoops < 2
            || result.samples <= 0
            || result.peak <= 0.0f
            || (includeMetronome && source.metronomeClicks() <= 0)) {
        throw std::runtime_error("snapshot loop audio source did not render continuous built-in playback");
    }
    return result;
}

PreviewCallbackResult exerciseVst3SnapshotLoopAudioSource(
    const DawViewModel& model,
    int extraSamples,
    const std::string& explicitPluginPath) {
    auto snapshot = musicgraph::engine::createLoopPlaybackSnapshot(model.project, model.section.id, model.track.id);
    if (snapshot.notes.empty()) {
        throw std::runtime_error("VST3 snapshot loop playback has no scheduled notes");
    }

    constexpr double sampleRate = 44100.0;
    juce::String pluginName;
    auto plugin = loadVst3PluginForPreview(
        vst3PluginPathForSelection(model, explicitPluginPath),
        sampleRate,
        512,
        pluginName);
    Vst3SnapshotLoopAudioSource source(std::move(snapshot), std::move(plugin));
    source.prepareToPlay(512, sampleRate);
    juce::AudioBuffer<float> output(2, 512);

    const double loopLength = model.section.loop.endBeat - model.section.loop.startBeat;
    const int loopSamples = musicgraph::engine::samplePositionForBeat(
        model.project.tempoMap,
        model.section.loop.startBeat + loopLength * 2.0,
        sampleRate)
        - musicgraph::engine::samplePositionForBeat(model.project.tempoMap, model.section.loop.startBeat, sampleRate);
    const int totalSamples = std::max(1, loopSamples + std::max(1, extraSamples));
    for (int rendered = 0; rendered < totalSamples; rendered += output.getNumSamples()) {
        juce::AudioSourceChannelInfo info(&output, 0, output.getNumSamples());
        source.getNextAudioBlock(info);
    }
    source.releaseResources();

    PreviewCallbackResult result;
    result.callbacks = source.callbacks();
    result.samples = source.renderedSamples();
    result.completedLoops = source.completedLoops();
    result.peak = source.peak();
    if (source.renderedNotes() <= 0
            || result.completedLoops < 2
            || result.samples <= 0
            || result.peak <= 0.0f) {
        throw std::runtime_error("VST3 snapshot loop audio source did not render continuous plugin playback");
    }
    return result;
}

PreviewCallbackResult exerciseSf2SnapshotLoopAudioSource(
    const DawViewModel& model,
    int extraSamples) {
    auto snapshot = musicgraph::engine::createLoopPlaybackSnapshot(model.project, model.section.id, model.track.id);
    if (snapshot.notes.empty()) {
        throw std::runtime_error("SF2 snapshot loop playback has no scheduled notes");
    }

    const auto& instrument = sf2InstrumentForSelection(model);
    const auto preset = sf2PresetForInstrument(instrument);
    constexpr double sampleRate = 44100.0;
    Sf2SnapshotLoopAudioSource source(
        std::move(snapshot),
        musicgraph::engine::parseSoundFont(instrument.path),
        preset.bank,
        preset.preset);
    source.prepareToPlay(512, sampleRate);
    juce::AudioBuffer<float> output(2, 512);

    const double loopLength = model.section.loop.endBeat - model.section.loop.startBeat;
    const int loopSamples = musicgraph::engine::samplePositionForBeat(
        model.project.tempoMap,
        model.section.loop.startBeat + loopLength * 2.0,
        sampleRate)
        - musicgraph::engine::samplePositionForBeat(model.project.tempoMap, model.section.loop.startBeat, sampleRate);
    const int totalSamples = std::max(1, loopSamples + std::max(1, extraSamples));
    for (int rendered = 0; rendered < totalSamples; rendered += output.getNumSamples()) {
        juce::AudioSourceChannelInfo info(&output, 0, output.getNumSamples());
        source.getNextAudioBlock(info);
    }
    source.releaseResources();

    PreviewCallbackResult result;
    result.callbacks = source.callbacks();
    result.samples = source.renderedSamples();
    result.completedLoops = source.completedLoops();
    result.peak = source.peak();
    if (source.renderedNotes() <= 0
            || result.completedLoops < 2
            || result.samples <= 0
            || result.peak <= 0.0f) {
        throw std::runtime_error("SF2 snapshot loop audio source did not render continuous SoundFont playback");
    }
    return result;
}

void applySlowPreviewTempoMap(DawViewModel& model) {
    model.project.tempoMap = {{0.0, 60.0}};
}

bool previewDurationAtLeast(const PreviewAudioResult& preview, double seconds) {
    return preview.sampleRate > 0.0
        && preview.samples >= static_cast<int>(std::floor(preview.sampleRate * seconds));
}

PreviewAudioResult auditionActiveProposalPreview(DawViewModel& model, const std::string& explicitPluginPath = {}) {
    ensureProposalInProject(model);
    musicgraph::auditionProposal(model.project, model.proposal->id);
    model.proposal = activeProposalForSelection(model.project, model.section.id, model.track.id);
    refreshViewModel(model);
    if (!model.proposal.has_value() || model.proposal->status != musicgraph::ProposalStatus::Auditioned) {
        throw std::runtime_error("proposal audition did not enter auditioned state");
    }
    auto auditionModel = model;
    auditionModel.proposalNotes = unmutedProposalNotes(model);
    if (auditionModel.proposalNotes.empty()) {
        throw std::runtime_error("all pending proposal notes are muted");
    }
    if (isVst3Slot(auditionModel.track.instrumentSlotId)) {
        return renderProposalVst3Preview(auditionModel, explicitPluginPath);
    }
    if (isSf2Slot(auditionModel.track.instrumentSlotId)) {
        return renderProposalSf2Preview(auditionModel);
    }
    return renderProposalBuiltinPreview(auditionModel);
}

PreviewAudioResult auditionSelectedProposalNotePreview(
    DawViewModel& model,
    std::size_t noteIndex,
    const std::string& explicitPluginPath = {}) {
    if (noteIndex >= model.proposalNotes.size()) {
        throw std::runtime_error("selected proposal note index is out of range");
    }
    const auto selectedNote = model.proposalNotes[noteIndex];
    ensureProposalInProject(model);
    musicgraph::auditionProposal(model.project, model.proposal->id);
    model.proposal = activeProposalForSelection(model.project, model.section.id, model.track.id);
    refreshViewModel(model);
    if (!model.proposal.has_value() || model.proposal->status != musicgraph::ProposalStatus::Auditioned) {
        throw std::runtime_error("proposal solo audition did not enter auditioned state");
    }

    auto soloModel = model;
    soloModel.proposalNotes = {selectedNote};
    if (isVst3Slot(soloModel.track.instrumentSlotId)) {
        return renderProposalVst3Preview(soloModel, explicitPluginPath);
    }
    if (isSf2Slot(soloModel.track.instrumentSlotId)) {
        return renderProposalSf2Preview(soloModel);
    }
    return renderProposalBuiltinPreview(soloModel);
}

std::string proposalEvidenceLine(const musicgraph::ProposalCatalogEvidence& evidence) {
    std::string source = evidence.label.empty() ? evidence.songId : evidence.label;
    if (source.empty()) {
        source = "unknown source";
    }
    std::string line = "evidence " + source;
    if (!evidence.sectionPurpose.empty()) {
        line += " " + evidence.sectionPurpose;
    }
    if (!evidence.role.empty()) {
        line += " " + evidence.role;
    }
    if (!evidence.reason.empty()) {
        line += " - " + evidence.reason;
    }
    return line;
}

std::vector<std::string> proposalReviewPanelLines(const DawViewModel& model) {
    std::vector<std::string> lines;
    if (!model.proposal.has_value()) {
        lines.push_back("no pending proposal loaded");
        return lines;
    }
    const auto& proposal = *model.proposal;
    lines.push_back("proposal " + proposal.id);
    lines.push_back("target " + proposal.trackId);
    lines.push_back("pending notes " + std::to_string(proposal.notes.size()));
    if (!proposal.rationale.empty()) {
        lines.push_back("rationale " + proposal.rationale);
    }
    if (!proposal.catalogEvidence.empty()) {
        lines.push_back(proposalEvidenceLine(proposal.catalogEvidence.front()));
    }
    return lines;
}

std::string defaultProposalPrompt(const DawViewModel& model);
std::string proposalPromptForExport(const DawViewModel& model, const std::string& promptPath, const std::string& stylePath);
std::string exportProposalContext(const DawViewModel& model, const std::string& path, const std::string& promptPath, const std::string& stylePath);
struct CodexBundleExport {
    std::string context;
    std::string prompt;
    std::string manifest;
    std::string requestId;
};
CodexBundleExport exportCodexProposalBundle(const DawViewModel& model,
    const std::string& directory,
    const std::string& promptPath,
    const std::string& stylePath);

void applySmokeActions(DawViewModel& model, const AppOptions& options) {
    if (options.smokeAcceptProposal && options.smokeRejectProposal) {
        throw std::runtime_error("proposal smoke can accept or reject, not both");
    }
    std::optional<std::size_t> midiNoteOnsBeforeAcceptedProposalExport;
    if (options.smokeSelectSecondTrack) {
        std::vector<std::string> sectionTrackIds;
        for (const auto& track : model.project.tracks) {
            if (track.sectionId == model.section.id) {
                sectionTrackIds.push_back(track.id);
            }
        }
        if (sectionTrackIds.size() < 2) {
            throw std::runtime_error("select second track smoke requires at least two tracks in the current section");
        }
        selectTrack(model, sectionTrackIds[1]);
        if (model.track.id != sectionTrackIds[1]
                || model.track.sectionId != model.section.id
                || model.committedNotes.empty()) {
            throw std::runtime_error("select second track smoke did not update the selected track view");
        }
    }
    if (options.smokeSelectSecondSection) {
        if (model.project.sections.size() < 2) {
            throw std::runtime_error("select second section smoke requires at least two sections");
        }
        const auto targetSectionId = model.project.sections[1].id;
        selectSection(model, targetSectionId);
        if (model.section.id != targetSectionId
                || model.track.sectionId != targetSectionId
                || model.committedNotes.empty()) {
            throw std::runtime_error("select second section smoke did not update the selected section view");
        }
    }
    if (options.smokeCreateNewSong) {
        if (options.newProjectTitle.empty()
                || model.project.metadata.title != options.newProjectTitle
                || model.project.metadata.projectId.rfind("project:", 0) != 0
                || model.project.completeSongId.rfind("song-root:", 0) != 0
                || model.project.sections.size() != 1
                || model.project.tracks.size() != 1
                || model.project.clips.size() != 1
                || !model.committedNotes.empty()
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "create_new_song"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("create new song smoke did not initialize a valid editable project");
        }
    }
    if (options.smokeExportProposalContext) {
        const auto expectedPrompt = proposalPromptForExport(model, options.promptPath, options.stylePath);
        const auto context = exportProposalContext(model, options.contextOutputPath, options.promptPath, options.stylePath);
        const auto persisted = readTextFile(options.contextOutputPath);
        if (context != persisted
                || context.find("\"schemaVersion\":\"musicgraph-proposal-context/v1\"") == std::string::npos
                || context.find("\"sectionId\":\"" + model.section.id + "\"") == std::string::npos
                || context.find("\"trackId\":\"" + model.track.id + "\"") == std::string::npos
                || context.find(expectedPrompt) == std::string::npos
                || context.find("\"primitiveInventory\"") == std::string::npos
                || context.find("\"generationPipeline\"") == std::string::npos
                || context.find("\"recursiveDecomposition\"") == std::string::npos
                || context.find("\"musicalQuery\"") == std::string::npos
                || (model.catalogLoaded && context.find("\"relevanceHints\"") == std::string::npos)
                || (model.catalogLoaded && context.find("\"detailEvidence\"") == std::string::npos)
                || (model.catalogLoaded && context.find("\"songId\"") == std::string::npos)) {
            throw std::runtime_error("export proposal context smoke did not write the selected context artifact");
        }
    }
    if (options.smokeExportCodexBundle) {
        const auto expectedPrompt = proposalPromptForExport(model, options.promptPath, options.stylePath);
        const auto bundle = exportCodexProposalBundle(model, options.bundleOutputDir, options.promptPath, options.stylePath);
        const auto root = std::filesystem::path(options.bundleOutputDir);
        const auto context = readTextFile((root / "proposal-context.json").string());
        const auto prompt = readTextFile((root / "CODEX_PROMPT.md").string());
        const auto manifest = readTextFile((root / "workflow.manifest.json").string());
        if (context != bundle.context
                || bundle.prompt != expectedPrompt
                || prompt.find(expectedPrompt) == std::string::npos
                || prompt.find("graph.generationPipeline") == std::string::npos
                || prompt.find("graph.recursiveDecomposition") == std::string::npos
                || prompt.find("catalog.musicalQuery") == std::string::npos
                || prompt.find("catalog.queryEvidence") == std::string::npos
                || prompt.find("catalog.detailEvidence") == std::string::npos
                || prompt.find("catalog.noteEvidence") == std::string::npos
                || prompt.find("Do not overwrite, delete, or replace committed notes") == std::string::npos
                || prompt.find("proposal acceptance is append-only") == std::string::npos
                || manifest != bundle.manifest
                || manifest.find("\"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"") == std::string::npos
                || manifest.find("\"contextDigest\": \"" + sha1Hex(context) + "\"") == std::string::npos
                || manifest.find("\"contextFile\": \"proposal-context.json\"") == std::string::npos
                || manifest.find("\"promptFile\": \"CODEX_PROMPT.md\"") == std::string::npos
                || manifest.find("\"expectedProposalFile\": \"proposal.pending.json\"") == std::string::npos
                || manifest.find("\"structureContext\"") == std::string::npos
                || manifest.find("\"catalogContext\"") == std::string::npos
                || manifest.find("\"hasMusicalQuery\": true") == std::string::npos
                || manifest.find("graph.generationPipeline") == std::string::npos
                || manifest.find("catalog.musicalQuery") == std::string::npos
                || manifest.find("catalog.queryEvidence") == std::string::npos
                || manifest.find("catalog.detailEvidence") == std::string::npos
                || manifest.find("catalog.noteEvidence") == std::string::npos
                || manifest.find("Do not overwrite, delete, or replace committed notes") == std::string::npos
                || manifest.find("proposal acceptance is append-only") == std::string::npos
                || manifest.find(bundle.requestId) == std::string::npos
                || manifest.find(expectedPrompt) == std::string::npos) {
            throw std::runtime_error("export Codex proposal bundle smoke did not write the expected request bundle");
        }
    }
    if (options.smokeLoadProposal) {
        if (model.proposal.has_value() || !model.proposalNotes.empty()) {
            throw std::runtime_error("load proposal smoke must start without an already loaded proposal");
        }
        loadProposalForSelection(model, options.loadProposalPath);
        if (!model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::Pending
                || model.proposalNotes.empty()
                || model.proposal->sectionId != model.section.id
                || model.proposal->trackId != model.track.id) {
            throw std::runtime_error("load proposal smoke did not show pending proposal material for the active target");
        }
    }
    if (options.smokeLoadCodexBundleProposal) {
        if (model.proposal.has_value() || !model.proposalNotes.empty()) {
            throw std::runtime_error("load Codex bundle proposal smoke must start without an already loaded proposal");
        }
        const auto bundleManifest = readTextFile((std::filesystem::path(options.bundleOutputDir) / "workflow.manifest.json").string());
        const auto expectedContextDigest = manifestStringField(bundleManifest, "contextDigest");
        loadCodexBundleProposalForSelection(model, options.bundleOutputDir);
        const bool pendingNotesHaveContextDigest = !expectedContextDigest.has_value()
            || std::all_of(model.proposalNotes.begin(), model.proposalNotes.end(), [&](const auto& note) {
                return noteHasProvenance(
                    note,
                    std::string(kProposalContextDigestProvenancePrefix) + *expectedContextDigest);
            });
        if (!model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::Pending
                || model.proposalNotes.empty()
                || model.proposal->sectionId != model.section.id
                || model.proposal->trackId != model.track.id
                || model.proposal->instrumentRole != model.track.role
                || !pendingNotesHaveContextDigest) {
            throw std::runtime_error("load Codex bundle proposal smoke did not show pending proposal material for the active target");
        }
    }
    if (options.smokeProposalReviewPanel) {
        const auto lines = proposalReviewPanelLines(model);
        const auto contains = [&](const std::string& text) {
            return std::any_of(lines.begin(), lines.end(), [&](const auto& line) {
                return line.find(text) != std::string::npos;
            });
        };
        if (!model.proposal.has_value()
                || !contains("proposal " + model.proposal->id)
                || !contains("rationale")
                || !contains(model.proposal->rationale)
                || model.proposal->catalogEvidence.empty()
                || !contains("evidence")
                || !contains(model.proposal->catalogEvidence.front().songId)
                || !contains(model.proposal->catalogEvidence.front().reason)) {
            throw std::runtime_error("proposal review panel smoke did not expose rationale and catalog evidence");
        }
    }
    if (options.smokeAddSection) {
        const auto beforeSections = model.project.sections.size();
        addAuthoredSection(model);
        if (model.project.sections.size() != beforeSections + 1
                || model.section.id.empty()
                || model.track.sectionId != model.section.id
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "add_role_track"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("add section smoke did not create and select a valid section with a role track");
        }
    }
    if (options.smokeUpdateSectionPurpose) {
        const auto beforePurpose = model.section.purpose;
        const auto purpose = cycleSelectedSectionPurpose(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated section purpose", model.section.id, model.track.id);
        if (purpose == beforePurpose
                || model.section.purpose != purpose
                || model.inspection.currentSectionPurpose != purpose
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_section_purpose"
                || context.find("\"purpose\":\"" + purpose + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("section purpose smoke did not update selected-section structure context");
        }
    }
    if (options.smokeUpdateLoopPolicy) {
        const auto beforePolicy = model.section.loopPolicy;
        const auto policy = cycleSelectedSectionLoopPolicy(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated loop policy", model.section.id, model.track.id);
        if (policy == beforePolicy
                || model.section.loopPolicy != policy
                || model.inspection.currentSectionLoopPolicy != policy
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_section_loop_policy"
                || context.find("\"loopPolicy\":\"" + policy + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("section loop policy smoke did not update selected-section structure context");
        }
    }
    if (options.smokeUpdateSectionFamily) {
        const auto family = updateSelectedSectionFamily(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated section family", model.section.id, model.track.id);
        if (model.inspection.currentSectionFamilyId != family.id
                || model.inspection.currentSectionFamilyMode != family.mode
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_section_family"
                || context.find("\"sectionFamilyId\":\"" + family.id + "\"") == std::string::npos
                || context.find("\"sectionFamilyMode\":\"" + family.mode + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("section family smoke did not update selected-section structure context");
        }
    }
    if (options.smokeUpdateVariationFamily) {
        const auto family = updateSelectedTrackVariationFamily(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated variation family", model.section.id, model.track.id);
        const auto hasFamily = std::any_of(model.inspection.currentTrackVariationFamilies.begin(), model.inspection.currentTrackVariationFamilies.end(), [&](const auto& candidate) {
            return candidate.id == family.id && candidate.variationType == family.variationType;
        });
        if (!hasFamily
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_pattern_variation_family"
                || context.find("\"variationFamilies\":[") == std::string::npos
                || context.find("\"id\":\"" + family.id + "\"") == std::string::npos
                || context.find("\"variationType\":\"" + family.variationType + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("variation family smoke did not update selected-track structure context");
        }
    }
    if (options.smokeUpdatePatternCollection) {
        const auto collection = updateSelectedTrackPatternCollection(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated pattern collection", model.section.id, model.track.id);
        const auto hasCollection = std::any_of(model.inspection.currentTrackPatternCollections.begin(), model.inspection.currentTrackPatternCollections.end(), [&](const auto& candidate) {
            return candidate.id == collection.id && candidate.name == collection.name;
        });
        if (!hasCollection
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_pattern_collection"
                || context.find("\"patternCollections\":[") == std::string::npos
                || context.find("\"id\":\"" + collection.id + "\"") == std::string::npos
                || context.find("\"name\":\"" + collection.name + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("pattern collection smoke did not update selected-track structure context");
        }
    }
    if (options.smokeUpdateCallResponseGroup) {
        const auto group = updateSelectedTrackCallResponseGroup(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated call response group", model.section.id, model.track.id);
        const auto hasGroup = std::any_of(model.inspection.currentTrackCallResponseGroups.begin(), model.inspection.currentTrackCallResponseGroups.end(), [&](const auto& candidate) {
            return candidate.id == group.id && candidate.name == group.name;
        });
        if (!hasGroup
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_skeleton_call_response_group"
                || context.find("\"callResponseGroups\":[") == std::string::npos
                || context.find("\"id\":\"" + group.id + "\"") == std::string::npos
                || context.find("\"name\":\"" + group.name + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("call response smoke did not update selected-track structure context");
        }
    }
    if (options.smokeUpdateAssetManifest) {
        const auto assetCount = refreshSelectedSectionAssetManifest(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated asset manifest", model.section.id, model.track.id);
        if (assetCount == 0
                || model.inspection.currentSectionAssetCount != static_cast<int>(assetCount)
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_section_asset_manifest"
                || context.find("\"assetManifest\":{\"roleAssets\":[") == std::string::npos
                || context.find("\"trackId\":\"" + model.track.id + "\"") == std::string::npos
                || context.find("\"label\":\"" + model.track.role + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("section asset manifest smoke did not update selected-section structure context");
        }
    }
    if (options.smokeUpdateSkeletonFunction) {
        const auto beforeFunction = model.inspection.currentTrackSubsectionSkeletonFunction;
        const auto function = cycleSelectedTrackSkeletonFunction(model);
        const auto context = serializeProposalContextJson(model.project, "write for updated skeleton function", model.section.id, model.track.id);
        if (function == beforeFunction
                || model.inspection.currentTrackSubsectionSkeletonFunction != function
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_subsection_skeleton_function"
                || context.find("\"subsectionSkeletonFunction\":\"" + function + "\"") == std::string::npos
                || context.find("\"function\":\"" + function + "\"") == std::string::npos
                || !model.validationIssues.empty()) {
            throw std::runtime_error("skeleton function smoke did not update selected-track structure context");
        }
    }
    if (options.smokeAddRoleTrack) {
        const auto sectionId = model.section.id;
        const auto beforeTracks = std::count_if(model.project.tracks.begin(), model.project.tracks.end(), [&](const auto& track) {
            return track.sectionId == sectionId;
        });
        addLeadRoleTrackToSelection(model);
        const auto afterTracks = std::count_if(model.project.tracks.begin(), model.project.tracks.end(), [&](const auto& track) {
            return track.sectionId == sectionId;
        });
        if (afterTracks != beforeTracks + 1
                || model.section.id != sectionId
                || model.track.sectionId != sectionId
                || model.track.role != "lead"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("add role track smoke did not create and select a valid lead track");
        }
    }
    if (options.smokeTrackControls) {
        addLeadRoleTrackToSelection(model);
        if (model.track.role != "lead") {
            throw std::runtime_error("track controls smoke did not select the added lead track");
        }
        const auto controlledTrackId = model.track.id;
        recordSimulatedNextGridNote(model);
        const juce::Rectangle<int> smokeRow(20, 20, 180, 38);
        if (trackControlFlagForPoint(smokeRow, {32, 30}) != TrackControlFlag::Mute
                || trackControlFlagForPoint(smokeRow, {46, 30}) != TrackControlFlag::Solo
                || trackControlFlagForPoint(smokeRow, {60, 30}) != TrackControlFlag::RecordArm
                || trackControlFlagForPoint(smokeRow, {100, 30}) != TrackControlFlag::None) {
            throw std::runtime_error("track controls smoke did not map row flag hit targets");
        }
        const auto allScheduled = musicgraph::scheduledNotesForLoopWindow(
            model.project,
            model.section.id,
            model.section.loop.startBeat,
            model.section.loop.endBeat);
        toggleTrackControl(model, controlledTrackId, TrackControlFlag::Mute);
        const auto mutedScheduled = musicgraph::scheduledNotesForLoopWindow(
            model.project,
            model.section.id,
            model.section.loop.startBeat,
            model.section.loop.endBeat);
        const auto selectedTrackScheduled = [&](const std::vector<musicgraph::ScheduledNote>& notes) {
            return std::any_of(notes.begin(), notes.end(), [&](const auto& note) { return note.trackId == controlledTrackId; });
        };
        if (!model.track.muted
                || allScheduled.size() <= mutedScheduled.size()
                || !selectedTrackScheduled(allScheduled)
                || selectedTrackScheduled(mutedScheduled)) {
            throw std::runtime_error("track controls smoke did not mute the selected track in section playback");
        }
        toggleTrackControl(model, controlledTrackId, TrackControlFlag::Mute);
        toggleTrackControl(model, controlledTrackId, TrackControlFlag::Solo);
        toggleTrackControl(model, controlledTrackId, TrackControlFlag::RecordArm);
        const auto soloLead = renderSelectedSectionLoopPreview(model);
        if (model.track.muted
                || !model.track.soloed
                || model.track.recordArmed
                || soloLead.renderedTracks != 1
                || soloLead.renderedNotes <= 0
                || soloLead.peak <= 0.0f
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "set_track_record_arm") {
            throw std::runtime_error("track controls smoke did not persist solo/record-arm state into section playback");
        }
        const auto beforeDisarmedRecordNotes = model.committedNotes.size();
        const auto beforeDisarmedRecordRawEvents = model.project.rawPerformanceEvents.size();
        bool rejectedDisarmedSimulatedRecord = false;
        try {
            (void)recordSimulatedNextGridNote(model);
        } catch (const std::runtime_error&) {
            rejectedDisarmedSimulatedRecord = true;
        }
        AppMidiQueue queue;
        AppMidiQueue monitorQueue;
        AppMidiInputCallback callback(queue, monitorQueue);
        musicgraph::engine::MidiRawNoteCommitter committer;
        callback.injectTestNotePair();
        const auto disarmedDrain = drainMidiInputQueue(model, queue, committer);
        if (!rejectedDisarmedSimulatedRecord
                || disarmedDrain.consumedEvents != 2
                || disarmedDrain.committedNotes != 0
                || disarmedDrain.capturedRawEvents != 0
                || model.committedNotes.size() != beforeDisarmedRecordNotes
                || model.project.rawPerformanceEvents.size() != beforeDisarmedRecordRawEvents) {
            throw std::runtime_error("track controls smoke did not gate recording on record-arm state");
        }
    }
    if (options.smokeDuplicateSectionVariation) {
        const auto beforeSections = model.project.sections.size();
        const auto beforeTracks = model.project.tracks.size();
        const auto beforeNotes = model.inspection.noteCount;
        const auto beforeVariationEdges = model.inspection.variationEdgeCount;
        const auto variation = duplicateActiveSectionAsVariation(model);
        const auto hasVariationFamilyEdge = std::any_of(model.project.relationships.begin(), model.project.relationships.end(),
            [&](const musicgraph::RelationshipEdge& edge) {
                return edge.type == musicgraph::EdgeType::BelongsToFamily
                    && edge.sourceKind == musicgraph::EndpointKind::Section
                    && edge.sourceId == variation.id
                    && edge.targetKind == musicgraph::EndpointKind::SectionFamily;
            });
        if (model.project.sections.size() != beforeSections + 1
                || model.project.tracks.size() <= beforeTracks
                || model.inspection.noteCount <= beforeNotes
                || !hasVariationFamilyEdge
                || model.inspection.variationEdgeCount <= beforeVariationEdges
                || model.section.id != variation.id
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "duplicate_section_variation"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("duplicate section variation smoke did not create a validated section variation graph");
        }
    }
    if (options.smokeUpdateLoop) {
        const auto sectionId = model.section.id;
        const double startBeat = model.section.loop.startBeat;
        shortenSelectedLoop(model);
        if (model.section.id != sectionId
                || std::abs(model.section.loop.startBeat - startBeat) > musicgraph::kBeatEpsilon
                || std::abs(model.section.loop.endBeat - (startBeat + 2.0)) > musicgraph::kBeatEpsilon
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_section_loop"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("update loop smoke did not set a valid two-beat loop");
        }
    }
    if (options.smokeUpdateTempo) {
        const auto beforeTempo = currentProjectTempoBpm(model.project);
        const auto updatedTempo = cycleProjectTempo(model);
        if (std::abs(updatedTempo - beforeTempo) <= musicgraph::kBeatEpsilon
                || std::abs(currentProjectTempoBpm(model.project) - updatedTempo) > musicgraph::kBeatEpsilon
                || model.project.tempoMap.empty()
                || std::abs(model.project.tempoMap.front().beat) > musicgraph::kBeatEpsilon
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "update_project_tempo"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("update tempo smoke did not set a valid project tempo-map entry");
        }
    }
    if (options.smokeUpdateGrid) {
        const auto beforeGridSize = model.gridSize;
        const auto updatedGridSize = cycleQuantizeGrid(model);
        const auto beforeNotes = model.committedNotes.size();
        const auto note = recordSimulatedNextGridNote(model);
        if (std::abs(updatedGridSize - beforeGridSize) <= musicgraph::kBeatEpsilon
                || std::abs(model.gridSize - updatedGridSize) > musicgraph::kBeatEpsilon
                || std::abs(note.startBeat - 1.125) > musicgraph::kBeatEpsilon
                || model.committedNotes.size() != beforeNotes + 1
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "record_quantized_midi_note"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("update grid smoke did not apply the selected quantize grid to recording");
        }
    }
    if (options.smokeMetronome) {
        if (model.metronomeEnabled) {
            throw std::runtime_error("metronome smoke expects the transport click to start disabled");
        }
        model.metronomeEnabled = true;
        const auto preview = renderSelectedSectionLoopPreview(model);
        const auto callback = exerciseSnapshotLoopAudioSource(model, 1024, true);
        if (!model.metronomeEnabled
                || preview.metronomeClicks <= 0
                || preview.peak <= 0.0f
                || callback.completedLoops < 2
                || callback.peak <= 0.0f) {
            throw std::runtime_error("metronome smoke did not render audible loop clicks");
        }
        model.metronomeEnabled = false;
    }
    if (options.smokePlayhead) {
        const juce::Rectangle<int> roll(10, 20, 400, 160);
        const double beatSpan = std::max(1.0, model.section.loop.endBeat - model.section.loop.startBeat);
        const auto [loopStartX, loopEndX] = pianoRollLoopBoundaryXs(roll, model.section, beatSpan);
        startSelectedLoopTransport(model);
        const float initialPlayheadX = pianoRollPlayheadX(roll, model, beatSpan);
        const double bpm = currentProjectTempoBpm(model.project);
        const double loopLength = model.section.loop.endBeat - model.section.loop.startBeat;
        const auto advance = advanceActiveLoopTransportForSeconds(model, ((loopLength + 0.25) * 60.0) / std::max(1.0, bpm));
        const float advancedPlayheadX = pianoRollPlayheadX(roll, model, beatSpan);
        if (std::abs(loopStartX - static_cast<float>(roll.getX())) > 0.5f
                || loopEndX <= loopStartX
                || std::abs(initialPlayheadX - loopStartX) > 0.5f
                || !advance.wrapped
                || model.activeLoopTransport->cursorBeat <= model.section.loop.startBeat + musicgraph::kBeatEpsilon
                || advancedPlayheadX <= loopStartX
                || advancedPlayheadX >= loopEndX) {
            throw std::runtime_error("playhead smoke did not advance and wrap inside visible loop boundaries");
        }
        stopSelectedLoopTransport(model);
    }
    if (options.smokeSelectAudioOutput) {
        juce::AudioDeviceManager manager;
        const auto error = manager.initialiseWithDefaultDevices(0, 2);
        if (error.isNotEmpty()) {
            throw std::runtime_error("failed to initialise JUCE audio output for selection smoke: " + error.toStdString());
        }
        const auto choices = audioOutputDeviceChoices(manager);
        if (choices.empty()) {
            throw std::runtime_error("audio output selection smoke found no output devices");
        }
        const auto selected = selectNextAudioOutputDevice(manager);
        if (selected.typeName.isEmpty() || selected.deviceName.isEmpty()) {
            throw std::runtime_error("audio output selection smoke did not leave a selected output device");
        }
        if (choices.size() > 1) {
            const auto second = selectNextAudioOutputDevice(manager);
            if (second.label() == selected.label()) {
                throw std::runtime_error("audio output selection smoke did not advance between multiple choices");
            }
        }
    }
    if (options.smokeExportMidi) {
        const auto midi = exportProjectMidi(model, options.midiOutputPath);
        const auto persisted = readTextFile(options.midiOutputPath);
        if (midi.size() < 14
                || persisted.size() != midi.size()
                || persisted.find("MThd") != 0
                || persisted.find("MTrk") == std::string::npos) {
            throw std::runtime_error("MIDI export smoke did not write a Standard MIDI file");
        }
    }
    if (options.smokeUndoRedo) {
        if (model.committedNotes.empty()) {
            throw std::runtime_error("undo/redo smoke requires committed notes");
        }
        musicgraph::ProjectHistory history;
        const auto sectionId = model.section.id;
        const auto trackId = model.track.id;
        const auto noteId = model.committedNotes.front().id;
        const int beforePitch = model.committedNotes.front().pitch;
        musicgraph::captureUndoState(history, model.project);
        transposeFirstCommittedNote(model, 7);
        if (model.committedNotes.front().pitch != beforePitch + 7) {
            throw std::runtime_error("undo/redo smoke did not apply the test mutation");
        }
        if (!musicgraph::undoProjectState(model.project, history)) {
            throw std::runtime_error("undo/redo smoke could not undo");
        }
        refreshSelectionAfterHistoryChange(model, sectionId, trackId);
        const auto undone = std::find_if(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
            return note.id == noteId;
        });
        if (undone == model.committedNotes.end() || undone->pitch != beforePitch) {
            throw std::runtime_error("undo/redo smoke did not restore the original note pitch");
        }
        if (!musicgraph::redoProjectState(model.project, history)) {
            throw std::runtime_error("undo/redo smoke could not redo");
        }
        refreshSelectionAfterHistoryChange(model, sectionId, trackId);
        const auto redone = std::find_if(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
            return note.id == noteId;
        });
        if (redone == model.committedNotes.end() || redone->pitch != beforePitch + 7) {
            throw std::runtime_error("undo/redo smoke did not restore the redone note pitch");
        }
    }
    if (options.smokeRecordNote) {
        const auto beforeNotes = model.committedNotes.size();
        const auto beforeRawEvents = model.project.rawPerformanceEvents.size();
        const auto note = recordSimulatedNextGridNote(model);
        const auto recorded = std::find_if(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& candidate) {
            return candidate.id == note.id;
        });
        if (recorded == model.committedNotes.end()
                || model.committedNotes.size() != beforeNotes + 1
                || model.project.rawPerformanceEvents.size() != beforeRawEvents + 2
                || recorded->source != "recorded"
                || recorded->rawPerformanceEventIds.size() != 2
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "record_quantized_midi_note"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("record note smoke did not commit a next-grid recorded note with raw provenance");
        }
    }
    if (options.smokeSelectMidiInput) {
        validateMidiInputSelectionPolicyForSmoke();
    }
    if (options.smokeSaveLoadProject) {
        if (model.committedNotes.empty()) {
            throw std::runtime_error("project save/load smoke requires committed notes");
        }
        const auto sectionId = model.section.id;
        const auto trackId = model.track.id;
        const auto noteId = model.committedNotes.front().id;
        const int beforePitch = model.committedNotes.front().pitch;
        saveProjectStateForSelection(model, options.projectStatePath);
        transposeFirstCommittedNote(model, 7);
        loadProjectStateForSelection(model, options.projectStatePath, sectionId, trackId);
        const auto persisted = readTextFile(options.projectStatePath);
        const auto restored = std::find_if(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
            return note.id == noteId;
        });
        if (persisted.find("musicgraph-project-state/v5") != 0
                || model.section.id != sectionId
                || model.track.id != trackId
                || restored == model.committedNotes.end()
                || restored->pitch != beforePitch) {
            throw std::runtime_error("project save/load smoke did not restore the selected project state");
        }
    }
    if (options.smokeMidiInputBridge) {
        AppMidiQueue queue;
        AppMidiQueue monitorQueue;
        AppMidiInputCallback callback(queue, monitorQueue);
        musicgraph::engine::MidiRawNoteCommitter committer;
        const auto beforeNotes = model.committedNotes.size();
        const auto beforeRawEvents = model.project.rawPerformanceEvents.size();
        callback.injectTestNotePair();
        const auto drain = drainMidiInputQueue(model, queue, committer);
        if (callback.messageCount() != 2
                || callback.noteOnCount() != 1
                || callback.droppedPushCount() != 0
                || drain.consumedEvents != 2
                || drain.capturedRawEvents != 2
                || drain.committedNotes != 1
                || model.committedNotes.size() != beforeNotes + 1
                || model.project.rawPerformanceEvents.size() != beforeRawEvents + 2
                || !model.validationIssues.empty()) {
            throw std::runtime_error("MIDI input bridge smoke did not enqueue and drain a note pair into the active track");
        }
    }
    if (options.smokeMidiMonitor) {
        AppMidiQueue captureQueue;
        AppMidiQueue monitorQueue;
        AppMidiInputCallback callback(captureQueue, monitorQueue);
        callback.injectTestNotePair();
        const auto drain = drainMidiMonitorQueue(model, monitorQueue);
        if (callback.messageCount() != 2
                || callback.noteOnCount() != 1
                || callback.monitorDroppedPushCount() != 0
                || drain.consumedEvents != 2
                || drain.scheduledMonitorNotes != 1
                || drain.monitorNotes.empty()
                || std::abs(drain.monitorNotes.front().scheduledBeat - 1.25) > musicgraph::kBeatEpsilon
                || std::abs(drain.monitorNotes.front().triggerOffsetBeats - 0.24) > musicgraph::kBeatEpsilon) {
            throw std::runtime_error("MIDI monitor smoke did not schedule the injected note-on at the next grid");
        }
        const auto preview = renderMonitorPreview(model, drain.monitorNotes.front(), options.pluginPath);
        if (preview.renderedNotes != 1
                || preview.peak <= 0.0f
                || !previewDurationAtLeast(preview, 0.25)) {
            throw std::runtime_error("MIDI monitor smoke did not render a delayed instrument monitor preview");
        }
    }
    if (options.smokeLoopTransportOverdub) {
        AppMidiQueue queue;
        AppMidiQueue monitorQueue;
        AppMidiInputCallback callback(queue, monitorQueue);
        musicgraph::engine::MidiRawNoteCommitter committer;
        const auto beforeNotes = model.committedNotes.size();
        startSelectedLoopTransport(model);
        if (!model.activeLoopTransport.has_value()) {
            throw std::runtime_error("loop transport overdub smoke did not start active transport");
        }
        model.activeLoopTransport->cursorBeat = 3.5;
        model.activeLoopTransport->absoluteBeat = 3.5;

        auto noteOn = juce::MidiMessage::noteOn(1, 40, static_cast<juce::uint8>(92));
        noteOn.setTimeStamp(3.70);
        callback.handleIncomingMidiMessage(nullptr, noteOn);
        auto noteOff = juce::MidiMessage::noteOff(1, 40);
        noteOff.setTimeStamp(4.35);
        callback.handleIncomingMidiMessage(nullptr, noteOff);

        const auto drain = drainMidiInputQueue(model, queue, committer);
        if (drain.consumedEvents != 2
                || drain.capturedRawEvents != 2
                || drain.committedNotes != 1
                || model.committedNotes.size() < beforeNotes + 2
                || model.project.rawPerformanceEvents.size() < 2
                || std::abs(model.project.rawPerformanceEvents[model.project.rawPerformanceEvents.size() - 2].beat - 3.70) > musicgraph::kBeatEpsilon
                || std::abs(model.project.rawPerformanceEvents.back().beat - 4.35) > musicgraph::kBeatEpsilon
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "record_quantized_midi_note"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("loop transport overdub smoke did not record a cross-wrap note through active transport");
        }
        const auto hasWrappedSegment = std::any_of(model.committedNotes.begin(), model.committedNotes.end(), [](const auto& note) {
            return std::abs(note.startBeat - 0.0) <= musicgraph::kBeatEpsilon;
        });
        if (!hasWrappedSegment) {
            throw std::runtime_error("loop transport overdub smoke did not create wrapped loop segment");
        }
        const auto snapshot = musicgraph::engine::createLoopPlaybackSnapshot(model.project, model.section.id);
        const bool snapshotContainsCommittedNote = std::any_of(snapshot.notes.begin(), snapshot.notes.end(), [&](const auto& note) {
            return std::find(drain.committedNoteIds.begin(), drain.committedNoteIds.end(), note.note.noteId) != drain.committedNoteIds.end();
        });
        if (!snapshotContainsCommittedNote) {
            throw std::runtime_error("loop transport overdub smoke did not refresh committed notes into the playback snapshot");
        }
        const auto playback = exerciseSnapshotLoopAudioSource(model, 512);
        if (playback.completedLoops < 2 || playback.samples <= 0 || playback.peak <= 0.0f) {
            throw std::runtime_error("loop transport overdub smoke did not render the refreshed playback snapshot");
        }
        stopSelectedLoopTransport(model);
    }
    if (options.smokeLoadCatalog) {
        loadCatalogForModel(model, options.catalogPath);
        if (!model.catalogLoaded
                || model.catalog.summary.songs <= 0
                || model.catalog.summary.sections <= 0
                || model.catalog.summary.patterns <= 0
                || model.catalog.songs.empty()) {
            throw std::runtime_error("catalog smoke did not load old-corpus song/section/pattern evidence");
        }
    }
    if (options.smokeLoadInstrumentCatalog) {
        loadInstrumentCatalogForModel(model, options.instrumentCatalogPath);
        if (!model.instrumentCatalogLoaded
                || model.instrumentCatalog.summary.total <= 0
                || model.instrumentCatalog.summary.vst3 <= 0
                || model.instrumentCatalog.summary.sf2 <= 0
                || model.instrumentCatalog.instruments.empty()) {
            throw std::runtime_error("instrument catalog smoke did not load VST3/SF2 inventory metadata");
        }
    }
    if (options.smokeAssignInstrument) {
        if (!model.instrumentCatalogLoaded) {
            loadInstrumentCatalogForModel(model, options.instrumentCatalogPath);
        }
        const auto beforeSlot = model.track.instrumentSlotId;
        assignNextInstrumentToSelection(model);
        if (model.track.instrumentSlotId == beforeSlot
                || model.track.instrumentSlotId.empty()
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "assign_track_instrument"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("instrument assignment smoke did not assign the selected track to catalog inventory");
        }
    }
    if (options.smokeAssignSf2Instrument) {
        if (!model.instrumentCatalogLoaded) {
            loadInstrumentCatalogForModel(model, options.instrumentCatalogPath);
        }
        assignFirstAvailableSf2InstrumentToSelection(model);
        if (!isSf2Slot(model.track.instrumentSlotId)
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "assign_track_instrument"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("SF2 assignment smoke did not assign the selected track to an available SoundFont");
        }
    }
    if (options.smokeAssignVst3Instrument) {
        if (!model.instrumentCatalogLoaded) {
            loadInstrumentCatalogForModel(model, options.instrumentCatalogPath);
        }
        assignFirstAvailableVst3InstrumentToSelection(model);
        if (!isVst3Slot(model.track.instrumentSlotId)
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "assign_track_instrument"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("VST3 assignment smoke did not assign the selected track to an available plugin");
        }
    }
    if (options.smokeVst3CatalogMidiMonitor) {
        if (!model.instrumentCatalogLoaded) {
            loadInstrumentCatalogForModel(model, options.instrumentCatalogPath);
        }
        if (!isVst3Slot(model.track.instrumentSlotId)) {
            assignFirstAvailableVst3InstrumentToSelection(model);
        }
        AppMidiQueue captureQueue;
        AppMidiQueue monitorQueue;
        AppMidiInputCallback callback(captureQueue, monitorQueue);
        callback.injectTestNotePair();
        const auto drain = drainMidiMonitorQueue(model, monitorQueue);
        if (callback.messageCount() != 2
                || callback.noteOnCount() != 1
                || callback.monitorDroppedPushCount() != 0
                || drain.consumedEvents != 2
                || drain.scheduledMonitorNotes != 1
                || drain.monitorNotes.empty()
                || !isVst3Slot(model.track.instrumentSlotId)) {
            throw std::runtime_error("VST3 catalog MIDI monitor smoke did not schedule one monitor note for the assigned plugin");
        }
        const auto preview = renderMonitorPreview(model, drain.monitorNotes.front());
        if (preview.renderedNotes != 1
                || preview.peak <= 0.0f
                || !previewDurationAtLeast(preview, 0.25)) {
            throw std::runtime_error("VST3 catalog MIDI monitor smoke did not render a delayed plugin monitor preview");
        }
    }
    if (options.smokeCreateTakeLane) {
        const auto* beforeClip = clipForSelection(model.project, model);
        if (beforeClip == nullptr) {
            throw std::runtime_error("take lane smoke requires a selected clip");
        }
        const auto beforeTakeLanes = beforeClip->takeLanes.size();
        const auto takeLane = createTakeLaneForSelection(model);
        const auto* afterClip = clipForSelection(model.project, model);
        if (afterClip == nullptr
                || afterClip->takeLanes.size() != beforeTakeLanes + 1
                || afterClip->takeLanes.back().id != takeLane.id
                || !afterClip->takeLanes.back().active
                || afterClip->takeLanes.back().notes.empty()
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "create_take_lane"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("take lane smoke did not create an active take lane from the selected clip");
        }
    }
    if (options.smokePromoteClip) {
        const auto beforePatterns = model.project.canonicalPatterns.size();
        const auto beforeInstances = model.project.patternInstances.size();
        const auto instance = promoteSelectionClipToPattern(model);
        if (model.project.canonicalPatterns.size() != beforePatterns + 1
                || model.project.patternInstances.size() != beforeInstances + 1
                || model.project.patternInstances.back().id != instance.id
                || model.inspection.currentTrackPatternInstanceCount <= 0
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "promote_clip_to_canonical_pattern"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("promote clip smoke did not create canonical pattern and instance graph material");
        }
    }
    if (options.smokeGraphStructurePanel) {
        if (model.inspection.currentTrackPatternInstanceCount <= 0) {
            promoteSelectionClipToPattern(model);
        }
        const auto lines = currentStructurePanelLines(model);
        auto hasLine = [&](const std::string& fragment) {
            return std::any_of(lines.begin(), lines.end(), [&](const auto& line) {
                return line.find(fragment) != std::string::npos;
            });
        };
        if (!hasLine("complete_song ")
                || !hasLine("section ")
                || !hasLine(model.section.purpose)
                || !hasLine("skeleton ")
                || !hasLine("track " + model.track.role)
                || !hasLine("clip ")
                || !hasLine("notes ")
                || !hasLine("note ")
                || !hasLine("pattern_instance ")
                || !hasLine("canonical ")
                || !hasLine("counts sections ")) {
            throw std::runtime_error("graph structure panel smoke did not expose the ordered current-section graph tree");
        }
    }
    if (options.smokeAcceptProposal) {
        const auto before = model.committedNotes.size();
        const auto proposalCount = model.proposalNotes.size();
        const bool proposalNotesHadContextDigest = std::any_of(
            model.proposalNotes.begin(),
            model.proposalNotes.end(),
            [](const auto& note) {
                return noteHasProvenancePrefix(note, kProposalContextDigestProvenancePrefix);
            });
        if (options.smokeExportAcceptedProposalMidi) {
            midiNoteOnsBeforeAcceptedProposalExport = countMidiNoteOnEvents(musicgraph::exportProjectToMidiFile(model.project));
        }
        std::vector<std::string> beforeNoteIds;
        beforeNoteIds.reserve(model.committedNotes.size());
        for (const auto& note : model.committedNotes) {
            beforeNoteIds.push_back(note.id);
        }
        acceptActiveProposal(model);
        std::vector<std::string> acceptedNoteIds;
        for (const auto& note : model.committedNotes) {
            if (std::find(beforeNoteIds.begin(), beforeNoteIds.end(), note.id) == beforeNoteIds.end()) {
                acceptedNoteIds.push_back(note.id);
            }
        }
        const auto snapshot = musicgraph::engine::createLoopPlaybackSnapshot(model.project, model.section.id);
        const bool snapshotContainsAcceptedNotes = std::all_of(acceptedNoteIds.begin(), acceptedNoteIds.end(), [&](const auto& noteId) {
            return std::any_of(snapshot.notes.begin(), snapshot.notes.end(), [&](const auto& snapshotNote) {
                return snapshotNote.note.noteId == noteId;
            });
        });
        const bool acceptedNotesHaveContextDigest = !proposalNotesHadContextDigest
            || std::all_of(acceptedNoteIds.begin(), acceptedNoteIds.end(), [&](const auto& noteId) {
                return std::any_of(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
                    return note.id == noteId
                        && noteHasProvenancePrefix(note, kProposalContextDigestProvenancePrefix);
                });
            });
        const bool acceptedBuiltinNotes = std::any_of(snapshot.notes.begin(), snapshot.notes.end(), [&](const auto& snapshotNote) {
            return isBuiltinPreviewSlot(snapshotNote.instrumentSlotId)
                && std::find(acceptedNoteIds.begin(), acceptedNoteIds.end(), snapshotNote.note.noteId) != acceptedNoteIds.end();
        });
        std::optional<PreviewCallbackResult> playback;
        if (acceptedBuiltinNotes) {
            playback = exerciseSnapshotLoopAudioSource(model, 512);
        }
        if (!model.proposalNotes.empty()
                || model.committedNotes.size() < before + proposalCount
                || model.inspection.proposalProvenanceEdgeCount <= 0
                || acceptedNoteIds.empty()
                || !snapshotContainsAcceptedNotes
                || !acceptedNotesHaveContextDigest
                || (playback.has_value() && (playback->completedLoops < 2 || playback->samples <= 0 || playback->peak <= 0.0f))) {
            throw std::runtime_error("accept proposal smoke did not commit proposal notes with provenance");
        }
    }
    if (options.smokeSaveLoadAcceptedProposal) {
        if (!model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::Accepted
                || !model.proposalNotes.empty()
                || model.inspection.proposalProvenanceEdgeCount <= 0) {
            throw std::runtime_error("save/load accepted proposal smoke requires an accepted proposal with provenance");
        }

        const auto proposalId = model.proposal->id;
        const auto sectionId = model.section.id;
        const auto trackId = model.track.id;
        const auto beforeProvenanceEdges = model.inspection.proposalProvenanceEdgeCount;
        std::vector<std::string> acceptedNoteIds;
        for (const auto& note : model.committedNotes) {
            if (noteHasProvenance(note, proposalId)) {
                acceptedNoteIds.push_back(note.id);
            }
        }
        const bool acceptedNotesHadContextDigest = std::any_of(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
            return std::find(acceptedNoteIds.begin(), acceptedNoteIds.end(), note.id) != acceptedNoteIds.end()
                && noteHasProvenancePrefix(note, kProposalContextDigestProvenancePrefix);
        });
        if (acceptedNoteIds.empty()) {
            throw std::runtime_error("save/load accepted proposal smoke found no accepted proposal notes");
        }

        saveProjectStateForSelection(model, options.projectStatePath);
        transposeFirstCommittedNote(model, 7);
        loadProjectStateForSelection(model, options.projectStatePath, sectionId, trackId);

        const auto persisted = readTextFile(options.projectStatePath);
        const bool persistedAllAcceptedNotes = std::all_of(acceptedNoteIds.begin(), acceptedNoteIds.end(), [&](const auto& noteId) {
            return std::any_of(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
                return note.id == noteId
                    && noteHasProvenance(note, proposalId);
            });
        });
        const bool persistedContextDigestProvenance = !acceptedNotesHadContextDigest
            || std::all_of(acceptedNoteIds.begin(), acceptedNoteIds.end(), [&](const auto& noteId) {
                return std::any_of(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
                    return note.id == noteId
                        && noteHasProvenancePrefix(note, kProposalContextDigestProvenancePrefix);
                });
            });
        if (persisted.find("musicgraph-project-state/v5") != 0
                || model.section.id != sectionId
                || model.track.id != trackId
                || !persistedAllAcceptedNotes
                || !persistedContextDigestProvenance
                || model.inspection.proposalProvenanceEdgeCount < beforeProvenanceEdges
                || !model.proposalNotes.empty()
                || !model.validationIssues.empty()) {
            throw std::runtime_error("save/load accepted proposal smoke did not preserve accepted proposal material");
        }
    }
    if (options.smokeExportAcceptedProposalMidi) {
        if (!midiNoteOnsBeforeAcceptedProposalExport.has_value()
                || !model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::Accepted
                || !model.proposalNotes.empty()
                || model.inspection.proposalProvenanceEdgeCount <= 0) {
            throw std::runtime_error("accepted proposal MIDI export smoke requires an accepted proposal with provenance");
        }

        const auto proposalId = model.proposal->id;
        std::vector<std::string> acceptedNoteIds;
        for (const auto& note : model.committedNotes) {
            if (std::find(note.provenanceIds.begin(), note.provenanceIds.end(), proposalId) != note.provenanceIds.end()) {
                acceptedNoteIds.push_back(note.id);
            }
        }
        const auto midi = exportProjectMidi(model, options.midiOutputPath);
        const auto persisted = readTextFile(options.midiOutputPath);
        const auto afterNoteOns = countMidiNoteOnEvents(midi);
        if (acceptedNoteIds.empty()
                || midi.size() < 14
                || persisted.size() != midi.size()
                || persisted.find("MThd") != 0
                || persisted.find("MTrk") == std::string::npos
                || afterNoteOns != *midiNoteOnsBeforeAcceptedProposalExport + acceptedNoteIds.size()) {
            throw std::runtime_error("accepted proposal MIDI export smoke did not export accepted notes as committed MIDI events");
        }
    }
    if (options.smokeRejectProposal) {
        if (!model.proposal.has_value()) {
            throw std::runtime_error("reject proposal smoke requires a loaded proposal");
        }
        const auto proposalId = model.proposal->id;
        const auto sectionId = model.section.id;
        const auto trackId = model.track.id;
        rejectActiveProposal(model);
        const auto rejectedInMemory = std::find_if(model.project.proposals.begin(), model.project.proposals.end(), [&](const auto& proposal) {
            return proposal.id == proposalId;
        });
        if (model.proposal.has_value()
                || !model.proposalNotes.empty()
                || rejectedInMemory == model.project.proposals.end()
                || rejectedInMemory->status != musicgraph::ProposalStatus::Rejected) {
            throw std::runtime_error("reject proposal smoke did not hide rejected notes while preserving proposal history");
        }
        saveProjectStateForSelection(model, options.projectStatePath);
        addAuthoredSection(model);
        loadProjectStateForSelection(model, options.projectStatePath, sectionId, trackId);
        const auto rejectedAfterLoad = std::find_if(model.project.proposals.begin(), model.project.proposals.end(), [&](const auto& proposal) {
            return proposal.id == proposalId;
        });
        if (model.proposal.has_value()
                || !model.proposalNotes.empty()
                || rejectedAfterLoad == model.project.proposals.end()
                || rejectedAfterLoad->status != musicgraph::ProposalStatus::Rejected) {
            throw std::runtime_error("reject proposal smoke did not preserve rejected proposal history across save/load");
        }
    }
    if (options.smokeEditFirstProposalNote) {
        if (model.proposalNotes.empty()) {
            throw std::runtime_error("edit proposal smoke requires pending proposal notes");
        }
        const int beforePitch = model.proposalNotes.front().pitch;
        editActiveProposalNote(model, 0, 1, 0.25, 0.25);
        if (model.proposalNotes.empty()
                || model.proposalNotes.front().pitch != beforePitch + 1
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "replace_proposal_notes") {
            throw std::runtime_error("edit proposal smoke did not update pending proposal notes");
        }
    }
    if (options.smokePartialAcceptFirstProposalNote) {
        if (model.proposalNotes.empty()) {
            throw std::runtime_error("partial accept proposal smoke requires pending proposal notes");
        }
        const auto before = model.committedNotes.size();
        const bool selectedProposalNoteHadContextDigest =
            noteHasProvenancePrefix(model.proposalNotes.front(), kProposalContextDigestProvenancePrefix);
        std::vector<std::string> beforeNoteIds;
        beforeNoteIds.reserve(model.committedNotes.size());
        for (const auto& note : model.committedNotes) {
            beforeNoteIds.push_back(note.id);
        }
        partialAcceptActiveProposalNote(model, 0);
        std::vector<std::string> acceptedNoteIds;
        for (const auto& note : model.committedNotes) {
            if (std::find(beforeNoteIds.begin(), beforeNoteIds.end(), note.id) == beforeNoteIds.end()) {
                acceptedNoteIds.push_back(note.id);
            }
        }
        const auto snapshot = musicgraph::engine::createLoopPlaybackSnapshot(model.project, model.section.id);
        const bool snapshotContainsAcceptedNotes = std::all_of(acceptedNoteIds.begin(), acceptedNoteIds.end(), [&](const auto& noteId) {
            return std::any_of(snapshot.notes.begin(), snapshot.notes.end(), [&](const auto& snapshotNote) {
                return snapshotNote.note.noteId == noteId;
            });
        });
        const bool acceptedNoteHasContextDigest = !selectedProposalNoteHadContextDigest
            || std::any_of(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
                return std::find(acceptedNoteIds.begin(), acceptedNoteIds.end(), note.id) != acceptedNoteIds.end()
                    && noteHasProvenancePrefix(note, kProposalContextDigestProvenancePrefix);
            });
        const bool acceptedBuiltinNotes = std::any_of(snapshot.notes.begin(), snapshot.notes.end(), [&](const auto& snapshotNote) {
            return isBuiltinPreviewSlot(snapshotNote.instrumentSlotId)
                && std::find(acceptedNoteIds.begin(), acceptedNoteIds.end(), snapshotNote.note.noteId) != acceptedNoteIds.end();
        });
        std::optional<PreviewCallbackResult> playback;
        if (acceptedBuiltinNotes) {
            playback = exerciseSnapshotLoopAudioSource(model, 512);
        }
        if (!model.proposalNotes.empty()
                || model.committedNotes.size() != before + 1
                || !model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::PartiallyAccepted
                || model.inspection.proposalProvenanceEdgeCount <= 0
                || acceptedNoteIds.size() != 1
                || !snapshotContainsAcceptedNotes
                || !acceptedNoteHasContextDigest
                || (playback.has_value() && (playback->completedLoops < 2 || playback->samples <= 0 || playback->peak <= 0.0f))) {
            throw std::runtime_error("partial accept proposal smoke did not commit the selected proposal note");
        }
    }
    if (options.smokeAuditionProposalPreview) {
        if (model.proposalNotes.empty()) {
            throw std::runtime_error("proposal audition smoke requires pending proposal notes");
        }
        applySlowPreviewTempoMap(model);
        const auto beforeCommittedNotes = model.committedNotes.size();
        const auto beforeProposalNotes = model.proposalNotes.size();
        const auto preview = auditionActiveProposalPreview(model, options.pluginPath);
        const auto callback = exercisePreviewAudioSource(preview);
        if (!model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::Auditioned
                || model.committedNotes.size() != beforeCommittedNotes
                || model.proposalNotes.size() != beforeProposalNotes
                || preview.renderedNotes != static_cast<int>(beforeProposalNotes)
                || preview.samples <= 0
                || !previewDurationAtLeast(preview, 4.0)
                || preview.peak <= 0.0f
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("proposal audition smoke did not audition pending notes without committing them");
        }
    }
    if (options.smokeSoloAuditionFirstProposalNote) {
        if (model.proposalNotes.empty()) {
            throw std::runtime_error("proposal solo audition smoke requires pending proposal notes");
        }
        applySlowPreviewTempoMap(model);
        const auto beforeCommittedNotes = model.committedNotes.size();
        const auto beforeProposalNotes = model.proposalNotes.size();
        const auto preview = auditionSelectedProposalNotePreview(model, 0, options.pluginPath);
        const auto callback = exercisePreviewAudioSource(preview);
        if (!model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::Auditioned
                || model.committedNotes.size() != beforeCommittedNotes
                || model.proposalNotes.size() != beforeProposalNotes
                || preview.renderedNotes != 1
                || preview.samples <= 0
                || !previewDurationAtLeast(preview, 4.0)
                || preview.peak <= 0.0f
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("proposal solo audition smoke did not audition exactly one pending note without committing it");
        }
    }
    if (options.smokeMuteFirstProposalNote) {
        if (model.proposalNotes.size() < 2) {
            throw std::runtime_error("proposal mute smoke requires at least two pending proposal notes");
        }
        applySlowPreviewTempoMap(model);
        const auto beforeCommittedNotes = model.committedNotes.size();
        const auto beforeProposalNotes = model.proposalNotes.size();
        toggleProposalNoteMuted(model, 0);
        const auto preview = auditionActiveProposalPreview(model, options.pluginPath);
        const auto callback = exercisePreviewAudioSource(preview);
        if (!model.proposal.has_value()
                || model.proposal->status != musicgraph::ProposalStatus::Auditioned
                || model.committedNotes.size() != beforeCommittedNotes
                || model.proposalNotes.size() != beforeProposalNotes
                || !proposalNoteIsMuted(model, 0)
                || preview.renderedNotes != static_cast<int>(beforeProposalNotes - 1)
                || preview.samples <= 0
                || !previewDurationAtLeast(preview, 4.0)
                || preview.peak <= 0.0f
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("proposal mute smoke did not suppress the selected pending note during audition");
        }
    }
    if (options.smokeTransposeFirstNote) {
        const int beforePitch = model.committedNotes.empty() ? -1 : model.committedNotes.front().pitch;
        transposeFirstCommittedNote(model, options.transposeSemitones);
        if (model.committedNotes.empty()
                || model.committedNotes.front().pitch != beforePitch + options.transposeSemitones) {
            throw std::runtime_error("transpose smoke did not update the first committed note");
        }
    }
    if (options.smokePreviewAudio) {
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedTrackPreview(model);
        const auto callback = exercisePreviewAudioSource(preview);
        if (preview.renderedNotes <= 0
                || preview.samples <= 0
                || !previewDurationAtLeast(preview, 4.0)
                || preview.peak <= 0.0f
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("preview audio smoke did not render non-silent audio");
        }
    }
    if (options.smokeLoopPreviewAudio) {
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedTrackLoopPreview(model);
        const auto callback = exercisePreviewAudioSource(preview);
        if (preview.loopIterations < 2
                || preview.renderedNotes < preview.loopIterations
                || !previewDurationAtLeast(preview, 8.0)
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("loop preview smoke did not render repeated non-silent audio");
        }
    }
    if (options.smokeSectionLoopPreviewAudio) {
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedSectionLoopPreview(model);
        const auto callback = exercisePreviewAudioSource(preview);
        if (preview.loopIterations < 2
                || preview.renderedTracks < 2
                || preview.renderedNotes < preview.renderedTracks * preview.loopIterations
                || !previewDurationAtLeast(preview, 8.0)
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("section loop preview smoke did not render a repeated multi-track mix");
        }
    }
    if (options.smokeContinuousLoopPlayback) {
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedSectionLoopPreview(model);
        const auto callback = exerciseSnapshotLoopAudioSource(model, preview.samples + 512);
        if (preview.loopIterations < 2
                || preview.renderedTracks < 2
                || preview.renderedNotes < preview.renderedTracks * preview.loopIterations
                || callback.completedLoops < 2
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("continuous loop playback smoke did not continue the selected-section mix");
        }
    }
    if (options.smokeVst3PreviewAudio) {
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedTrackVst3Preview(model, options.pluginPath);
        const auto callback = exercisePreviewAudioSource(preview);
        if (preview.renderedNotes <= 0
                || preview.samples <= 0
                || !previewDurationAtLeast(preview, 4.0)
                || preview.peak <= 0.0f
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("VST3 preview smoke did not render non-silent plugin audio");
        }
    }
    if (options.smokeSf2PreviewAudio) {
        if (!model.instrumentCatalogLoaded) {
            loadInstrumentCatalogForModel(model, options.instrumentCatalogPath);
        }
        assignFirstAvailableSf2InstrumentToSelection(model);
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedTrackSf2Preview(model);
        const auto callback = exercisePreviewAudioSource(preview);
        if (preview.renderedNotes <= 0
                || preview.samples <= 0
                || !previewDurationAtLeast(preview, 4.0)
                || preview.peak <= 0.0f
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("SF2 preview smoke did not render non-silent SoundFont audio");
        }
    }
    if (options.smokeSf2ContinuousLoopPlayback) {
        if (!model.instrumentCatalogLoaded) {
            loadInstrumentCatalogForModel(model, options.instrumentCatalogPath);
        }
        assignFirstAvailableSf2InstrumentToSelection(model);
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedTrackSf2Preview(model);
        const auto callback = exerciseSf2SnapshotLoopAudioSource(model, preview.samples + 512);
        if (preview.renderedNotes <= 0
                || callback.completedLoops < 2
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("SF2 continuous loop playback smoke did not continue the selected-track SoundFont loop");
        }
    }
    if (options.smokeVst3LoopPreviewAudio) {
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedTrackVst3LoopPreview(model, options.pluginPath);
        const auto callback = exercisePreviewAudioSource(preview);
        if (preview.loopIterations < 2
                || preview.renderedNotes < preview.loopIterations
                || preview.samples <= 0
                || !previewDurationAtLeast(preview, 8.0)
                || preview.peak <= 0.0f
                || callback.callbacks <= 0
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("VST3 loop preview smoke did not render repeated non-silent plugin audio");
        }
    }
    if (options.smokeVst3ContinuousLoopPlayback) {
        applySlowPreviewTempoMap(model);
        const auto preview = renderSelectedTrackVst3LoopPreview(model, options.pluginPath);
        const auto callback = exerciseVst3SnapshotLoopAudioSource(model, preview.samples + 512, options.pluginPath);
        if (preview.loopIterations < 2
                || preview.renderedNotes < preview.loopIterations
                || callback.completedLoops < 2
                || callback.samples <= 0
                || callback.peak <= 0.0f) {
            throw std::runtime_error("VST3 continuous loop playback smoke did not continue the selected-track plugin loop");
        }
    }
    if (options.smokeMoveFirstNote) {
        const double before = model.committedNotes.empty() ? -1.0 : model.committedNotes.front().startBeat;
        moveFirstCommittedNote(model, 0.25);
        if (model.committedNotes.empty() || std::abs(model.committedNotes.front().startBeat - (before + 0.25)) > musicgraph::kBeatEpsilon) {
            throw std::runtime_error("move note smoke did not update the first committed note");
        }
    }
    if (options.smokeResizeFirstNote) {
        const double before = model.committedNotes.empty() ? -1.0 : model.committedNotes.front().durationBeats;
        resizeFirstCommittedNote(model, 0.25);
        if (model.committedNotes.empty() || std::abs(model.committedNotes.front().durationBeats - (before + 0.25)) > musicgraph::kBeatEpsilon) {
            throw std::runtime_error("resize note smoke did not update the first committed note");
        }
    }
    if (options.smokePianoRollDragEdit) {
        if (model.committedNotes.empty()) {
            throw std::runtime_error("piano-roll drag smoke requires a committed note");
        }
        const auto noteId = model.committedNotes.front().id;
        const int beforePitch = model.committedNotes.front().pitch;
        const double beforeStart = model.committedNotes.front().startBeat;
        const double beforeDuration = model.committedNotes.front().durationBeats;
        const juce::Rectangle<int> roll(0, 0, 800, 480);
        const auto move = pianoRollDragDeltaForPoints({100.0f, 100.0f}, {200.0f, 90.0f}, roll, 4.0, model.gridSize, PianoRollDragMode::Move);
        applyCommittedPianoRollDragDelta(model, noteId, move);
        const auto resize = pianoRollDragDeltaForPoints({100.0f, 100.0f}, {150.0f, 100.0f}, roll, 4.0, model.gridSize, PianoRollDragMode::ResizeEnd);
        applyCommittedPianoRollDragDelta(model, noteId, resize);
        const auto edited = std::find_if(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& note) {
            return note.id == noteId;
        });
        if (edited == model.committedNotes.end()
                || edited->pitch != beforePitch + 1
                || std::abs(edited->startBeat - (beforeStart + 0.5)) > musicgraph::kBeatEpsilon
                || std::abs(edited->durationBeats - (beforeDuration + 0.25)) > musicgraph::kBeatEpsilon
                || model.project.commandLog.empty()
                || !model.validationIssues.empty()) {
            throw std::runtime_error("piano-roll drag smoke did not move/resize the committed note");
        }
    }
    if (options.smokeDrawNote) {
        const auto beforeNotes = model.committedNotes.size();
        const auto beforeRawEvents = model.project.rawPerformanceEvents.size();
        const juce::Rectangle<int> roll(0, 0, 800, 480);
        const double beatSpan = std::max(1.0, model.section.loop.endBeat - model.section.loop.startBeat);
        auto note = drawNoteAtPianoRollPoint(model, {240.0f, 240.0f}, roll, beatSpan);
        const auto drawn = std::find_if(model.committedNotes.begin(), model.committedNotes.end(), [&](const auto& candidate) {
            return candidate.id == note.id;
        });
        if (drawn == model.committedNotes.end()
                || model.committedNotes.size() != beforeNotes + 1
                || model.project.rawPerformanceEvents.size() != beforeRawEvents
                || drawn->source != "drawn"
                || !drawn->rawPerformanceEventIds.empty()
                || std::abs(drawn->startBeat - 1.0) > musicgraph::kBeatEpsilon
                || std::abs(drawn->durationBeats - model.gridSize) > musicgraph::kBeatEpsilon
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "draw_note"
                || !model.validationIssues.empty()
                || !musicgraph::validateProjectState(model.project).empty()) {
            throw std::runtime_error("draw note smoke did not create a validated committed drawn note");
        }
    }
    if (options.smokeProposalPianoRollDragEdit) {
        if (model.proposalNotes.empty()) {
            throw std::runtime_error("proposal piano-roll drag smoke requires pending proposal notes");
        }
        const auto beforeCommitted = model.committedNotes.size();
        const int beforePitch = model.proposalNotes.front().pitch;
        const double beforeStart = model.proposalNotes.front().startBeat;
        const double beforeDuration = model.proposalNotes.front().durationBeats;
        const juce::Rectangle<int> roll(0, 0, 800, 480);
        const auto move = pianoRollDragDeltaForPoints({100.0f, 100.0f}, {200.0f, 90.0f}, roll, 4.0, model.gridSize, PianoRollDragMode::Move);
        applyProposalPianoRollDragDelta(model, 0, move);
        const auto resize = pianoRollDragDeltaForPoints({100.0f, 100.0f}, {150.0f, 100.0f}, roll, 4.0, model.gridSize, PianoRollDragMode::ResizeEnd);
        applyProposalPianoRollDragDelta(model, 0, resize);
        if (model.proposalNotes.empty()
                || model.committedNotes.size() != beforeCommitted
                || model.proposalNotes.front().pitch != beforePitch + 1
                || std::abs(model.proposalNotes.front().startBeat - (beforeStart + 0.5)) > musicgraph::kBeatEpsilon
                || std::abs(model.proposalNotes.front().durationBeats - (beforeDuration + 0.25)) > musicgraph::kBeatEpsilon
                || model.project.commandLog.empty()
                || model.project.commandLog.back().type != "replace_proposal_notes"
                || !model.validationIssues.empty()) {
            throw std::runtime_error("proposal piano-roll drag smoke did not edit pending material without committing it");
        }
    }
    if (options.smokeDeleteFirstNote) {
        const auto before = model.committedNotes.size();
        deleteFirstCommittedNote(model);
        if (model.committedNotes.size() + 1 != before) {
            throw std::runtime_error("delete note smoke did not remove the first committed note");
        }
    }
}

DawViewModel loadViewModel(const AppOptions& options) {
    if (!options.newProjectTitle.empty() && !options.projectPath.empty()) {
        throw std::runtime_error("new project title and project path are mutually exclusive");
    }

    DawViewModel model;
    if (!options.newProjectTitle.empty()) {
        model.project = musicgraph::createNewSongProject(
            "project:" + idToken(options.newProjectTitle),
            options.newProjectTitle);
    } else {
        model.project = options.projectPath.empty()
            ? musicgraph::createCheckpointProject()
            : musicgraph::parseProjectGraphJson(readTextFile(options.projectPath));
    }

    for (const auto& issue : musicgraph::validateProjectState(model.project)) {
        model.validationIssues.push_back(issue.message);
    }

    model.section = firstSection(model.project);
    model.track = firstTrackForSection(model.project, model.section.id);
    model.committedNotes = notesForTrack(model.project, model.track.id);

    if (!options.proposalPath.empty()) {
        installProposalForSelection(model, musicgraph::parseProposalJson(readTextFile(options.proposalPath)));
    }
    if (options.smokeLoadCatalog) {
        loadCatalogForModel(model, options.catalogPath);
    }

    refreshViewModel(model);
    return model;
}

juce::String formatBeat(double beat) {
    return juce::String(beat, 2);
}

juce::String statusText(const DawViewModel& model) {
    return juce::String(model.project.metadata.title)
        + " | " + juce::String(model.section.name)
        + " | " + juce::String(model.track.role)
        + " | " + juce::String(currentProjectTempoBpm(model.project), 1) + " bpm"
        + " | grid " + quantizeGridLabel(model.gridSize)
        + " | notes " + juce::String(static_cast<int>(model.committedNotes.size()))
        + " | proposals " + juce::String(static_cast<int>(model.proposalNotes.size()));
}

std::string defaultProposalPrompt(const DawViewModel& model) {
    return "write " + model.track.role + " material for " + model.section.name
        + " in the current MusicGraphDAW section";
}

std::string replaceAll(std::string value, const std::string& needle, const std::string& replacement) {
    if (needle.empty()) {
        return value;
    }
    std::size_t position = 0;
    while ((position = value.find(needle, position)) != std::string::npos) {
        value.replace(position, needle.size(), replacement);
        position += replacement.size();
    }
    return value;
}

std::string proposalPromptForExport(const DawViewModel& model, const std::string& promptPath, const std::string& stylePath) {
    std::string prompt = defaultProposalPrompt(model);
    if (auto filePrompt = readTextFileIfExists(promptPath)) {
        auto trimmed = trimWhitespace(*filePrompt);
        if (!trimmed.empty()) {
            prompt = std::move(trimmed);
        }
    }

    std::string style;
    if (auto fileStyle = readTextFileIfExists(stylePath)) {
        style = trimWhitespace(*fileStyle);
    }
    if (!style.empty()) {
        if (prompt.find("{style}") != std::string::npos) {
            prompt = replaceAll(std::move(prompt), "{style}", style);
        } else {
            prompt += " in the style of " + style;
        }
    }
    return prompt;
}

std::string jsonString(std::string_view value) {
    std::ostringstream stream;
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
                stream << "\\u00" << std::hex << std::setw(2) << std::setfill('0')
                       << static_cast<int>(static_cast<unsigned char>(c)) << std::dec << std::setfill(' ');
            } else {
                stream << c;
            }
            break;
        }
    }
    stream << '"';
    return stream.str();
}

std::string slugForCodexRequest(const std::string& value) {
    std::string result;
    bool pendingSeparator = false;
    for (unsigned char ch : value) {
        if (std::isalnum(ch) != 0) {
            if (pendingSeparator && !result.empty()) {
                result.push_back('-');
            }
            result.push_back(static_cast<char>(std::tolower(ch)));
            pendingSeparator = false;
        } else {
            pendingSeparator = true;
        }
    }
    return result.empty() ? "request" : result;
}

std::uint32_t rotateLeft(std::uint32_t value, int bits) {
    return (value << bits) | (value >> (32 - bits));
}

std::string sha1Hex(const std::string& input) {
    std::vector<std::uint8_t> message(input.begin(), input.end());
    const std::uint64_t bitLength = static_cast<std::uint64_t>(message.size()) * 8;
    message.push_back(0x80);
    while ((message.size() % 64) != 56) {
        message.push_back(0);
    }
    for (int shift = 56; shift >= 0; shift -= 8) {
        message.push_back(static_cast<std::uint8_t>((bitLength >> shift) & 0xff));
    }

    std::uint32_t h0 = 0x67452301;
    std::uint32_t h1 = 0xefcdab89;
    std::uint32_t h2 = 0x98badcfe;
    std::uint32_t h3 = 0x10325476;
    std::uint32_t h4 = 0xc3d2e1f0;

    for (std::size_t offset = 0; offset < message.size(); offset += 64) {
        std::array<std::uint32_t, 80> words{};
        for (std::size_t i = 0; i < 16; ++i) {
            const auto base = offset + i * 4;
            words[i] = (static_cast<std::uint32_t>(message[base]) << 24)
                | (static_cast<std::uint32_t>(message[base + 1]) << 16)
                | (static_cast<std::uint32_t>(message[base + 2]) << 8)
                | static_cast<std::uint32_t>(message[base + 3]);
        }
        for (std::size_t i = 16; i < words.size(); ++i) {
            words[i] = rotateLeft(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
        }

        std::uint32_t a = h0;
        std::uint32_t b = h1;
        std::uint32_t c = h2;
        std::uint32_t d = h3;
        std::uint32_t e = h4;

        for (std::size_t i = 0; i < words.size(); ++i) {
            std::uint32_t f = 0;
            std::uint32_t k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5a827999;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ed9eba1;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8f1bbcdc;
            } else {
                f = b ^ c ^ d;
                k = 0xca62c1d6;
            }
            const auto temp = rotateLeft(a, 5) + f + e + k + words[i];
            e = d;
            d = c;
            c = rotateLeft(b, 30);
            b = a;
            a = temp;
        }

        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
        h4 += e;
    }

    std::ostringstream stream;
    stream << std::hex << std::setfill('0')
           << std::setw(8) << h0
           << std::setw(8) << h1
           << std::setw(8) << h2
           << std::setw(8) << h3
           << std::setw(8) << h4;
    return stream.str();
}

std::string codexBundleRequestId(const DawViewModel& model, const std::string& prompt) {
    const auto identity = prompt + "|" + model.section.id + "|" + model.track.id + "|" + model.track.role;
    return "codex-proposal:" + slugForCodexRequest(model.section.id) + ":"
        + slugForCodexRequest(model.track.id) + ":" + sha1Hex(identity).substr(0, 12);
}

std::string buildCodexPromptMarkdown(const DawViewModel& model, const std::string& prompt) {
    std::ostringstream stream;
    stream << "# Codex Proposal Request\n\n"
        << "Use `proposal-context.json` as the source of truth and write `proposal.pending.json`.\n"
        << "Do not edit project files or commit musical material directly.\n"
        << "Do not overwrite, delete, or replace committed notes; proposal acceptance is append-only and replacement is a separate explicit user edit in the app.\n"
        << "Use `graph.primitiveInventory`, `graph.generationPipeline`, `graph.recursiveDecomposition`, `catalog.musicalQuery`, `catalog.queryEvidence`, `catalog.detailEvidence`, and `catalog.noteEvidence` to preserve song structure, current musical material, and old-corpus context.\n\n"
        << "Required output:\n\n"
        << "- JSON schema: `musicgraph-proposal/v1`\n"
        << "- status: `pending`\n"
        << "- target.sectionId: `" << model.section.id << "`\n"
        << "- target.trackId: `" << model.track.id << "`\n"
        << "- target.instrumentRole: `" << model.track.role << "`\n"
        << "- notes: reviewable proposal notes only\n"
        << "- provenance: preserve `sourceGraphClipId`, `sourceGraphNoteId`, `sourceCatalogPatternId`, or `sourceCatalogStartTick` when relevant\n"
        << "- structure: keep notes inside `currentSection.loop` and aligned with the target role and section purpose\n"
        << "- rationale: briefly name the structural basis you used, such as section purpose, subsection function, variation family, collection, call-response group, or pipeline step\n\n"
        << "Important context fields:\n\n"
        << "- `graph.primitiveInventory`: available structural, lineage, grouping, and function primitives\n"
        << "- `graph.generationPipeline`: ordered functions from `complete_song` toward leaf material\n"
        << "- `graph.recursiveDecomposition`: ordered graph tree derived from `contains` edges\n"
        << "- `catalog.musicalQuery`: current target-track pitch, duration, and onset-interval hints\n"
        << "- `catalog.queryEvidence`: ranked old-corpus matches when present\n"
        << "- `catalog.detailEvidence`: compact old-corpus song, section, pattern, instance, relationship, source-settings, harmonic, and rhythmic evidence\n"
        << "- `catalog.noteEvidence`: source-note snippets from migrated catalog graphs when present\n\n"
        << "Prompt:\n\n"
        << prompt << "\n";
    return stream.str();
}

std::string buildCodexWorkflowManifestJson(const DawViewModel& model, const std::string& prompt, const std::string& context) {
    const auto requestId = codexBundleRequestId(model, prompt);
    std::ostringstream stream;
    stream << "{\n"
        << "  \"contextDigest\": " << jsonString(sha1Hex(context)) << ",\n"
        << "  \"contextFile\": \"proposal-context.json\",\n"
        << "  \"expectedProposalFile\": \"proposal.pending.json\",\n"
        << "  \"promptFile\": \"CODEX_PROMPT.md\",\n"
        << "  \"request\": {\n"
        << "    \"instrumentRole\": " << jsonString(model.track.role) << ",\n"
        << "    \"prompt\": " << jsonString(prompt) << ",\n"
        << "    \"sectionId\": " << jsonString(model.section.id) << ",\n"
        << "    \"trackId\": " << jsonString(model.track.id) << "\n"
        << "  },\n"
        << "  \"requestId\": " << jsonString(requestId) << ",\n"
        << "  \"structureContext\": {\n"
        << "    \"hasPrimitiveInventory\": true,\n"
        << "    \"hasRecursiveDecomposition\": true,\n"
        << "    \"pipelineFunctions\": [\n"
        << "      \"instantiate_complete_song\",\n"
        << "      \"decompose_song_root\",\n"
        << "      \"expand_section_container\",\n"
        << "      \"expand_subsection_skeleton\",\n"
        << "      \"resolve_role_layer\",\n"
        << "      \"resolve_leaf_material\"\n"
        << "    ],\n"
        << "    \"recursiveRoot\": {\n"
        << "      \"id\": " << jsonString(model.project.completeSongId) << ",\n"
        << "      \"kind\": \"complete_song\"\n"
        << "    }\n"
        << "  },\n"
        << "  \"catalogContext\": {\n"
        << "    \"hasMusicalQuery\": " << (context.find("\"musicalQuery\"") != std::string::npos ? "true" : "false") << ",\n"
        << "    \"hasQueryEvidence\": " << (context.find("\"queryEvidence\"") != std::string::npos ? "true" : "false") << ",\n"
        << "    \"hasDetailEvidence\": " << (context.find("\"detailEvidence\"") != std::string::npos ? "true" : "false") << ",\n"
        << "    \"hasNoteEvidence\": " << (context.find("\"noteEvidence\"") != std::string::npos ? "true" : "false") << "\n"
        << "  },\n"
        << "  \"rules\": [\n"
        << "    \"Read proposal-context.json as the source of truth.\",\n"
        << "    \"Use graph.primitiveInventory, graph.generationPipeline, graph.recursiveDecomposition, catalog.musicalQuery, catalog.queryEvidence, catalog.detailEvidence, and catalog.noteEvidence when choosing material.\",\n"
        << "    \"Write exactly one musicgraph-proposal/v1 JSON object to proposal.pending.json.\",\n"
        << "    \"Keep status pending and target equal to the request target.\",\n"
        << "    \"Do not commit notes directly to any project file.\",\n"
        << "    \"Do not overwrite, delete, or replace committed notes; proposal acceptance is append-only and replacement is a separate explicit user edit in the app.\",\n"
        << "    \"Preserve sourceGraph* or sourceCatalog* fields when deriving notes from context evidence.\",\n"
        << "    \"Keep notes inside currentSection.loop and aligned with the requested instrument role.\"\n"
        << "  ],\n"
        << "  \"schemaVersion\": \"musicgraph-codex-proposal-workflow/v1\"\n"
        << "}\n";
    return stream.str();
}

CodexBundleExport exportCodexProposalBundle(const DawViewModel& model,
    const std::string& directory,
    const std::string& promptPath,
    const std::string& stylePath) {
    const auto prompt = proposalPromptForExport(model, promptPath, stylePath);
    const auto context = model.catalogLoaded
        ? musicgraph::serializeProposalContextJson(
            model.project,
            prompt,
            model.section.id,
            model.track.id,
            model.catalog)
        : musicgraph::serializeProposalContextJson(
            model.project,
            prompt,
            model.section.id,
            model.track.id);
    const auto manifest = buildCodexWorkflowManifestJson(model, prompt, context);
    const auto requestId = codexBundleRequestId(model, prompt);
    const auto root = std::filesystem::path(directory);
    std::filesystem::create_directories(root);
    writeTextFile((root / "proposal-context.json").string(), context);
    writeTextFile((root / "CODEX_PROMPT.md").string(), buildCodexPromptMarkdown(model, prompt));
    writeTextFile((root / "workflow.manifest.json").string(), manifest);
    return {context, prompt, manifest, requestId};
}

std::string exportProposalContext(const DawViewModel& model, const std::string& path, const std::string& promptPath, const std::string& stylePath) {
    const auto prompt = proposalPromptForExport(model, promptPath, stylePath);
    const auto context = model.catalogLoaded
        ? musicgraph::serializeProposalContextJson(
            model.project,
            prompt,
            model.section.id,
            model.track.id,
            model.catalog)
        : musicgraph::serializeProposalContextJson(
            model.project,
            prompt,
            model.section.id,
            model.track.id);
    writeTextFile(path, context);
    return context;
}

std::string materialRoleLabel(musicgraph::MaterialRole role) {
    switch (role) {
    case musicgraph::MaterialRole::SongRoot: return "song_root";
    case musicgraph::MaterialRole::NewMaterial: return "new_material";
    case musicgraph::MaterialRole::CanonicalReuse: return "canonical_reuse";
    case musicgraph::MaterialRole::Repetition: return "repetition";
    case musicgraph::MaterialRole::Variation: return "variation";
    case musicgraph::MaterialRole::RhythmicVariation: return "rhythmic_variation";
    case musicgraph::MaterialRole::Simplification: return "simplification";
    case musicgraph::MaterialRole::LinkedDerivation: return "linked_derivation";
    }
    return "unknown";
}

const musicgraph::SubsectionSkeleton* findSkeleton(
    const musicgraph::ProjectState& project,
    const std::string& skeletonId) {
    const auto found = std::find_if(project.subsectionSkeletons.begin(), project.subsectionSkeletons.end(), [&](const auto& skeleton) {
        return skeleton.id == skeletonId;
    });
    return found == project.subsectionSkeletons.end() ? nullptr : &*found;
}

const musicgraph::InstrumentRoleTrack* findTrack(
    const musicgraph::ProjectState& project,
    const std::string& trackId) {
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& track) {
        return track.id == trackId;
    });
    return found == project.tracks.end() ? nullptr : &*found;
}

const musicgraph::Clip* findClip(
    const musicgraph::ProjectState& project,
    const std::string& clipId) {
    const auto found = std::find_if(project.clips.begin(), project.clips.end(), [&](const auto& clip) {
        return clip.id == clipId;
    });
    return found == project.clips.end() ? nullptr : &*found;
}

const musicgraph::PatternInstance* findPatternInstance(
    const musicgraph::ProjectState& project,
    const std::string& instanceId) {
    const auto found = std::find_if(project.patternInstances.begin(), project.patternInstances.end(), [&](const auto& instance) {
        return instance.id == instanceId;
    });
    return found == project.patternInstances.end() ? nullptr : &*found;
}

const musicgraph::NoteEvent* findNote(
    const musicgraph::ProjectState& project,
    const std::string& noteId) {
    for (const auto& clip : project.clips) {
        const auto found = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const auto& note) {
            return note.id == noteId;
        });
        if (found != clip.notes.end()) {
            return &*found;
        }
        for (const auto& takeLane : clip.takeLanes) {
            const auto takeNote = std::find_if(takeLane.notes.begin(), takeLane.notes.end(), [&](const auto& note) {
                return note.id == noteId;
            });
            if (takeNote != takeLane.notes.end()) {
                return &*takeNote;
            }
        }
    }
    return nullptr;
}

std::vector<const musicgraph::RelationshipEdge*> orderedContainsChildren(
    const musicgraph::ProjectState& project,
    musicgraph::EndpointKind sourceKind,
    const std::string& sourceId) {
    std::vector<const musicgraph::RelationshipEdge*> children;
    for (const auto& edge : project.relationships) {
        if (edge.type == musicgraph::EdgeType::Contains
                && edge.sourceKind == sourceKind
                && edge.sourceId == sourceId
                && edge.orderIndex.has_value()) {
            children.push_back(&edge);
        }
    }
    std::sort(children.begin(), children.end(), [](const auto* left, const auto* right) {
        if (*left->orderIndex != *right->orderIndex) {
            return *left->orderIndex < *right->orderIndex;
        }
        return left->targetId < right->targetId;
    });
    return children;
}

std::string endpointStructureLabel(
    const musicgraph::ProjectState& project,
    musicgraph::EndpointKind kind,
    const std::string& id) {
    std::ostringstream line;
    switch (kind) {
    case musicgraph::EndpointKind::CompleteSong:
        line << "complete_song " << id;
        break;
    case musicgraph::EndpointKind::Section: {
        const auto section = std::find_if(project.sections.begin(), project.sections.end(), [&](const auto& candidate) {
            return candidate.id == id;
        });
        if (section != project.sections.end()) {
            line << "section " << section->name << " " << section->purpose
                << " [" << section->loop.startBeat << "-" << section->loop.endBeat << "]";
        } else {
            line << "section " << id;
        }
        break;
    }
    case musicgraph::EndpointKind::SubsectionSkeleton: {
        const auto* skeleton = findSkeleton(project, id);
        line << "skeleton " << (skeleton == nullptr ? id : skeleton->function + " " + skeleton->id);
        break;
    }
    case musicgraph::EndpointKind::InstrumentRole: {
        const auto* track = findTrack(project, id);
        if (track != nullptr) {
            line << "track " << track->role << " " << track->instrumentSlotId;
        } else {
            line << "track " << id;
        }
        break;
    }
    case musicgraph::EndpointKind::Clip: {
        const auto* clip = findClip(project, id);
        if (clip != nullptr) {
            line << "clip " << clip->id << " notes " << clip->notes.size() << " takes " << clip->takeLanes.size();
        } else {
            line << "clip " << id;
        }
        break;
    }
    case musicgraph::EndpointKind::PatternInstance: {
        const auto* instance = findPatternInstance(project, id);
        if (instance != nullptr) {
            line << "pattern_instance " << instance->id
                << " " << materialRoleLabel(instance->materialRole)
                << " canonical " << instance->canonicalPatternId;
        } else {
            line << "pattern_instance " << id;
        }
        break;
    }
    case musicgraph::EndpointKind::Note: {
        const auto* note = findNote(project, id);
        if (note != nullptr) {
            line << "note " << note->id << " p" << note->pitch
                << " b" << note->startBeat << "+" << note->durationBeats;
        } else {
            line << "note " << id;
        }
        break;
    }
    default:
        line << id;
        break;
    }
    return line.str();
}

void appendStructureLines(
    const musicgraph::ProjectState& project,
    musicgraph::EndpointKind kind,
    const std::string& id,
    int depth,
    std::vector<std::string>& lines) {
    if (depth > 5) {
        return;
    }
    lines.push_back(std::string(static_cast<std::size_t>(depth) * 2, ' ')
        + endpointStructureLabel(project, kind, id));
    for (const auto* child : orderedContainsChildren(project, kind, id)) {
        appendStructureLines(project, child->targetKind, child->targetId, depth + 1, lines);
    }
}

std::vector<std::string> currentStructurePanelLines(const DawViewModel& model) {
    std::vector<std::string> lines;
    if (model.project.completeSongId.empty()) {
        return lines;
    }
    lines.push_back(endpointStructureLabel(model.project, musicgraph::EndpointKind::CompleteSong, model.project.completeSongId));
    for (const auto* child : orderedContainsChildren(model.project, musicgraph::EndpointKind::CompleteSong, model.project.completeSongId)) {
        if (child->targetKind == musicgraph::EndpointKind::Section && child->targetId == model.section.id) {
            appendStructureLines(model.project, child->targetKind, child->targetId, 1, lines);
            break;
        }
    }
    lines.push_back("counts sections " + std::to_string(model.inspection.sectionCount)
        + " skeletons " + std::to_string(model.inspection.subsectionSkeletonCount)
        + " instances " + std::to_string(model.inspection.patternInstanceCount)
        + " edges " + std::to_string(model.inspection.containsEdgeCount
            + model.inspection.variationEdgeCount
            + model.inspection.repetitionEdgeCount
            + model.inspection.rhythmicVariationEdgeCount
            + model.inspection.simplificationEdgeCount));
    return lines;
}

void drawPanel(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title) {
    g.setColour(juce::Colour::fromRGB(26, 28, 31));
    g.fillRect(area);
    g.setColour(juce::Colour::fromRGB(62, 68, 76));
    g.drawRoundedRectangle(area.reduced(1).toFloat(), 5.0f, 1.0f);
    g.setColour(juce::Colour::fromRGB(224, 229, 235));
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(title, area.reduced(10, 8).removeFromTop(22), juce::Justification::centredLeft);
}

void drawDashedRectangle(juce::Graphics& g, juce::Rectangle<float> rect) {
    const float dashes[] = {5.0f, 4.0f};
    g.drawDashedLine({rect.getX(), rect.getY(), rect.getRight(), rect.getY()}, dashes, 2, 1.4f);
    g.drawDashedLine({rect.getX(), rect.getBottom(), rect.getRight(), rect.getBottom()}, dashes, 2, 1.4f);
    g.drawDashedLine({rect.getX(), rect.getY(), rect.getX(), rect.getBottom()}, dashes, 2, 1.4f);
    g.drawDashedLine({rect.getRight(), rect.getY(), rect.getRight(), rect.getBottom()}, dashes, 2, 1.4f);
}

class MainComponent final : public juce::Component, private juce::Timer {
public:
    explicit MainComponent(DawViewModel model)
        : model_(std::move(model)) {
        setWantsKeyboardFocus(true);
        selectFirstCommittedNoteIfNeeded();
        acceptButton_.setButtonText("Accept");
        loadButton_.setButtonText("Load");
        auditionButton_.setButtonText("Aud");
        soloAuditionButton_.setButtonText("Solo");
        muteProposalButton_.setButtonText("Mute");
        rejectButton_.setButtonText("Reject");
        partialButton_.setButtonText("Partial");
        transposeButton_.setButtonText("+12");
        previewButton_.setButtonText("Preview");
        exportButton_.setButtonText("Export");
        playButton_.setButtonText("Play");
        stopButton_.setButtonText("Stop");
        recordButton_.setButtonText("Rec");
        metronomeButton_.setButtonText("Met");
        midiInputButton_.setButtonText("MIn");
        audioOutputButton_.setButtonText("AOut");
        saveProjectButton_.setButtonText("Save");
        loadProjectButton_.setButtonText("Open");
        addSectionButton_.setButtonText("Sec+");
        duplicateSectionButton_.setButtonText("Var+");
        addRoleTrackButton_.setButtonText("Lead+");
        updateLoopButton_.setButtonText("2 Beat");
        sectionPurposeButton_.setButtonText("Purpose");
        loopPolicyButton_.setButtonText("Policy");
        sectionFamilyButton_.setButtonText("Family");
        variationFamilyButton_.setButtonText("VarFam");
        patternCollectionButton_.setButtonText("Coll");
        callResponseButton_.setButtonText("Call");
        assetManifestButton_.setButtonText("Assets");
        skeletonFunctionButton_.setButtonText("Skel");
        tempoButton_.setButtonText("Tempo");
        gridButton_.setButtonText("Grid");
        instrumentButton_.setButtonText("Inst");
        takeLaneButton_.setButtonText("Take");
        promoteClipButton_.setButtonText("Prom");
        exportMidiButton_.setButtonText("MIDI");
        undoButton_.setButtonText("Undo");
        redoButton_.setButtonText("Redo");
        loadButton_.onClick = [this] {
            selectedNoteId_.clear();
            selectedProposalNoteIndex_.reset();
            runMutation([this] {
                loadDefaultProposalForSelection(model_);
                previewStatus_ = "loaded proposal " + juce::String(model_.proposal->id);
            });
        };
        saveProjectButton_.onClick = [this] {
            runMutation([this] {
                saveProjectStateForSelection(model_, "MusicGraphDAW.juce.mgd");
                previewStatus_ = "saved project MusicGraphDAW.juce.mgd";
            });
        };
        loadProjectButton_.onClick = [this] {
            selectedNoteId_.clear();
            selectedProposalNoteIndex_.reset();
            runMutation([this] {
                loadProjectStateForSelection(model_, "MusicGraphDAW.juce.mgd", model_.section.id, model_.track.id);
                history_ = {};
                previewStatus_ = "opened project MusicGraphDAW.juce.mgd";
            });
        };
        addSectionButton_.onClick = [this] {
            selectedNoteId_.clear();
            selectedProposalNoteIndex_.reset();
            runProjectMutation([this] {
                addAuthoredSection(model_);
                previewStatus_ = "added " + juce::String(model_.section.id);
            });
        };
        duplicateSectionButton_.onClick = [this] {
            selectedNoteId_.clear();
            selectedProposalNoteIndex_.reset();
            runProjectMutation([this] {
                const auto variation = duplicateActiveSectionAsVariation(model_);
                previewStatus_ = "variation " + juce::String(variation.id);
            });
        };
        addRoleTrackButton_.onClick = [this] {
            selectedNoteId_.clear();
            selectedProposalNoteIndex_.reset();
            runProjectMutation([this] {
                addLeadRoleTrackToSelection(model_);
                previewStatus_ = "added " + juce::String(model_.track.id);
            });
        };
        updateLoopButton_.onClick = [this] {
            runProjectMutation([this] {
                shortenSelectedLoop(model_);
                previewStatus_ = "loop "
                    + formatBeat(model_.section.loop.startBeat)
                    + "-" + formatBeat(model_.section.loop.endBeat);
            });
        };
        sectionPurposeButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto purpose = cycleSelectedSectionPurpose(model_);
                previewStatus_ = "purpose " + juce::String(purpose);
            });
        };
        loopPolicyButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto policy = cycleSelectedSectionLoopPolicy(model_);
                previewStatus_ = "policy " + juce::String(policy);
            });
        };
        sectionFamilyButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto family = updateSelectedSectionFamily(model_);
                previewStatus_ = "family " + juce::String(family.mode);
            });
        };
        variationFamilyButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto family = updateSelectedTrackVariationFamily(model_);
                previewStatus_ = "variation family " + juce::String(family.variationType);
            });
        };
        patternCollectionButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto collection = updateSelectedTrackPatternCollection(model_);
                previewStatus_ = "collection " + juce::String(collection.name);
            });
        };
        callResponseButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto group = updateSelectedTrackCallResponseGroup(model_);
                previewStatus_ = "call " + juce::String(group.name);
            });
        };
        assetManifestButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto assetCount = refreshSelectedSectionAssetManifest(model_);
                previewStatus_ = "assets " + juce::String(static_cast<int>(assetCount));
            });
        };
        skeletonFunctionButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto function = cycleSelectedTrackSkeletonFunction(model_);
                previewStatus_ = "skeleton " + juce::String(function);
            });
        };
        tempoButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto bpm = cycleProjectTempo(model_);
                previewStatus_ = "tempo " + juce::String(bpm, 1) + " bpm";
            });
        };
        gridButton_.onClick = [this] {
            runMutation([this] {
                const auto grid = cycleQuantizeGrid(model_);
                previewStatus_ = "grid " + quantizeGridLabel(grid);
            });
        };
        instrumentButton_.onClick = [this] {
            runProjectMutation([this] {
                if (!model_.instrumentCatalogLoaded) {
                    loadInstrumentCatalogForModel(model_, "instrument-catalog.json");
                }
                assignNextInstrumentToSelection(model_);
                previewStatus_ = "instrument " + juce::String(model_.track.instrumentSlotId);
            });
        };
        takeLaneButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto takeLane = createTakeLaneForSelection(model_);
                previewStatus_ = "take " + juce::String(takeLane.id);
            });
        };
        promoteClipButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto instance = promoteSelectionClipToPattern(model_);
                previewStatus_ = "promoted " + juce::String(instance.id);
            });
        };
        exportMidiButton_.onClick = [this] {
            runMutation([this] {
                const auto midi = exportProjectMidi(model_, "MusicGraphDAW.export.mid");
                previewStatus_ = "exported MIDI bytes " + juce::String(static_cast<int>(midi.size()));
            });
        };
        undoButton_.onClick = [this] { runMutation([this] { undoProjectAction(); }); };
        redoButton_.onClick = [this] { runMutation([this] { redoProjectAction(); }); };
        acceptButton_.onClick = [this] { runProjectMutation([this] { acceptActiveProposal(model_); }); };
        rejectButton_.onClick = [this] { runProjectMutation([this] { rejectActiveProposal(model_); }); };
        partialButton_.onClick = [this] { runProjectMutation([this] { partialAcceptSelectedProposalNote(); }); };
        soloAuditionButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto index = requireSelectedProposalNoteIndex();
                const auto preview = auditionSelectedProposalNotePreview(model_, index);
                startPreviewPlayback(preview);
                previewStatus_ = "solo proposal note " + juce::String(static_cast<int>(index + 1))
                    + " peak " + juce::String(preview.peak, 3);
            });
        };
        muteProposalButton_.onClick = [this] {
            runMutation([this] {
                const auto index = requireSelectedProposalNoteIndex();
                toggleProposalNoteMuted(model_, index);
                previewStatus_ = juce::String(proposalNoteIsMuted(model_, index) ? "muted" : "unmuted")
                    + " proposal note " + juce::String(static_cast<int>(index + 1));
                repaint();
            });
        };
        auditionButton_.onClick = [this] {
            runProjectMutation([this] {
                const auto preview = auditionActiveProposalPreview(model_);
                startPreviewPlayback(preview);
                previewStatus_ = "audition proposal notes " + juce::String(preview.renderedNotes)
                    + " peak " + juce::String(preview.peak, 3);
            });
        };
        transposeButton_.onClick = [this] { runProjectMutation([this] { transposeSelectedNote(12); }); };
        exportButton_.onClick = [this] {
            runMutation([this] {
                const auto context = exportProposalContext(model_, "proposal-context.json", "proposal.prompt.txt", "proposal.style.txt");
                const auto bundle = exportCodexProposalBundle(model_, "codex_request", "proposal.prompt.txt", "proposal.style.txt");
                previewStatus_ = "exported context bytes " + juce::String(static_cast<int>(context.size()))
                    + " bundle " + juce::String(bundle.requestId);
            });
        };
        previewButton_.onClick = [this] {
            runMutation([this] {
                PreviewAudioResult preview;
                if (isVst3Slot(model_.track.instrumentSlotId)) {
                    preview = renderSelectedTrackVst3Preview(model_);
                } else if (isSf2Slot(model_.track.instrumentSlotId)) {
                    preview = renderSelectedTrackSf2Preview(model_);
                } else {
                    preview = renderSelectedTrackPreview(model_);
                }
                startPreviewPlayback(preview);
                previewStatus_ = "preview notes " + juce::String(preview.renderedNotes)
                    + " peak " + juce::String(preview.peak, 3);
            });
        };
        playButton_.onClick = [this] {
            runMutation([this] {
                const auto transport = startSelectedLoopTransport(model_);
                lastTransportTimerMs_ = juce::Time::getMillisecondCounterHiRes();
                startTimerHz(30);
                const bool isVst3Preview = isVst3Slot(model_.track.instrumentSlotId);
                const bool isSf2Preview = isSf2Slot(model_.track.instrumentSlotId);
                if (isVst3Preview) {
                    startVst3SnapshotLoopPlayback(
                        musicgraph::engine::createLoopPlaybackSnapshot(model_.project, model_.section.id, model_.track.id),
                        vst3PluginPathForSelection(model_, {}),
                        transport.absoluteBeat);
                    previewStatus_ = "VST3 loop snapshot " + juce::String(model_.track.id)
                        + " start " + formatBeat(transport.cursorBeat);
                } else if (isSf2Preview) {
                    const auto& instrument = sf2InstrumentForSelection(model_);
                    startSf2SnapshotLoopPlayback(
                        musicgraph::engine::createLoopPlaybackSnapshot(model_.project, model_.section.id, model_.track.id),
                        instrument,
                        sf2PresetForInstrument(instrument),
                        transport.absoluteBeat);
                    previewStatus_ = "SF2 loop snapshot " + juce::String(model_.track.id)
                        + " start " + formatBeat(transport.cursorBeat);
                } else {
                    const auto preview = renderSelectedSectionLoopPreview(model_);
                    startSnapshotLoopPlayback(
                        musicgraph::engine::createLoopPlaybackSnapshot(model_.project, model_.section.id),
                        transport.absoluteBeat,
                        model_.metronomeEnabled);
                    previewStatus_ = "loop x" + juce::String(preview.loopIterations)
                        + " tracks " + juce::String(preview.renderedTracks)
                        + " notes " + juce::String(preview.renderedNotes)
                        + " met " + juce::String(preview.metronomeClicks)
                        + " start " + formatBeat(transport.cursorBeat)
                        + " peak " + juce::String(preview.peak, 3);
                }
            });
        };
        stopButton_.onClick = [this] {
            sourcePlayer_.setSource(nullptr);
            activePreviewSource_ = nullptr;
            activeSnapshotLoopPlayback_ = false;
            activeSnapshotLoopKind_ = ActiveSnapshotLoopKind::None;
            activeSnapshotLoopMetronome_ = false;
            activeSnapshotLoopPluginPath_.clear();
            activeSnapshotLoopSf2Path_.clear();
            stopSelectedLoopTransport(model_);
            lastTransportTimerMs_ = 0.0;
            if (!midiInputStarted_) {
                stopTimer();
            }
            previewStatus_ = "stopped";
            repaint();
        };
        recordButton_.onClick = [this] {
            selectedProposalNoteIndex_.reset();
            runProjectMutation([this] {
                const auto note = recordSimulatedNextGridNote(model_);
                selectedNoteId_ = note.id;
                previewStatus_ = "recorded " + juce::String(note.id)
                    + " beat " + formatBeat(note.startBeat);
            });
        };
        metronomeButton_.onClick = [this] {
            runMutation([this] {
                model_.metronomeEnabled = !model_.metronomeEnabled;
                previewStatus_ = model_.metronomeEnabled ? "metronome on" : "metronome off";
            });
        };
        midiInputButton_.onClick = [this] { runMutation([this] { cycleMidiInputDevice(); }); };
        audioOutputButton_.onClick = [this] {
            runMutation([this] {
                cycleAudioOutputDevice();
            });
        };
        addAndMakeVisible(playButton_);
        addAndMakeVisible(stopButton_);
        addAndMakeVisible(recordButton_);
        addAndMakeVisible(metronomeButton_);
        addAndMakeVisible(midiInputButton_);
        addAndMakeVisible(audioOutputButton_);
        addAndMakeVisible(saveProjectButton_);
        addAndMakeVisible(loadProjectButton_);
        addAndMakeVisible(addSectionButton_);
        addAndMakeVisible(duplicateSectionButton_);
        addAndMakeVisible(addRoleTrackButton_);
        addAndMakeVisible(updateLoopButton_);
        addAndMakeVisible(sectionPurposeButton_);
        addAndMakeVisible(loopPolicyButton_);
        addAndMakeVisible(sectionFamilyButton_);
        addAndMakeVisible(variationFamilyButton_);
        addAndMakeVisible(patternCollectionButton_);
        addAndMakeVisible(callResponseButton_);
        addAndMakeVisible(assetManifestButton_);
        addAndMakeVisible(skeletonFunctionButton_);
        addAndMakeVisible(tempoButton_);
        addAndMakeVisible(gridButton_);
        addAndMakeVisible(instrumentButton_);
        addAndMakeVisible(takeLaneButton_);
        addAndMakeVisible(promoteClipButton_);
        addAndMakeVisible(exportMidiButton_);
        addAndMakeVisible(undoButton_);
        addAndMakeVisible(redoButton_);
        addAndMakeVisible(loadButton_);
        addAndMakeVisible(auditionButton_);
        addAndMakeVisible(soloAuditionButton_);
        addAndMakeVisible(muteProposalButton_);
        addAndMakeVisible(acceptButton_);
        addAndMakeVisible(rejectButton_);
        addAndMakeVisible(partialButton_);
        addAndMakeVisible(transposeButton_);
        addAndMakeVisible(previewButton_);
        addAndMakeVisible(exportButton_);
        setSize(1360, 740);
    }

    ~MainComponent() override {
        sourcePlayer_.setSource(nullptr);
        activePreviewSource_ = nullptr;
        if (audioDeviceStarted_) {
            deviceManager_.removeAudioCallback(&sourcePlayer_);
        }
        stopMidiInputDevice();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour::fromRGB(18, 20, 23));
        auto bounds = getLocalBounds().reduced(14);

        auto transport = bounds.removeFromTop(58);
        drawTransport(g, transport);
        bounds.removeFromTop(10);

        auto sectionLane = bounds.removeFromTop(74);
        drawSectionLane(g, sectionLane);
        bounds.removeFromTop(10);

        auto right = bounds.removeFromRight(318);
        bounds.removeFromRight(10);
        auto left = bounds.removeFromLeft(238);
        bounds.removeFromLeft(10);

        drawTrackList(g, left.removeFromTop(bounds.getHeight() / 2 - 5));
        left.removeFromTop(10);
        drawGraphPanel(g, left);

        drawProposalPanel(g, right);
        drawPianoRoll(g, bounds);
    }

    void resized() override {
        auto bounds = getLocalBounds().reduced(14);
        auto transport = bounds.removeFromTop(58).reduced(12, 30);
        auto placeTransportButton = [&](juce::TextButton& button) {
            button.setBounds(transport.removeFromLeft(56).reduced(0, 3));
            transport.removeFromLeft(4);
        };
        placeTransportButton(playButton_);
        placeTransportButton(stopButton_);
        placeTransportButton(recordButton_);
        placeTransportButton(metronomeButton_);
        placeTransportButton(midiInputButton_);
        placeTransportButton(audioOutputButton_);
        placeTransportButton(saveProjectButton_);
        placeTransportButton(loadProjectButton_);
        placeTransportButton(addSectionButton_);
        placeTransportButton(duplicateSectionButton_);
        placeTransportButton(addRoleTrackButton_);
        placeTransportButton(updateLoopButton_);
        placeTransportButton(sectionPurposeButton_);
        placeTransportButton(loopPolicyButton_);
        placeTransportButton(sectionFamilyButton_);
        placeTransportButton(variationFamilyButton_);
        placeTransportButton(patternCollectionButton_);
        placeTransportButton(callResponseButton_);
        placeTransportButton(assetManifestButton_);
        placeTransportButton(skeletonFunctionButton_);
        placeTransportButton(tempoButton_);
        placeTransportButton(gridButton_);
        placeTransportButton(instrumentButton_);
        placeTransportButton(takeLaneButton_);
        placeTransportButton(promoteClipButton_);
        placeTransportButton(exportMidiButton_);
        placeTransportButton(undoButton_);
        redoButton_.setBounds(transport.removeFromLeft(56).reduced(0, 3));
        bounds.removeFromTop(10);
        bounds.removeFromTop(74);
        bounds.removeFromTop(10);
        auto right = bounds.removeFromRight(318);
        auto actions = right.reduced(12, 38).removeFromBottom(72);
        auto proposalActions = actions.removeFromTop(34);
        loadButton_.setBounds(proposalActions.removeFromLeft(44).reduced(0, 2));
        proposalActions.removeFromLeft(6);
        auditionButton_.setBounds(proposalActions.removeFromLeft(44).reduced(0, 2));
        proposalActions.removeFromLeft(6);
        soloAuditionButton_.setBounds(proposalActions.removeFromLeft(44).reduced(0, 2));
        proposalActions.removeFromLeft(6);
        muteProposalButton_.setBounds(proposalActions.removeFromLeft(46).reduced(0, 2));
        proposalActions.removeFromLeft(6);
        acceptButton_.setBounds(proposalActions.removeFromLeft(50).reduced(0, 2));
        proposalActions.removeFromLeft(6);
        partialButton_.setBounds(proposalActions.removeFromLeft(48).reduced(0, 2));
        proposalActions.removeFromLeft(6);
        rejectButton_.setBounds(proposalActions.removeFromLeft(44).reduced(0, 2));
        actions.removeFromTop(4);
        transposeButton_.setBounds(actions.removeFromLeft(64).reduced(0, 2));
        actions.removeFromLeft(8);
        previewButton_.setBounds(actions.removeFromLeft(82).reduced(0, 2));
        actions.removeFromLeft(8);
        exportButton_.setBounds(actions.removeFromLeft(82).reduced(0, 2));
    }

    void mouseDown(const juce::MouseEvent& event) override {
        grabKeyboardFocus();
        pianoRollDrag_ = {};
        if (sectionLaneArea().contains(event.getPosition())) {
            const auto lane = sectionLaneArea().reduced(12, 34);
            const int count = std::max(1, static_cast<int>(model_.project.sections.size()));
            const int width = std::max(90, lane.getWidth() / count);
            auto remaining = lane;
            for (const auto& section : model_.project.sections) {
                auto cell = remaining.removeFromLeft(width).reduced(0, 2);
                if (cell.contains(event.getPosition())) {
                    selectedNoteId_.clear();
                    selectedProposalNoteIndex_.reset();
                    runMutation([this, sectionId = section.id] { selectSection(model_, sectionId); });
                    return;
                }
                remaining.removeFromLeft(8);
            }
        }

        if (trackListArea().contains(event.getPosition())) {
            auto list = trackListArea().reduced(10, 36);
            for (const auto& track : model_.project.tracks) {
                if (track.sectionId != model_.section.id) {
                    continue;
                }
                auto row = list.removeFromTop(42).reduced(0, 2);
                if (row.contains(event.getPosition())) {
                    const auto controlFlag = trackControlFlagForPoint(row, event.getPosition());
                    selectedNoteId_.clear();
                    selectedProposalNoteIndex_.reset();
                    if (controlFlag == TrackControlFlag::None) {
                        runMutation([this, trackId = track.id] { selectTrack(model_, trackId); });
                    } else {
                        runProjectMutation([this, trackId = track.id, controlFlag] {
                            toggleTrackControl(model_, trackId, controlFlag);
                            previewStatus_ = juce::String(trackControlFlagLabel(controlFlag)) + " "
                                + juce::String(model_.track.id);
                        });
                    }
                    return;
                }
            }
        }

        const auto roll = pianoRollContentArea();
        if (!roll.contains(event.getPosition())) {
            return;
        }

        const double startBeat = model_.section.loop.startBeat;
        const double endBeat = std::max(model_.section.loop.endBeat, maxVisibleBeat());
        const double beatSpan = std::max(1.0, endBeat - startBeat);
        for (std::size_t noteIndex = model_.proposalNotes.size(); noteIndex > 0; --noteIndex) {
            const auto index = noteIndex - 1;
            const auto rect = noteRectangle(model_.proposalNotes[index], roll, startBeat, beatSpan);
            if (rect.contains(event.position)) {
                selectedProposalNoteIndex_ = index;
                selectedNoteId_.clear();
                beginPianoRollDrag(true, {}, index, rect, event.position);
                repaint();
                return;
            }
        }
        for (auto note = model_.committedNotes.rbegin(); note != model_.committedNotes.rend(); ++note) {
            const auto rect = noteRectangle(*note, roll, startBeat, beatSpan);
            if (rect.contains(event.position)) {
                selectedNoteId_ = note->id;
                selectedProposalNoteIndex_.reset();
                beginPianoRollDrag(false, note->id, std::nullopt, rect, event.position);
                repaint();
                return;
            }
        }

        selectedNoteId_.clear();
        selectedProposalNoteIndex_.reset();
        runProjectMutation([this, point = event.position, roll, beatSpan] {
            const auto note = drawNoteAtPianoRollPoint(model_, point, roll, beatSpan);
            selectedNoteId_ = note.id;
            previewStatus_ = "drew " + juce::String(note.id)
                + " beat " + formatBeat(note.startBeat);
        });
    }

    void mouseDrag(const juce::MouseEvent& event) override {
        if (!pianoRollDrag_.active) {
            return;
        }

        const auto roll = pianoRollContentArea();
        const double startBeat = model_.section.loop.startBeat;
        const double endBeat = std::max(model_.section.loop.endBeat, maxVisibleBeat());
        const double beatSpan = std::max(1.0, endBeat - startBeat);
        const auto targetDelta = pianoRollDragDeltaForPoints(
            pianoRollDrag_.startPosition,
            event.position,
            roll,
            beatSpan,
            model_.gridSize,
            pianoRollDrag_.mode);
        const auto incremental = incrementalPianoRollDragDelta(targetDelta, pianoRollDrag_.appliedDelta);
        if (!hasPianoRollDragDelta(incremental)) {
            return;
        }

        runProjectMutation([this, targetDelta, incremental] {
            if (pianoRollDrag_.proposal) {
                if (!pianoRollDrag_.proposalIndex.has_value()) {
                    throw std::runtime_error("proposal drag has no selected proposal note");
                }
                applyProposalPianoRollDragDelta(model_, *pianoRollDrag_.proposalIndex, incremental);
            } else {
                applyCommittedPianoRollDragDelta(model_, pianoRollDrag_.noteId, incremental);
            }
            pianoRollDrag_.appliedDelta = targetDelta;
        });
    }

    void mouseUp(const juce::MouseEvent&) override {
        pianoRollDrag_ = {};
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {
            runProjectMutation([this] {
                if (selectedProposalNoteIndex_.has_value()) {
                    deleteSelectedProposalNote();
                } else {
                    deleteSelectedNote();
                }
            });
            return true;
        }
        if (key == juce::KeyPress::leftKey) {
            runProjectMutation([this] { moveSelectedMaterial(-0.25); });
            return true;
        }
        if (key == juce::KeyPress::rightKey) {
            runProjectMutation([this] { moveSelectedMaterial(0.25); });
            return true;
        }
        if (key == juce::KeyPress::upKey) {
            runProjectMutation([this] { transposeSelectedMaterial(1); });
            return true;
        }
        if (key == juce::KeyPress::downKey) {
            runProjectMutation([this] { transposeSelectedMaterial(-1); });
            return true;
        }
        if (key.getTextCharacter() == ']') {
            runProjectMutation([this] { resizeSelectedMaterial(0.25); });
            return true;
        }
        if (key.getTextCharacter() == '[') {
            runProjectMutation([this] { resizeSelectedMaterial(-0.25); });
            return true;
        }
        return false;
    }

    void timerCallback() override {
        bool needsRepaint = false;
        if (model_.activeLoopTransport.has_value()) {
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            if (lastTransportTimerMs_ <= 0.0) {
                lastTransportTimerMs_ = nowMs;
            }
            const double elapsedSeconds = std::max(0.0, (nowMs - lastTransportTimerMs_) / 1000.0);
            lastTransportTimerMs_ = nowMs;
            if (elapsedSeconds > 0.0) {
                try {
                    const auto advance = advanceActiveLoopTransportForSeconds(model_, elapsedSeconds);
                    previewStatus_ = "playhead " + formatBeat(advance.currentBeat);
                    needsRepaint = true;
                } catch (const std::exception& error) {
                    model_.validationIssues = {error.what()};
                    stopSelectedLoopTransport(model_);
                    lastTransportTimerMs_ = 0.0;
                    if (!midiInputStarted_) {
                        stopTimer();
                    }
                    needsRepaint = true;
                }
            }
        }

        if (midiInputQueue_.empty() && midiMonitorQueue_.empty()) {
            if (needsRepaint) {
                repaint();
            }
            return;
        }
        if (!midiMonitorQueue_.empty()) {
            runMutation([this] {
                const auto drain = drainMidiMonitorQueue(model_, midiMonitorQueue_);
                if (!drain.monitorNotes.empty()) {
                    const auto preview = renderMonitorPreview(model_, drain.monitorNotes.front());
                    startPreviewPlayback(preview);
                    previewStatus_ = "monitor " + juce::String(drain.scheduledMonitorNotes)
                        + " grid " + quantizeGridLabel(model_.gridSize);
                }
            });
        }
        if (midiInputQueue_.empty()) {
            if (needsRepaint) {
                repaint();
            }
            return;
        }
        runProjectMutation([this] {
            const auto drain = drainMidiInputQueue(model_, midiInputQueue_, midiCommitter_);
            if (!drain.committedNoteIds.empty()) {
                selectedProposalNoteIndex_.reset();
                selectedNoteId_ = drain.committedNoteIds.back();
            }
            previewStatus_ = "MIDI in " + juce::String(drain.consumedEvents)
                + " raw " + juce::String(drain.capturedRawEvents)
                + " notes " + juce::String(drain.committedNotes);
        });
    }

private:
    struct PianoRollDragState {
        bool active = false;
        bool proposal = false;
        PianoRollDragMode mode = PianoRollDragMode::Move;
        std::string noteId;
        std::optional<std::size_t> proposalIndex;
        juce::Point<float> startPosition;
        PianoRollDragDelta appliedDelta;
    };

    void beginPianoRollDrag(
        bool proposal,
        std::string noteId,
        std::optional<std::size_t> proposalIndex,
        juce::Rectangle<float> noteRect,
        juce::Point<float> startPosition) {
        constexpr float resizeHandleWidth = 8.0f;
        pianoRollDrag_.active = true;
        pianoRollDrag_.proposal = proposal;
        pianoRollDrag_.noteId = std::move(noteId);
        pianoRollDrag_.proposalIndex = proposalIndex;
        pianoRollDrag_.startPosition = startPosition;
        pianoRollDrag_.appliedDelta = {};
        pianoRollDrag_.mode = startPosition.x >= noteRect.getRight() - resizeHandleWidth
            ? PianoRollDragMode::ResizeEnd
            : PianoRollDragMode::Move;
    }

    template <typename Fn>
    void runMutation(Fn&& fn) {
        try {
            fn();
        } catch (const std::exception& error) {
            model_.validationIssues = {error.what()};
        }
        pruneSelectedMaterial();
        repaint();
    }

    template <typename Fn>
    void runProjectMutation(Fn&& fn) {
        const auto before = model_.project;
        const auto sectionId = model_.section.id;
        const auto trackId = model_.track.id;
        try {
            fn();
            musicgraph::captureUndoState(history_, before);
            refreshActiveSnapshotLoopPlayback();
        } catch (const std::exception& error) {
            model_.project = before;
            refreshSelectionAfterHistoryChange(model_, sectionId, trackId);
            model_.validationIssues = {error.what()};
        }
        pruneSelectedMaterial();
        repaint();
    }

    void undoProjectAction() {
        const auto sectionId = model_.section.id;
        const auto trackId = model_.track.id;
        if (musicgraph::undoProjectState(model_.project, history_)) {
            selectedNoteId_.clear();
            selectedProposalNoteIndex_.reset();
            refreshSelectionAfterHistoryChange(model_, sectionId, trackId);
            refreshActiveSnapshotLoopPlayback();
            previewStatus_ = "undid project command";
        } else {
            previewStatus_ = "nothing to undo";
        }
    }

    void redoProjectAction() {
        const auto sectionId = model_.section.id;
        const auto trackId = model_.track.id;
        if (musicgraph::redoProjectState(model_.project, history_)) {
            selectedNoteId_.clear();
            selectedProposalNoteIndex_.reset();
            refreshSelectionAfterHistoryChange(model_, sectionId, trackId);
            refreshActiveSnapshotLoopPlayback();
            previewStatus_ = "redid project command";
        } else {
            previewStatus_ = "nothing to redo";
        }
    }

    void stopMidiInputDevice() {
        if (midiInputStarted_) {
            deviceManager_.removeMidiInputDeviceCallback(activeMidiInputId_, &midiInputCallback_);
            deviceManager_.setMidiInputDeviceEnabled(activeMidiInputId_, false);
        }
        midiInputStarted_ = false;
        activeMidiInputId_.clear();
        activeMidiInputName_.clear();
        stopTimer();
    }

    void startMidiInputDevice(const juce::MidiDeviceInfo& device) {
        activeMidiInputId_ = device.identifier;
        activeMidiInputName_ = device.name;
        deviceManager_.setMidiInputDeviceEnabled(activeMidiInputId_, true);
        deviceManager_.addMidiInputDeviceCallback(activeMidiInputId_, &midiInputCallback_);
        midiInputStarted_ = deviceManager_.isMidiInputDeviceEnabled(activeMidiInputId_);
        if (!midiInputStarted_) {
            deviceManager_.removeMidiInputDeviceCallback(activeMidiInputId_, &midiInputCallback_);
            activeMidiInputId_.clear();
            activeMidiInputName_.clear();
            previewStatus_ = "MIDI input failed";
            return;
        }
        startTimerHz(30);
        previewStatus_ = "MIDI input " + activeMidiInputName_;
    }

    void cycleMidiInputDevice() {
        const auto devices = juce::MidiInput::getAvailableDevices();
        if (devices.isEmpty()) {
            stopMidiInputDevice();
            previewStatus_ = "no MIDI input";
            return;
        }

        const auto ids = midiInputDeviceIds(devices);
        const auto index = nextMidiInputDeviceIndex(ids, activeMidiInputId_.toStdString());
        stopMidiInputDevice();
        startMidiInputDevice(devices[static_cast<int>(index)]);
    }

    void ensureAudioDeviceInitialised() {
        if (!audioDeviceInitialised_) {
            const auto error = deviceManager_.initialiseWithDefaultDevices(0, 2);
            if (error.isNotEmpty()) {
                throw std::runtime_error("failed to initialise JUCE audio output: " + error.toStdString());
            }
            audioDeviceInitialised_ = true;
        }
        activeAudioOutputName_ = currentAudioOutputDeviceChoice(deviceManager_).label();
    }

    void cycleAudioOutputDevice() {
        ensureAudioDeviceInitialised();
        const auto selected = selectNextAudioOutputDevice(deviceManager_);
        activeAudioOutputName_ = selected.label();
        previewStatus_ = "audio output " + activeAudioOutputName_;
    }

    const musicgraph::NoteEvent* selectedNote() const {
        if (selectedNoteId_.empty()) {
            return nullptr;
        }
        const auto note = std::find_if(model_.committedNotes.begin(), model_.committedNotes.end(), [&](const auto& candidate) {
            return candidate.id == selectedNoteId_;
        });
        return note == model_.committedNotes.end() ? nullptr : &*note;
    }

    std::string requireSelectedNoteId() const {
        if (const auto* note = selectedNote()) {
            return note->id;
        }
        throw std::runtime_error("select a committed note before editing");
    }

    const musicgraph::NoteEvent* selectedProposalNote() const {
        if (!selectedProposalNoteIndex_.has_value() || *selectedProposalNoteIndex_ >= model_.proposalNotes.size()) {
            return nullptr;
        }
        return &model_.proposalNotes[*selectedProposalNoteIndex_];
    }

    std::size_t requireSelectedProposalNoteIndex() const {
        if (selectedProposalNote() != nullptr) {
            return *selectedProposalNoteIndex_;
        }
        throw std::runtime_error("select a pending proposal note before editing");
    }

    void selectFirstCommittedNoteIfNeeded() {
        if (selectedNoteId_.empty() && !model_.committedNotes.empty()) {
            selectedNoteId_ = model_.committedNotes.front().id;
        }
    }

    void pruneSelectedMaterial() {
        if (selectedProposalNoteIndex_.has_value()) {
            if (selectedProposalNote() != nullptr) {
                selectedNoteId_.clear();
                return;
            }
            selectedProposalNoteIndex_.reset();
        }
        if (selectedNoteId_.empty()) {
            selectFirstCommittedNoteIfNeeded();
            return;
        }
        if (selectedNote() == nullptr) {
            selectedNoteId_.clear();
            selectFirstCommittedNoteIfNeeded();
        }
    }

    void moveSelectedNote(double deltaBeats) {
        musicgraph::moveNoteEvents(model_.project, {requireSelectedNoteId()}, deltaBeats);
        refreshViewModel(model_);
    }

    void replaceSelectedProposalNotes(std::vector<musicgraph::NoteEvent> notes) {
        ensureProposalInProject(model_);
        musicgraph::replaceProposalNotes(model_.project, model_.proposal->id, notes);
        model_.proposal->notes = std::move(notes);
        refreshViewModel(model_);
    }

    void moveSelectedMaterial(double deltaBeats) {
        if (selectedProposalNoteIndex_.has_value()) {
            editActiveProposalNote(model_, requireSelectedProposalNoteIndex(), 0, deltaBeats, 0.0);
        } else {
            moveSelectedNote(deltaBeats);
        }
    }

    void resizeSelectedMaterial(double deltaDurationBeats) {
        if (selectedProposalNoteIndex_.has_value()) {
            editActiveProposalNote(model_, requireSelectedProposalNoteIndex(), 0, 0.0, deltaDurationBeats);
        } else {
            resizeSelectedNote(deltaDurationBeats);
        }
    }

    void transposeSelectedMaterial(int semitones) {
        if (selectedProposalNoteIndex_.has_value()) {
            editActiveProposalNote(model_, requireSelectedProposalNoteIndex(), semitones, 0.0, 0.0);
        } else {
            transposeSelectedNote(semitones);
        }
    }

    void deleteSelectedProposalNote() {
        const auto index = requireSelectedProposalNoteIndex();
        if (model_.proposalNotes.size() <= 1) {
            throw std::runtime_error("cannot delete the last pending proposal note");
        }
        auto editedNotes = model_.proposalNotes;
        editedNotes.erase(editedNotes.begin() + static_cast<std::ptrdiff_t>(index));
        selectedProposalNoteIndex_.reset();
        replaceSelectedProposalNotes(std::move(editedNotes));
    }

    void partialAcceptSelectedProposalNote() {
        const auto index = requireSelectedProposalNoteIndex();
        partialAcceptActiveProposalNote(model_, index);
        selectedProposalNoteIndex_.reset();
    }

    void resizeSelectedNote(double deltaDurationBeats) {
        musicgraph::resizeNoteEvents(model_.project, {requireSelectedNoteId()}, deltaDurationBeats);
        refreshViewModel(model_);
    }

    void transposeSelectedNote(int semitones) {
        musicgraph::transposeNoteEvents(model_.project, {requireSelectedNoteId()}, semitones);
        refreshViewModel(model_);
    }

    void deleteSelectedNote() {
        musicgraph::deleteNoteEvent(model_.project, requireSelectedNoteId());
        refreshViewModel(model_);
    }

    void startPreviewPlayback(const PreviewAudioResult& preview, bool loop = false) {
        if (preview.buffer == nullptr) {
            throw std::runtime_error("preview render has no audio buffer");
        }
        ensureAudioDeviceStarted();
        sourcePlayer_.setSource(nullptr);
        activePreviewSource_ = std::make_unique<PreviewBufferAudioSource>(preview.buffer, loop);
        activeSnapshotLoopPlayback_ = false;
        activeSnapshotLoopKind_ = ActiveSnapshotLoopKind::None;
        activeSnapshotLoopMetronome_ = false;
        activeSnapshotLoopPluginPath_.clear();
        activeSnapshotLoopSf2Path_.clear();
        sourcePlayer_.setSource(activePreviewSource_.get());
    }

    void startSnapshotLoopPlayback(
        musicgraph::engine::LoopPlaybackSnapshot snapshot,
        double startBeat = -1.0,
        bool includeMetronome = false) {
        if (snapshot.notes.empty()) {
            throw std::runtime_error("snapshot loop playback has no scheduled notes");
        }
        ensureAudioDeviceStarted();
        sourcePlayer_.setSource(nullptr);
        activePreviewSource_ = std::make_unique<SnapshotLoopAudioSource>(std::move(snapshot), startBeat, includeMetronome);
        activeSnapshotLoopPlayback_ = true;
        activeSnapshotLoopKind_ = ActiveSnapshotLoopKind::Builtin;
        activeSnapshotLoopMetronome_ = includeMetronome;
        activeSnapshotLoopPluginPath_.clear();
        activeSnapshotLoopSf2Path_.clear();
        sourcePlayer_.setSource(activePreviewSource_.get());
    }

    void startVst3SnapshotLoopPlayback(
        musicgraph::engine::LoopPlaybackSnapshot snapshot,
        const std::string& pluginPath,
        double startBeat = -1.0) {
        if (snapshot.notes.empty()) {
            throw std::runtime_error("VST3 snapshot loop playback has no scheduled notes");
        }
        ensureAudioDeviceStarted();
        juce::String pluginName;
        auto plugin = loadVst3PluginForPreview(pluginPath, 44100.0, 512, pluginName);
        sourcePlayer_.setSource(nullptr);
        activePreviewSource_ = std::make_unique<Vst3SnapshotLoopAudioSource>(std::move(snapshot), std::move(plugin), startBeat);
        activeSnapshotLoopPlayback_ = true;
        activeSnapshotLoopKind_ = ActiveSnapshotLoopKind::Vst3;
        activeSnapshotLoopMetronome_ = false;
        activeSnapshotLoopPluginPath_ = pluginPath;
        activeSnapshotLoopSf2Path_.clear();
        sourcePlayer_.setSource(activePreviewSource_.get());
    }

    void startSf2SnapshotLoopPlayback(
        musicgraph::engine::LoopPlaybackSnapshot snapshot,
        const musicgraph::InstrumentCatalogItem& instrument,
        musicgraph::SoundFontPreset preset,
        double startBeat = -1.0) {
        if (snapshot.notes.empty()) {
            throw std::runtime_error("SF2 snapshot loop playback has no scheduled notes");
        }
        if (instrument.path.empty()) {
            throw std::runtime_error("SF2 snapshot loop playback requires a SoundFont path");
        }
        ensureAudioDeviceStarted();
        auto soundFont = musicgraph::engine::parseSoundFont(instrument.path);
        sourcePlayer_.setSource(nullptr);
        activePreviewSource_ = std::make_unique<Sf2SnapshotLoopAudioSource>(
            std::move(snapshot),
            std::move(soundFont),
            preset.bank,
            preset.preset,
            startBeat);
        activeSnapshotLoopPlayback_ = true;
        activeSnapshotLoopKind_ = ActiveSnapshotLoopKind::Sf2;
        activeSnapshotLoopMetronome_ = false;
        activeSnapshotLoopPluginPath_.clear();
        activeSnapshotLoopSf2Path_ = instrument.path;
        activeSnapshotLoopSf2Preset_ = preset;
        sourcePlayer_.setSource(activePreviewSource_.get());
    }

    void refreshActiveSnapshotLoopPlayback() {
        if (!activeSnapshotLoopPlayback_) {
            return;
        }
        if (!model_.activeLoopTransport.has_value()) {
            return;
        }
        if (model_.activeLoopTransport->sectionId != model_.section.id) {
            return;
        }
        auto stopActiveSnapshot = [&] {
            sourcePlayer_.setSource(nullptr);
            activePreviewSource_ = nullptr;
            activeSnapshotLoopPlayback_ = false;
            activeSnapshotLoopKind_ = ActiveSnapshotLoopKind::None;
            activeSnapshotLoopMetronome_ = false;
            activeSnapshotLoopPluginPath_.clear();
            activeSnapshotLoopSf2Path_.clear();
        };
        const auto snapshot = musicgraph::engine::createLoopPlaybackSnapshot(model_.project, model_.section.id);
        if (snapshot.notes.empty()) {
            stopActiveSnapshot();
            return;
        }
        if (activeSnapshotLoopKind_ == ActiveSnapshotLoopKind::Vst3) {
            auto trackSnapshot = musicgraph::engine::createLoopPlaybackSnapshot(model_.project, model_.section.id, model_.track.id);
            if (trackSnapshot.notes.empty()) {
                stopActiveSnapshot();
                return;
            }
            startVst3SnapshotLoopPlayback(
                std::move(trackSnapshot),
                activeSnapshotLoopPluginPath_,
                model_.activeLoopTransport->absoluteBeat);
        } else if (activeSnapshotLoopKind_ == ActiveSnapshotLoopKind::Sf2) {
            auto trackSnapshot = musicgraph::engine::createLoopPlaybackSnapshot(model_.project, model_.section.id, model_.track.id);
            if (trackSnapshot.notes.empty()) {
                stopActiveSnapshot();
                return;
            }
            auto instrument = sf2InstrumentForSelection(model_);
            if (!activeSnapshotLoopSf2Path_.empty()) {
                instrument.path = activeSnapshotLoopSf2Path_;
            }
            startSf2SnapshotLoopPlayback(
                std::move(trackSnapshot),
                instrument,
                activeSnapshotLoopSf2Preset_,
                model_.activeLoopTransport->absoluteBeat);
        } else {
            startSnapshotLoopPlayback(std::move(snapshot), model_.activeLoopTransport->absoluteBeat, activeSnapshotLoopMetronome_);
        }
    }

    void ensureAudioDeviceStarted() {
        ensureAudioDeviceInitialised();
        if (!audioDeviceStarted_) {
            deviceManager_.addAudioCallback(&sourcePlayer_);
            audioDeviceStarted_ = true;
        }
    }

    void drawTransport(juce::Graphics& g, juce::Rectangle<int> area) const {
        drawPanel(g, area, "Transport");
        auto content = area.reduced(12, 30);
        content.removeFromLeft(1140);
        g.setColour(juce::Colour::fromRGB(232, 236, 240));
        g.setFont(juce::FontOptions(13.0f));
        g.setColour(juce::Colour::fromRGB(172, 181, 190));
        const juce::String midiText = midiInputStarted_
            ? "  MIDI " + activeMidiInputName_
            : "  MIDI Off";
        const juce::String outputText = activeAudioOutputName_.isNotEmpty()
            ? "  Out " + activeAudioOutputName_
            : "  Out Default";
        const juce::String playheadText = model_.activeLoopTransport.has_value()
            ? "  Playhead " + formatBeat(model_.activeLoopTransport->cursorBeat)
            : "";
        g.drawText("Tempo " + juce::String(currentProjectTempoBpm(model_.project), 1)
                + "  Grid " + quantizeGridLabel(model_.gridSize)
                + "  Quantize Next  "
                + juce::String(model_.metronomeEnabled ? "Met On" : "Met Off")
                + "  Loop "
                + formatBeat(model_.section.loop.startBeat) + "-"
                + formatBeat(model_.section.loop.endBeat)
                + playheadText
                + outputText
                + midiText,
            content, juce::Justification::centredLeft);
    }

    void drawSectionLane(juce::Graphics& g, juce::Rectangle<int> area) const {
        drawPanel(g, area, "Sections");
        auto lane = area.reduced(12, 34);
        const int count = std::max(1, static_cast<int>(model_.project.sections.size()));
        const int width = std::max(90, lane.getWidth() / count);
        for (const auto& section : model_.project.sections) {
            auto cell = lane.removeFromLeft(width).reduced(0, 2);
            const bool selected = section.id == model_.section.id;
            g.setColour(selected ? juce::Colour::fromRGB(58, 86, 112) : juce::Colour::fromRGB(37, 42, 48));
            g.fillRoundedRectangle(cell.toFloat(), 5.0f);
            g.setColour(juce::Colour::fromRGB(229, 234, 238));
            g.setFont(juce::FontOptions(13.0f, selected ? juce::Font::bold : juce::Font::plain));
            g.drawText(juce::String(section.name) + "  " + juce::String(section.purpose), cell.reduced(10, 0), juce::Justification::centredLeft);
            lane.removeFromLeft(8);
        }
    }

    void drawTrackList(juce::Graphics& g, juce::Rectangle<int> area) const {
        drawPanel(g, area, "Tracks");
        auto list = area.reduced(10, 36);
        for (const auto& track : model_.project.tracks) {
            if (track.sectionId != model_.section.id) {
                continue;
            }
            auto row = list.removeFromTop(42).reduced(0, 2);
            const bool selected = track.id == model_.track.id;
            g.setColour(selected ? juce::Colour::fromRGB(67, 83, 72) : juce::Colour::fromRGB(35, 39, 44));
            g.fillRoundedRectangle(row.toFloat(), 5.0f);
            g.setColour(juce::Colour::fromRGB(229, 234, 238));
            g.setFont(juce::FontOptions(13.0f, selected ? juce::Font::bold : juce::Font::plain));
            juce::String trackFlags;
            trackFlags << (track.muted ? "M" : "-")
                << (track.soloed ? "S" : "-")
                << (track.recordArmed ? "R" : "-");
            g.drawText(trackFlags + "  " + juce::String(track.role) + "  " + juce::String(track.instrumentSlotId),
                row.reduced(9, 0),
                juce::Justification::centredLeft);
        }
    }

    juce::Rectangle<int> sectionLaneArea() const {
        auto bounds = getLocalBounds().reduced(14);
        bounds.removeFromTop(58);
        bounds.removeFromTop(10);
        return bounds.removeFromTop(74);
    }

    juce::Rectangle<int> trackListArea() const {
        auto bounds = getLocalBounds().reduced(14);
        bounds.removeFromTop(58);
        bounds.removeFromTop(10);
        bounds.removeFromTop(74);
        bounds.removeFromTop(10);
        bounds.removeFromRight(318);
        bounds.removeFromRight(10);
        auto left = bounds.removeFromLeft(238);
        return left.removeFromTop(bounds.getHeight() / 2 - 5);
    }

    void drawGraphPanel(juce::Graphics& g, juce::Rectangle<int> area) const {
        drawPanel(g, area, "Graph");
        auto text = area.reduced(12, 38);
        g.setColour(juce::Colour::fromRGB(180, 190, 199));
        g.setFont(juce::FontOptions(12.0f));
        for (const auto& line : currentStructurePanelLines(model_)) {
            if (text.getHeight() < 18) {
                break;
            }
            g.drawText(juce::String(line), text.removeFromTop(18), juce::Justification::centredLeft);
        }
    }

    void drawProposalPanel(juce::Graphics& g, juce::Rectangle<int> area) const {
        drawPanel(g, area, "Catalog / Proposal");
        auto text = area.reduced(12, 38);
        g.setColour(juce::Colour::fromRGB(180, 190, 199));
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(statusText(model_), text.removeFromTop(42), juce::Justification::topLeft);
        for (const auto& line : proposalReviewPanelLines(model_)) {
            if (text.getHeight() < 22) {
                break;
            }
            g.drawText(juce::String(line), text.removeFromTop(22), juce::Justification::centredLeft);
        }
        if (model_.catalogLoaded) {
            g.drawText("catalog " + juce::String(model_.catalog.summary.songs)
                    + " songs " + juce::String(model_.catalog.summary.sections)
                    + " sections " + juce::String(model_.catalog.summary.patterns)
                    + " patterns",
                text.removeFromTop(26),
                juce::Justification::centredLeft);
            if (!model_.catalog.songs.empty()) {
                const auto& song = model_.catalog.songs.front();
                g.drawText("source " + juce::String(song.label.empty() ? song.songId : song.label),
                    text.removeFromTop(26),
                    juce::Justification::centredLeft);
            }
        }
        if (model_.instrumentCatalogLoaded) {
            g.drawText("instruments " + juce::String(model_.instrumentCatalog.summary.total)
                    + " vst3 " + juce::String(model_.instrumentCatalog.summary.vst3)
                    + " sf2 " + juce::String(model_.instrumentCatalog.summary.sf2),
                text.removeFromTop(26),
                juce::Justification::centredLeft);
        }
        if (!model_.validationIssues.empty()) {
            g.setColour(juce::Colour::fromRGB(236, 172, 96));
            g.drawText("validation " + juce::String(model_.validationIssues.front()), text.removeFromTop(52), juce::Justification::topLeft);
        }
        g.setColour(juce::Colour::fromRGB(146, 156, 166));
        if (previewStatus_.isNotEmpty()) {
            g.drawText(previewStatus_, text.removeFromTop(24), juce::Justification::centredLeft);
        }
        const auto committed = selectedNote();
        const auto proposal = selectedProposalNote();
        juce::String selectionText = "select a piano-roll note to edit";
        if (proposal != nullptr && selectedProposalNoteIndex_.has_value()) {
            selectionText = "proposal note " + juce::String(static_cast<int>(*selectedProposalNoteIndex_ + 1))
                + " pitch " + juce::String(proposal->pitch)
                + (proposalNoteIsMuted(model_, *selectedProposalNoteIndex_) ? " muted" : "");
        } else if (committed != nullptr) {
            selectionText = "selected " + juce::String(committed->id) + " pitch " + juce::String(committed->pitch);
        }
        g.drawText(selectionText,
            text.removeFromBottom(70),
            juce::Justification::topLeft);
    }

    void drawPianoRoll(juce::Graphics& g, juce::Rectangle<int> area) const {
        drawPanel(g, area, "Piano Roll");
        auto roll = area.reduced(12, 38);
        g.setColour(juce::Colour::fromRGB(22, 24, 27));
        g.fillRect(roll);

        const double startBeat = model_.section.loop.startBeat;
        const double endBeat = std::max(model_.section.loop.endBeat, maxVisibleBeat());
        const double beatSpan = std::max(1.0, endBeat - startBeat);

        g.setColour(juce::Colour::fromRGB(43, 48, 54));
        for (int beat = static_cast<int>(std::floor(startBeat)); beat <= static_cast<int>(std::ceil(endBeat)); ++beat) {
            const float x = roll.getX() + static_cast<float>((beat - startBeat) / beatSpan * roll.getWidth());
            g.drawVerticalLine(static_cast<int>(std::round(x)), static_cast<float>(roll.getY()), static_cast<float>(roll.getBottom()));
        }
        for (int row = 0; row <= 12; ++row) {
            const int y = roll.getY() + row * roll.getHeight() / 12;
            g.drawHorizontalLine(y, static_cast<float>(roll.getX()), static_cast<float>(roll.getRight()));
        }

        const auto [loopStartX, loopEndX] = pianoRollLoopBoundaryXs(roll, model_.section, beatSpan);
        g.setColour(juce::Colour::fromRGB(230, 235, 239));
        g.drawVerticalLine(static_cast<int>(std::round(loopStartX)), static_cast<float>(roll.getY()), static_cast<float>(roll.getBottom()));
        g.setColour(juce::Colour::fromRGB(118, 132, 146));
        g.drawVerticalLine(static_cast<int>(std::round(loopEndX)), static_cast<float>(roll.getY()), static_cast<float>(roll.getBottom()));
        if (model_.activeLoopTransport.has_value()) {
            const float playheadX = pianoRollPlayheadX(roll, model_, beatSpan);
            g.setColour(juce::Colour::fromRGB(236, 172, 96));
            g.drawVerticalLine(static_cast<int>(std::round(playheadX)), static_cast<float>(roll.getY()), static_cast<float>(roll.getBottom()));
        }

        for (const auto& note : model_.committedNotes) {
            drawNote(g, roll, note, startBeat, beatSpan, juce::Colour::fromRGB(79, 149, 210), false, note.id == selectedNoteId_);
        }
        for (std::size_t noteIndex = 0; noteIndex < model_.proposalNotes.size(); ++noteIndex) {
            const auto colour = proposalNoteIsMuted(model_, noteIndex)
                ? juce::Colour::fromRGB(121, 108, 72)
                : juce::Colour::fromRGB(224, 190, 69);
            drawNote(g, roll, model_.proposalNotes[noteIndex], startBeat, beatSpan, colour,
                true, selectedProposalNoteIndex_.has_value() && *selectedProposalNoteIndex_ == noteIndex);
        }
    }

    juce::Rectangle<int> pianoRollArea() const {
        auto bounds = getLocalBounds().reduced(14);
        bounds.removeFromTop(58);
        bounds.removeFromTop(10);
        bounds.removeFromTop(74);
        bounds.removeFromTop(10);
        bounds.removeFromRight(318);
        bounds.removeFromRight(10);
        bounds.removeFromLeft(238);
        bounds.removeFromLeft(10);
        return bounds;
    }

    juce::Rectangle<int> pianoRollContentArea() const {
        return pianoRollArea().reduced(12, 38);
    }

    double maxVisibleBeat() const {
        double maxBeat = model_.section.loop.endBeat;
        auto include = [&](const musicgraph::NoteEvent& note) {
            maxBeat = std::max(maxBeat, note.startBeat + note.durationBeats);
        };
        for (const auto& note : model_.committedNotes) {
            include(note);
        }
        for (const auto& note : model_.proposalNotes) {
            include(note);
        }
        return maxBeat;
    }

    void drawNote(
        juce::Graphics& g,
        juce::Rectangle<int> roll,
        const musicgraph::NoteEvent& note,
        double startBeat,
        double beatSpan,
        juce::Colour colour,
        bool proposal,
        bool selected) const {
        auto rect = noteRectangle(note, roll, startBeat, beatSpan);
        if (rect.isEmpty()) {
            return;
        }
        g.setColour(colour.withAlpha(proposal ? 0.75f : 0.9f));
        g.fillRoundedRectangle(rect, 3.0f);
        g.setColour(selected ? juce::Colour::fromRGB(255, 255, 255)
            : proposal ? juce::Colour::fromRGB(255, 236, 138)
            : juce::Colour::fromRGB(178, 216, 247));
        if (proposal) {
            drawDashedRectangle(g, rect);
        } else {
            g.drawRoundedRectangle(rect, 3.0f, selected ? 2.0f : 1.0f);
        }
    }

    juce::Rectangle<float> noteRectangle(
        const musicgraph::NoteEvent& note,
        juce::Rectangle<int> roll,
        double startBeat,
        double beatSpan) const {
        const int minPitch = 36;
        const int maxPitch = 84;
        const int clampedPitch = std::clamp(note.pitch, minPitch, maxPitch);
        const float x = roll.getX() + static_cast<float>((note.startBeat - startBeat) / beatSpan * roll.getWidth());
        const float w = std::max(7.0f, static_cast<float>(note.durationBeats / beatSpan * roll.getWidth()));
        const float pitchRatio = static_cast<float>(clampedPitch - minPitch) / static_cast<float>(maxPitch - minPitch);
        const float y = roll.getBottom() - pitchRatio * roll.getHeight() - 10.0f;
        juce::Rectangle<float> rect(x, y, w, 10.0f);
        return rect.getIntersection(roll.toFloat());
    }

    DawViewModel model_;
    juce::TextButton playButton_;
    juce::TextButton stopButton_;
    juce::TextButton recordButton_;
    juce::TextButton metronomeButton_;
    juce::TextButton midiInputButton_;
    juce::TextButton audioOutputButton_;
    juce::TextButton saveProjectButton_;
    juce::TextButton loadProjectButton_;
    juce::TextButton addSectionButton_;
    juce::TextButton duplicateSectionButton_;
    juce::TextButton addRoleTrackButton_;
    juce::TextButton updateLoopButton_;
    juce::TextButton sectionPurposeButton_;
    juce::TextButton loopPolicyButton_;
    juce::TextButton sectionFamilyButton_;
    juce::TextButton variationFamilyButton_;
    juce::TextButton patternCollectionButton_;
    juce::TextButton callResponseButton_;
    juce::TextButton assetManifestButton_;
    juce::TextButton skeletonFunctionButton_;
    juce::TextButton tempoButton_;
    juce::TextButton gridButton_;
    juce::TextButton instrumentButton_;
    juce::TextButton takeLaneButton_;
    juce::TextButton promoteClipButton_;
    juce::TextButton exportMidiButton_;
    juce::TextButton undoButton_;
    juce::TextButton redoButton_;
    juce::TextButton loadButton_;
    juce::TextButton auditionButton_;
    juce::TextButton soloAuditionButton_;
    juce::TextButton muteProposalButton_;
    juce::TextButton acceptButton_;
    juce::TextButton rejectButton_;
    juce::TextButton partialButton_;
    juce::TextButton transposeButton_;
    juce::TextButton previewButton_;
    juce::TextButton exportButton_;
    juce::String previewStatus_;
    juce::AudioDeviceManager deviceManager_;
    juce::AudioSourcePlayer sourcePlayer_;
    std::unique_ptr<juce::AudioSource> activePreviewSource_;
    bool activeSnapshotLoopPlayback_ = false;
    ActiveSnapshotLoopKind activeSnapshotLoopKind_ = ActiveSnapshotLoopKind::None;
    bool activeSnapshotLoopMetronome_ = false;
    double lastTransportTimerMs_ = 0.0;
    std::string activeSnapshotLoopPluginPath_;
    std::string activeSnapshotLoopSf2Path_;
    musicgraph::SoundFontPreset activeSnapshotLoopSf2Preset_;
    AppMidiQueue midiInputQueue_;
    AppMidiQueue midiMonitorQueue_;
    AppMidiInputCallback midiInputCallback_{midiInputQueue_, midiMonitorQueue_};
    musicgraph::engine::MidiRawNoteCommitter midiCommitter_;
    musicgraph::ProjectHistory history_;
    std::string selectedNoteId_;
    std::optional<std::size_t> selectedProposalNoteIndex_;
    PianoRollDragState pianoRollDrag_;
    juce::String activeMidiInputId_;
    juce::String activeMidiInputName_;
    juce::String activeAudioOutputName_;
    bool audioDeviceInitialised_ = false;
    bool audioDeviceStarted_ = false;
    bool midiInputStarted_ = false;
};

class MusicGraphApplication final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "MusicGraphDAW"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& commandLine) override {
        try {
            auto options = parseOptions(juce::StringArray::fromTokens(commandLine, true));
            auto model = loadViewModel(options);
            if (options.smoke) {
                applySmokeActions(model, options);
                setApplicationReturnValue(viewModelIsUsableForSmoke(model, options) ? 0 : 1);
                quit();
                return;
            }

            mainWindow_ = std::make_unique<MainWindow>(getApplicationName(), std::move(model));
        } catch (const std::exception& error) {
            std::cerr << "musicgraph_juce_app error: " << error.what() << "\n";
            setApplicationReturnValue(1);
            quit();
        }
    }

    void shutdown() override {
        mainWindow_ = nullptr;
    }

    void systemRequestedQuit() override {
        quit();
    }

    void anotherInstanceStarted(const juce::String&) override {}

private:
    class MainWindow final : public juce::DocumentWindow {
    public:
        MainWindow(juce::String name, DawViewModel model)
            : DocumentWindow(
                std::move(name),
                juce::Colour::fromRGB(18, 20, 23),
                DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(std::move(model)), true);
            centreWithSize(getWidth(), getHeight());
            setResizable(true, true);
            setVisible(true);
        }

        void closeButtonPressed() override {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

    std::unique_ptr<MainWindow> mainWindow_;
};

} // namespace

START_JUCE_APPLICATION(MusicGraphApplication)
