#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace musicgraph {

enum class EndpointKind {
    Song,
    CompleteSong,
    Section,
    SubsectionSkeleton,
    InstrumentRole,
    Clip,
    CanonicalPattern,
    PatternInstance,
    SectionFamily,
    VariationFamily,
    CallResponseGroup,
    PatternCollection,
    Note,
    Proposal,
    CatalogSource
};

enum class EdgeType {
    Contains,
    Instantiates,
    RepetitionOf,
    VariationOf,
    SimplificationOf,
    RhythmicVariationOf,
    BelongsToFamily,
    DerivedFromProposal,
    ImportedFrom
};

enum class MaterialRole {
    SongRoot,
    NewMaterial,
    CanonicalReuse,
    Repetition,
    Variation,
    RhythmicVariation,
    Simplification,
    LinkedDerivation
};

enum class ProposalStatus {
    Pending,
    Auditioned,
    Accepted,
    Rejected,
    PartiallyAccepted
};

struct LoopRange {
    double startBeat = 0.0;
    double endBeat = 0.0;
};

struct SectionRange {
    std::string id;
    double startBeat = 0.0;
    double endBeat = 0.0;
};

struct ProjectMetadata {
    std::string schemaVersion = "musicgraph-project/v1";
    std::string projectId;
    std::string title;
};

struct TempoMapEntry {
    double beat = 0.0;
    double bpm = 120.0;
};

struct TimeSignatureMapEntry {
    double beat = 0.0;
    int numerator = 4;
    int denominator = 4;
};

struct KeyMapEntry {
    double beat = 0.0;
    std::string root = "C";
    std::string mode = "major";
};

struct QuantizedNote {
    double rawNoteOnBeat = 0.0;
    double rawNoteOffBeat = 0.0;
    double committedStartBeat = 0.0;
    double committedDurationBeats = 0.0;
    double committedEndBeat = 0.0;
    bool wrappedToLoopStart = false;
};

struct ScheduledNote {
    std::string trackId;
    std::string clipId;
    std::string noteId;
    int pitch = 60;
    int velocity = 100;
    double startBeat = 0.0;
    double durationBeats = 0.25;
    double triggerOffsetBeats = 0.0;
};

struct QuantizedMonitorNote {
    std::string trackId;
    int pitch = 60;
    int velocity = 100;
    double rawAbsoluteBeat = 0.0;
    double scheduledBeat = 0.0;
    double scheduledAbsoluteBeat = 0.0;
    double triggerOffsetBeats = 0.0;
};

struct LoopTransport {
    std::string sectionId;
    std::string trackId;
    double cursorBeat = 0.0;
    double absoluteBeat = 0.0;
    double gridSize = 0.25;
    bool loopEnabled = true;
    bool overdubEnabled = true;
};

struct LoopTransportAdvance {
    double previousBeat = 0.0;
    double currentBeat = 0.0;
    bool wrapped = false;
    std::vector<ScheduledNote> scheduledNotes;
};

struct NoteEvent {
    std::string id;
    int pitch = 60;
    int velocity = 100;
    double startBeat = 0.0;
    double durationBeats = 0.25;
    std::string source;
    std::vector<std::string> provenanceIds;
    std::vector<std::string> rawPerformanceEventIds;
};

struct RawPerformanceEvent {
    std::string id;
    std::string type;
    double beat = 0.0;
    int pitch = 60;
    int velocity = 0;
};

struct RelationshipEdge {
    std::string id;
    EdgeType type = EdgeType::Contains;
    EndpointKind sourceKind = EndpointKind::CompleteSong;
    std::string sourceId;
    EndpointKind targetKind = EndpointKind::Section;
    std::string targetId;
    std::optional<std::size_t> orderIndex;
    std::vector<std::size_t> orderPath;
    std::string evidence;
};

struct PatternInstance {
    std::string id;
    std::string canonicalPatternId;
    MaterialRole materialRole = MaterialRole::NewMaterial;
    std::vector<std::size_t> orderPath;
};

struct SubsectionSkeleton {
    std::string id;
    std::string sectionId;
    std::string function;
};

struct CanonicalPattern {
    std::string id;
    std::string name;
    std::string instrumentRole;
    std::string sourceCatalogId;
};

struct PatternCollection {
    std::string id;
    std::string name;
};

struct SectionFamily {
    std::string id;
    std::string name;
    std::string purpose;
    std::string mode;
};

struct VariationFamily {
    std::string id;
    std::string name;
    std::string variationType;
};

struct CallResponseGroup {
    std::string id;
    std::string name;
};

struct CatalogSource {
    std::string id;
    std::string path;
    std::string schemaVersion;
};

struct ProposalCatalogEvidence {
    std::string songId;
    std::string label;
    std::string sectionPatternId;
    std::string sectionPurpose;
    std::string role;
    std::string reason;
};

struct Proposal {
    std::string id;
    ProposalStatus status = ProposalStatus::Pending;
    std::string sectionId;
    std::string instrumentRole;
    std::string trackId;
    std::vector<NoteEvent> notes;
    std::string prompt;
    std::string rationale;
    std::vector<ProposalCatalogEvidence> catalogEvidence;
};

struct AcceptedProposal {
    std::string proposalId;
    std::vector<NoteEvent> committedNotes;
};

struct ImportSummary {
    int songs = 0;
    int sections = 0;
    int patterns = 0;
    int patternInstances = 0;
    int relationships = 0;
    int collections = 0;
};

struct CatalogFacetCount {
    std::string name;
    int count = 0;
};

struct CatalogSectionPreview {
    std::string id;
    std::string name;
    std::string sectionPurpose;
    std::string loopPolicy;
    std::string sectionFamilyId;
    std::string sectionFamilyMode;
    std::string sectionSkeletonId;
    std::vector<std::string> roleAssetLabels;
};

struct CatalogRhythmicFingerprintPreview {
    bool present = false;
    int noteCount = 0;
    int spanTicks = 0;
    int totalDurationTicks = 0;
    int smallestGridTicks = 0;
    std::vector<int> uniqueDurationTicks;
    std::map<std::string, int> durationTickCounts;
    std::vector<int> onsetIntervalTicks;
};

struct CatalogPatternPreview {
    std::string id;
    std::string name;
    std::string primitiveType;
    std::string containerKind;
    std::string sectionPurpose;
    std::string subsectionFunction;
    std::string loopPolicy;
    std::vector<std::string> orderedChildPatternIds;
    int harmonicNoteCount = 0;
    int bassPitchClass = -1;
    int strongestPitchClass = -1;
    CatalogRhythmicFingerprintPreview rhythmicFingerprint;
};

struct CatalogPatternInstancePreview {
    std::string id;
    std::string sourcePatternId;
    std::string canonicalPatternId;
    std::string materialRole;
    std::string primitiveType;
    std::vector<std::size_t> orderPath;
};

struct CatalogRelationshipPreview {
    std::string edgeType;
    std::string oldType;
    std::string sourceId;
    std::string targetId;
    std::string scope;
    std::string label;
};

struct CatalogSourceSettingsPreview {
    std::string settingsPath;
    bool exists = false;
    std::string title;
    std::string scale;
    std::string copyMode;
    std::string snapMode;
    int patternCount = 0;
};

struct CatalogSongPreview {
    std::string songId;
    std::string label;
    int sections = 0;
    int patterns = 0;
    int patternInstances = 0;
    int relationships = 0;
    int collections = 0;
    std::vector<CatalogSectionPreview> sectionPlans;
    std::vector<CatalogPatternPreview> patternDetails;
    std::vector<CatalogPatternInstancePreview> patternInstanceDetails;
    std::vector<CatalogRelationshipPreview> relationshipEdges;
    std::vector<CatalogSourceSettingsPreview> sourceSettingsRefs;
};

struct CatalogPreview {
    std::string schemaVersion;
    std::string source;
    ImportSummary summary;
    std::vector<CatalogFacetCount> relationshipTypes;
    std::vector<CatalogFacetCount> sectionPurposes;
    std::vector<CatalogFacetCount> subsectionFunctions;
    std::vector<CatalogSongPreview> songs;
};

struct SoundFontPreset {
    std::string name;
    int bank = 0;
    int preset = 0;
};

struct InstrumentCatalogItem {
    std::string id;
    std::string kind;
    std::string name;
    std::string pluginFormat;
    std::string path;
    bool available = false;
    int sf2PresetCount = 0;
    std::vector<SoundFontPreset> sf2Presets;
    std::vector<std::string> warnings;
};

struct InstrumentCatalogSummary {
    int total = 0;
    int builtin = 0;
    int vst3 = 0;
    int sf2 = 0;
};

struct InstrumentCatalogPreview {
    std::string schemaVersion;
    InstrumentCatalogSummary summary;
    std::vector<std::string> vst3Roots;
    std::vector<std::string> sf2Roots;
    std::vector<InstrumentCatalogItem> instruments;
};

struct Section {
    std::string id;
    std::string name;
    std::string purpose;
    LoopRange loop;
    std::string loopPolicy = "loop";
};

struct SectionAssetRequirement {
    std::string trackId;
    std::string role;
    std::string label;
    bool required = true;
};

struct SectionAssetManifest {
    std::string sectionId;
    std::vector<SectionAssetRequirement> roleAssets;
};

struct InstrumentRoleTrack {
    std::string id;
    std::string sectionId;
    std::string role;
    std::string instrumentSlotId;
    bool muted = false;
    bool soloed = false;
    bool recordArmed = true;
};

struct TakeLane {
    std::string id;
    std::string name;
    bool active = false;
    std::vector<NoteEvent> notes;
};

struct Clip {
    std::string id;
    std::string sectionId;
    std::string trackId;
    std::vector<NoteEvent> notes;
    std::vector<TakeLane> takeLanes;
};

struct CommandLogEntry {
    std::string id;
    std::string type;
    std::string summary;
};

struct ProjectState {
    ProjectMetadata metadata;
    std::string completeSongId;
    std::vector<TempoMapEntry> tempoMap;
    std::vector<TimeSignatureMapEntry> timeSignatureMap;
    std::vector<KeyMapEntry> keyMap;
    std::vector<RawPerformanceEvent> rawPerformanceEvents;
    std::vector<CatalogSource> catalogSources;
    std::vector<Section> sections;
    std::vector<SectionAssetManifest> sectionAssetManifests;
    std::vector<SubsectionSkeleton> subsectionSkeletons;
    std::vector<InstrumentRoleTrack> tracks;
    std::vector<Clip> clips;
    std::vector<CanonicalPattern> canonicalPatterns;
    std::vector<PatternInstance> patternInstances;
    std::vector<PatternCollection> patternCollections;
    std::vector<SectionFamily> sectionFamilies;
    std::vector<VariationFamily> variationFamilies;
    std::vector<CallResponseGroup> callResponseGroups;
    std::vector<RelationshipEdge> relationships;
    std::vector<Proposal> proposals;
    std::vector<CommandLogEntry> commandLog;
};

struct ProjectHistory {
    std::vector<std::string> undoStates;
    std::vector<std::string> redoStates;
};

struct VariationFamilySummary {
    std::string id;
    std::string name;
    std::string variationType;
};

struct PatternCollectionSummary {
    std::string id;
    std::string name;
};

struct CallResponseGroupSummary {
    std::string id;
    std::string name;
};

struct ValidationIssue {
    std::string message;
};

struct ProjectGraphInspection {
    int sectionCount = 0;
    int subsectionSkeletonCount = 0;
    int trackCount = 0;
    int clipCount = 0;
    int noteCount = 0;
    int canonicalPatternCount = 0;
    int patternInstanceCount = 0;
    int patternCollectionCount = 0;
    int sectionFamilyCount = 0;
    int variationFamilyCount = 0;
    int callResponseGroupCount = 0;
    int proposalCount = 0;
    int containsEdgeCount = 0;
    int repetitionEdgeCount = 0;
    int variationEdgeCount = 0;
    int rhythmicVariationEdgeCount = 0;
    int simplificationEdgeCount = 0;
    int importedFromEdgeCount = 0;
    int proposalProvenanceEdgeCount = 0;
    std::string currentSectionId;
    std::string currentSectionName;
    std::string currentSectionPurpose;
    std::string currentSectionLoopPolicy;
    std::string currentSectionFamilyId;
    std::string currentSectionFamilyName;
    std::string currentSectionFamilyMode;
    int currentSectionAssetCount = 0;
    int currentSectionSkeletonCount = 0;
    int currentSectionTrackCount = 0;
    int currentSectionClipCount = 0;
    int currentSectionNoteCount = 0;
    int currentSectionPatternInstanceCount = 0;
    std::string currentTrackId;
    std::string currentTrackRole;
    std::string currentTrackSubsectionSkeletonId;
    std::string currentTrackSubsectionSkeletonFunction;
    int currentTrackNoteCount = 0;
    int currentTrackPatternInstanceCount = 0;
    std::vector<std::string> currentTrackCanonicalPatternIds;
    std::vector<VariationFamilySummary> currentTrackVariationFamilies;
    std::vector<PatternCollectionSummary> currentTrackPatternCollections;
    std::vector<CallResponseGroupSummary> currentTrackCallResponseGroups;
};

constexpr double kBeatEpsilon = 0.0000001;

double nextGridBeat(double rawBeat, double gridSize, LoopRange loop);
QuantizedNote quantizeRecordedNote(double rawNoteOnBeat, double rawNoteOffBeat, double gridSize, LoopRange loop);
std::vector<QuantizedNote> splitOrWrapAcrossLoop(const QuantizedNote& note, LoopRange loop);

std::vector<ValidationIssue> validateRelationshipEdge(const RelationshipEdge& edge);
std::vector<ValidationIssue> validateSiblingOrder(const std::vector<RelationshipEdge>& edges, const std::string& parentId);
std::vector<ValidationIssue> validateSectionRanges(const std::vector<SectionRange>& sections);

AcceptedProposal acceptProposal(const Proposal& proposal);
ProjectState createNewSongProject(const std::string& projectId, const std::string& title);
ProjectState createCheckpointProject();
std::vector<ValidationIssue> validateProjectState(const ProjectState& project);
ProjectGraphInspection inspectProjectGraph(const ProjectState& project, const std::string& sectionId, const std::string& trackId);
LoopTransport createLoopTransport(const ProjectState& project, const std::string& sectionId, const std::string& trackId,
    double gridSize);
LoopTransportAdvance advanceLoopTransport(const ProjectState& project, LoopTransport& transport, double elapsedBeats);
QuantizedMonitorNote scheduleQuantizedMonitorNote(const ProjectState& project, const LoopTransport& transport,
    int pitch, int velocity, double rawNoteOnAbsoluteBeat);
NoteEvent recordLoopTransportMidiNote(ProjectState& project, const LoopTransport& transport,
    int pitch, int velocity, double rawNoteOnAbsoluteBeat, double rawNoteOffAbsoluteBeat);
RawPerformanceEvent captureRawPerformanceEvent(ProjectState& project, const std::string& type,
    double beat, int pitch, int velocity);
NoteEvent recordQuantizedMidiNoteFromRawEvents(ProjectState& project, const std::string& sectionId, const std::string& trackId,
    int pitch, int velocity, const std::string& rawNoteOnEventId, const std::string& rawNoteOffEventId, double gridSize);
void addSectionToProject(ProjectState& project, const Section& section);
Section duplicateSectionAsVariation(ProjectState& project, const std::string& sourceSectionId, const Section& section);
void addRoleTrackToSection(ProjectState& project, const std::string& sectionId, const std::string& skeletonId,
    const std::string& skeletonFunction, const InstrumentRoleTrack& track, const Clip& clip);
void assignTrackInstrumentSlot(ProjectState& project, const std::string& trackId, const std::string& instrumentSlotId);
void assignTrackInstrumentSlot(ProjectState& project, const std::string& trackId, const std::string& instrumentSlotId,
    const InstrumentCatalogPreview& instrumentCatalog);
void setTrackMuted(ProjectState& project, const std::string& trackId, bool muted);
void setTrackSoloed(ProjectState& project, const std::string& trackId, bool soloed);
void setTrackRecordArmed(ProjectState& project, const std::string& trackId, bool recordArmed);
bool trackIsAudibleForSection(const ProjectState& project, const InstrumentRoleTrack& track);
TempoMapEntry updateProjectTempoAtBeat(ProjectState& project, double beat, double bpm);
void updateSectionPurpose(ProjectState& project, const std::string& sectionId, const std::string& purpose);
void updateSectionLoopPolicy(ProjectState& project, const std::string& sectionId, const std::string& loopPolicy);
void updateSectionFamily(ProjectState& project, const std::string& sectionId, const SectionFamily& family);
void updateSectionAssetManifest(ProjectState& project, const SectionAssetManifest& manifest);
void updateSubsectionSkeletonFunction(ProjectState& project, const std::string& skeletonId, const std::string& function);
void updateSubsectionSkeletonCallResponseGroup(ProjectState& project, const std::string& skeletonId, const CallResponseGroup& group);
void updateCanonicalPatternVariationFamily(ProjectState& project, const std::string& canonicalPatternId, const VariationFamily& family);
void updateCanonicalPatternCollection(ProjectState& project, const std::string& canonicalPatternId, const PatternCollection& collection);
void updateSectionLoop(ProjectState& project, const std::string& sectionId, LoopRange loop);
std::vector<ScheduledNote> scheduledNotesForLoopWindow(const ProjectState& project, const std::string& sectionId,
    double windowStartBeat, double windowEndBeat);
std::vector<ScheduledNote> scheduledProposalNotesForLoopWindow(const ProjectState& project, const std::string& proposalId,
    double windowStartBeat, double windowEndBeat);
PatternInstance promoteClipNotesToCanonicalPattern(ProjectState& project, const std::string& clipId,
    const std::string& canonicalPatternId, const std::string& patternInstanceId, const std::string& patternName);
TakeLane createTakeLaneFromClip(ProjectState& project, const std::string& clipId,
    const std::string& takeLaneId, const std::string& takeLaneName);
void setActiveTakeLane(ProjectState& project, const std::string& clipId, const std::string& takeLaneId);
NoteEvent drawNoteIntoClip(ProjectState& project, const std::string& sectionId, const std::string& trackId,
    int pitch, int velocity, double startBeat, double durationBeats);
NoteEvent recordQuantizedMidiNote(ProjectState& project, const std::string& sectionId, const std::string& trackId,
    int pitch, int velocity, double rawNoteOnBeat, double rawNoteOffBeat, double gridSize);
void updateNoteEvent(ProjectState& project, const std::string& noteId, int pitch, int velocity,
    double startBeat, double durationBeats);
void moveNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds, double deltaBeats);
void resizeNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds, double deltaDurationBeats);
void transposeNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds, int semitones);
void deleteNoteEvent(ProjectState& project, const std::string& noteId);
void deleteNoteEvents(ProjectState& project, const std::vector<std::string>& noteIds);
void addPendingProposal(ProjectState& project, const Proposal& proposal);
void validatePendingProposalImport(const ProjectState& project, const Proposal& proposal,
    const std::string& expectedSectionId, const std::string& expectedTrackId, const std::string& expectedInstrumentRole);
void auditionProposal(ProjectState& project, const std::string& proposalId);
void rejectProposal(ProjectState& project, const std::string& proposalId);
void replaceProposalNotes(ProjectState& project, const std::string& proposalId, const std::vector<NoteEvent>& notes);
AcceptedProposal acceptProposalNotesIntoProject(ProjectState& project, const std::string& proposalId, const std::vector<std::size_t>& noteIndices);
AcceptedProposal acceptProposalIntoProject(ProjectState& project, const std::string& proposalId);

std::string serializeProjectMetadata(const ProjectMetadata& metadata);
ProjectMetadata parseProjectMetadata(const std::string& serialized);
Proposal parseProposalJson(const std::string& serialized);
std::vector<std::string> validateProposalCatalogEvidenceAgainstContextJson(
    const Proposal& proposal,
    const std::string& serializedContext);
CatalogPreview parseCatalogPreviewJson(const std::string& serialized);
InstrumentCatalogPreview parseInstrumentCatalogJson(const std::string& serialized);
ProjectState parseProjectGraphJson(const std::string& serialized);
std::string serializeProposalContextJson(const ProjectState& project, const std::string& prompt,
    const std::string& sectionId, const std::string& trackId);
std::string serializeProposalContextJson(const ProjectState& project, const std::string& prompt,
    const std::string& sectionId, const std::string& trackId, const CatalogPreview& catalog);
std::vector<std::uint8_t> exportProjectToMidiFile(const ProjectState& project, int ticksPerQuarter = 480);
std::string serializeProjectState(const ProjectState& project);
ProjectState parseProjectState(const std::string& serialized);
void captureUndoState(ProjectHistory& history, const ProjectState& project);
bool undoProjectState(ProjectState& project, ProjectHistory& history);
bool redoProjectState(ProjectState& project, ProjectHistory& history);

std::string toString(EndpointKind kind);
std::string toString(EdgeType type);
std::string toString(MaterialRole role);
std::string toString(ProposalStatus status);

} // namespace musicgraph
