#include "domain/musicgraph.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace musicgraph;

namespace {

bool near(double a, double b) {
    return std::abs(a - b) < 0.000001;
}

std::uint16_t readU16(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return static_cast<std::uint16_t>((data.at(offset) << 8) | data.at(offset + 1));
}

std::uint32_t readU32(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return (static_cast<std::uint32_t>(data.at(offset)) << 24)
        | (static_cast<std::uint32_t>(data.at(offset + 1)) << 16)
        | (static_cast<std::uint32_t>(data.at(offset + 2)) << 8)
        | static_cast<std::uint32_t>(data.at(offset + 3));
}

bool containsBytes(const std::vector<std::uint8_t>& data, const std::vector<std::uint8_t>& expected) {
    return std::search(data.begin(), data.end(), expected.begin(), expected.end()) != data.end();
}

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error("check failed at line " + std::to_string(line) + ": " + expression);
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void testNextGridPolicy() {
    LoopRange loop{0.0, 4.0};

    CHECK(near(nextGridBeat(1.0, 0.25, loop), 1.0));
    CHECK(near(nextGridBeat(1.01, 0.25, loop), 1.25));
    CHECK(near(nextGridBeat(3.99, 0.25, loop), 0.0));

    auto note = quantizeRecordedNote(1.01, 1.37, 0.25, loop);
    CHECK(near(note.committedStartBeat, 1.25));
    CHECK(near(note.committedDurationBeats, 0.25));
    CHECK(near(note.committedEndBeat, 1.5));
}

void testLoopSplitAndWrap() {
    LoopRange loop{0.0, 4.0};
    auto note = quantizeRecordedNote(3.70, 4.35, 0.25, loop);
    auto parts = splitOrWrapAcrossLoop(note, loop);

    CHECK(parts.size() == 2);
    CHECK(near(parts[0].committedStartBeat, 3.75));
    CHECK(near(parts[0].committedEndBeat, 4.0));
    CHECK(parts[1].wrappedToLoopStart);
    CHECK(near(parts[1].committedStartBeat, 0.0));

    QuantizedNote longNote{
        3.75,
        12.25,
        3.75,
        8.5,
        12.25,
        false
    };
    auto longParts = splitOrWrapAcrossLoop(longNote, loop);
    CHECK(longParts.size() == 4);
    CHECK(near(longParts[0].committedStartBeat, 3.75));
    CHECK(near(longParts[0].committedEndBeat, 4.0));
    CHECK(near(longParts[1].committedStartBeat, 0.0));
    CHECK(near(longParts[1].committedEndBeat, 4.0));
    CHECK(near(longParts[2].committedStartBeat, 0.0));
    CHECK(near(longParts[2].committedEndBeat, 4.0));
    CHECK(near(longParts[3].committedStartBeat, 0.0));
    CHECK(near(longParts[3].committedEndBeat, 0.25));
    for (const auto& part : longParts) {
        CHECK(part.committedStartBeat >= loop.startBeat - 0.000001);
        CHECK(part.committedEndBeat <= loop.endBeat + 0.000001);
    }
}

void testRelationshipValidation() {
    RelationshipEdge contains{
        "edge:contains:root:a",
        EdgeType::Contains,
        EndpointKind::CompleteSong,
        "song-root:new-song",
        EndpointKind::Section,
        "section:a",
        0,
        {0},
        "authored"
    };
    CHECK(validateRelationshipEdge(contains).empty());

    RelationshipEdge variation{
        "edge:variation-of:1",
        EdgeType::VariationOf,
        EndpointKind::CanonicalPattern,
        "pattern:bass-a-prime",
        EndpointKind::CanonicalPattern,
        "pattern:bass-a",
        std::nullopt,
        {},
        "accepted_user_label"
    };
    CHECK(validateRelationshipEdge(variation).empty());

    RelationshipEdge repetition{
        "edge:repetition-of:1",
        EdgeType::RepetitionOf,
        EndpointKind::PatternInstance,
        "pattern-instance:bass-a-repeat",
        EndpointKind::CanonicalPattern,
        "pattern:bass-a",
        std::nullopt,
        {},
        "authored"
    };
    CHECK(validateRelationshipEdge(repetition).empty());

    RelationshipEdge canonicalRepetition = repetition;
    canonicalRepetition.sourceKind = EndpointKind::CanonicalPattern;
    canonicalRepetition.sourceId = "pattern:bass-a-repeat";
    CHECK(validateRelationshipEdge(canonicalRepetition).empty());

    RelationshipEdge invalidRepetition = repetition;
    invalidRepetition.targetKind = EndpointKind::Note;
    invalidRepetition.targetId = "note:a";
    CHECK(!validateRelationshipEdge(invalidRepetition).empty());

    RelationshipEdge invalidContains = contains;
    invalidContains.orderIndex.reset();
    CHECK(!validateRelationshipEdge(invalidContains).empty());

    RelationshipEdge mismatchedOrderPath = contains;
    mismatchedOrderPath.orderIndex = 1;
    mismatchedOrderPath.orderPath = {0};
    CHECK(!validateRelationshipEdge(mismatchedOrderPath).empty());

    RelationshipEdge invalidContainmentKinds = contains;
    invalidContainmentKinds.sourceKind = EndpointKind::Note;
    invalidContainmentKinds.sourceId = "note:a";
    invalidContainmentKinds.targetKind = EndpointKind::Proposal;
    invalidContainmentKinds.targetId = "proposal:a";
    CHECK(!validateRelationshipEdge(invalidContainmentKinds).empty());

    RelationshipEdge family{
        "edge:family:1",
        EdgeType::BelongsToFamily,
        EndpointKind::CanonicalPattern,
        "pattern:bass-a",
        EndpointKind::PatternCollection,
        "collection:bass-family",
        std::nullopt,
        {},
        "imported"
    };
    CHECK(validateRelationshipEdge(family).empty());

    RelationshipEdge invalidFamily = family;
    invalidFamily.sourceKind = EndpointKind::Note;
    invalidFamily.sourceId = "note:a";
    CHECK(!validateRelationshipEdge(invalidFamily).empty());

    RelationshipEdge skeletonFamily{
        "edge:skeleton-family:1",
        EdgeType::BelongsToFamily,
        EndpointKind::SubsectionSkeleton,
        "skeleton:call-response",
        EndpointKind::CallResponseGroup,
        "call-response:main",
        std::nullopt,
        {},
        "imported"
    };
    CHECK(validateRelationshipEdge(skeletonFamily).empty());

    RelationshipEdge derived{
        "edge:proposal:1",
        EdgeType::DerivedFromProposal,
        EndpointKind::Note,
        "note:a",
        EndpointKind::Proposal,
        "proposal:a",
        std::nullopt,
        {},
        "accepted"
    };
    CHECK(validateRelationshipEdge(derived).empty());

    RelationshipEdge derivedClip = derived;
    derivedClip.sourceKind = EndpointKind::Clip;
    derivedClip.sourceId = "clip:proposal:a";
    CHECK(validateRelationshipEdge(derivedClip).empty());

    RelationshipEdge derivedCanonicalPattern = derived;
    derivedCanonicalPattern.sourceKind = EndpointKind::CanonicalPattern;
    derivedCanonicalPattern.sourceId = "pattern:proposal:a";
    CHECK(validateRelationshipEdge(derivedCanonicalPattern).empty());

    RelationshipEdge invalidDerived = derived;
    invalidDerived.sourceKind = EndpointKind::Section;
    invalidDerived.sourceId = "section:a";
    CHECK(!validateRelationshipEdge(invalidDerived).empty());

    RelationshipEdge imported{
        "edge:imported:1",
        EdgeType::ImportedFrom,
        EndpointKind::CanonicalPattern,
        "pattern:bass-a",
        EndpointKind::CatalogSource,
        "catalog:old-repo",
        std::nullopt,
        {},
        "heuristic_exports"
    };
    CHECK(validateRelationshipEdge(imported).empty());

    RelationshipEdge importedSong = imported;
    importedSong.sourceKind = EndpointKind::Song;
    importedSong.sourceId = "song:mmx_boomer_kuwanger_stage";
    CHECK(validateRelationshipEdge(importedSong).empty());

    RelationshipEdge invalidImport = imported;
    invalidImport.targetKind = EndpointKind::Proposal;
    invalidImport.targetId = "proposal:a";
    CHECK(!validateRelationshipEdge(invalidImport).empty());
}

void testSiblingOrderValidation() {
    RelationshipEdge first{
        "edge:contains:root:a",
        EdgeType::Contains,
        EndpointKind::CompleteSong,
        "song-root:new-song",
        EndpointKind::Section,
        "section:a",
        0,
        {0},
        "authored"
    };
    RelationshipEdge duplicate = first;
    duplicate.id = "edge:contains:root:b";
    duplicate.targetId = "section:b";

    CHECK(!validateSiblingOrder({first, duplicate}, "song-root:new-song").empty());
}

void testProposalAcceptance() {
    Proposal proposal;
    proposal.id = "proposal:test";
    proposal.sectionId = "section:a";
    proposal.instrumentRole = "bass";
    proposal.notes.push_back({"", 40, 90, 8.0, 0.25, "pending_proposal", {}});

    auto accepted = acceptProposal(proposal);
    CHECK(accepted.proposalId == proposal.id);
    CHECK(accepted.committedNotes.size() == 1);
    CHECK(accepted.committedNotes[0].source == "accepted_proposal");
    CHECK(accepted.committedNotes[0].provenanceIds.size() == 1);
    CHECK(accepted.committedNotes[0].provenanceIds[0] == proposal.id);

    proposal.notes[0].provenanceIds = {"proposal-context-digest:0123456789abcdef0123456789abcdef01234567"};
    auto acceptedWithContext = acceptProposal(proposal);
    CHECK(std::find(
              acceptedWithContext.committedNotes[0].provenanceIds.begin(),
              acceptedWithContext.committedNotes[0].provenanceIds.end(),
              "proposal-context-digest:0123456789abcdef0123456789abcdef01234567")
        != acceptedWithContext.committedNotes[0].provenanceIds.end());
    CHECK(std::find(
              acceptedWithContext.committedNotes[0].provenanceIds.begin(),
              acceptedWithContext.committedNotes[0].provenanceIds.end(),
              proposal.id)
        != acceptedWithContext.committedNotes[0].provenanceIds.end());
}

void testProposalJsonParsingAndAddPendingValidation() {
    const std::string proposalJson = R"json({
      "schemaVersion": "musicgraph-proposal/v1",
      "proposalId": "proposal:generated:section-a:bass:test",
      "status": "pending",
      "target": {
        "sectionId": "section:a",
        "instrumentRole": "bass",
        "trackId": "track:bass"
      },
      "prompt": "Write a bassline for the current section in the style of MMX.",
      "notes": [
        {"pitch": 40, "velocity": 88, "startBeat": 0.0, "durationBeats": 0.25, "source": "generated_proposal", "sourceGraphClipId": "clip:bass:a", "sourceGraphNoteId": "note:source:1"},
        {"pitch": 43, "velocity": 84, "startBeat": 0.5, "durationBeats": 0.25, "sourceCatalogPatternId": "pattern:source:bass", "sourceCatalogStartTick": 1920}
      ],
      "catalogEvidence": [
        {"songId": "mmx_chill_penguin", "label": "Chill Penguin", "sectionPatternId": "section:source:a", "sectionPurpose": "main_theme", "role": "bass", "reason": "matches"}
      ],
      "rationale": "reviewable proposal"
    })json";

    Proposal proposal = parseProposalJson(proposalJson);
    CHECK(proposal.id == "proposal:generated:section-a:bass:test");
    CHECK(proposal.status == ProposalStatus::Pending);
    CHECK(proposal.sectionId == "section:a");
    CHECK(proposal.trackId == "track:bass");
    CHECK(proposal.prompt == "Write a bassline for the current section in the style of MMX.");
    CHECK(proposal.rationale == "reviewable proposal");
    CHECK(proposal.catalogEvidence.size() == 1);
    CHECK(proposal.catalogEvidence[0].songId == "mmx_chill_penguin");
    CHECK(proposal.catalogEvidence[0].label == "Chill Penguin");
    CHECK(proposal.catalogEvidence[0].sectionPatternId == "section:source:a");
    CHECK(proposal.catalogEvidence[0].sectionPurpose == "main_theme");
    CHECK(proposal.catalogEvidence[0].role == "bass");
    CHECK(proposal.catalogEvidence[0].reason == "matches");
    CHECK(proposal.notes.size() == 2);
    CHECK(proposal.notes[0].source == "generated_proposal");
    CHECK(proposal.notes[1].source == "pending_proposal");
    CHECK(std::find(proposal.notes[0].provenanceIds.begin(), proposal.notes[0].provenanceIds.end(), "catalog-song:mmx_chill_penguin") != proposal.notes[0].provenanceIds.end());
    CHECK(std::find(proposal.notes[0].provenanceIds.begin(), proposal.notes[0].provenanceIds.end(), "source-graph-clip:clip:bass:a") != proposal.notes[0].provenanceIds.end());
    CHECK(std::find(proposal.notes[0].provenanceIds.begin(), proposal.notes[0].provenanceIds.end(), "source-graph-note:note:source:1") != proposal.notes[0].provenanceIds.end());
    CHECK(std::find(proposal.notes[1].provenanceIds.begin(), proposal.notes[1].provenanceIds.end(), "source-catalog-pattern:pattern:source:bass") != proposal.notes[1].provenanceIds.end());
    CHECK(std::find(proposal.notes[1].provenanceIds.begin(), proposal.notes[1].provenanceIds.end(), "source-catalog-start-tick:1920") != proposal.notes[1].provenanceIds.end());

    auto project = createCheckpointProject();
    project.clips[0].notes.push_back({"note:source:1", 40, 88, 0.0, 0.25, "fixture_source", {}, {}});
    addPendingProposal(project, proposal);
    CHECK(project.proposals.size() == 1);
    CHECK(project.proposals[0].notes[0].provenanceIds.size() == proposal.notes[0].provenanceIds.size());
    CHECK(project.proposals[0].rationale == "reviewable proposal");
    CHECK(project.proposals[0].catalogEvidence[0].reason == "matches");
    const auto serializedProject = serializeProjectState(project);
    CHECK(serializedProject.find("musicgraph-project-state/v5") == 0);
    auto reloadedProject = parseProjectState(serializedProject);
    CHECK(reloadedProject.proposals[0].prompt == proposal.prompt);
    CHECK(reloadedProject.proposals[0].rationale == proposal.rationale);
    CHECK(reloadedProject.proposals[0].catalogEvidence[0].songId == "mmx_chill_penguin");
    CHECK(reloadedProject.proposals[0].catalogEvidence[0].reason == "matches");
    auto acceptedFromJson = acceptProposalNotesIntoProject(project, proposal.id, {0});
    CHECK(std::find(acceptedFromJson.committedNotes[0].provenanceIds.begin(), acceptedFromJson.committedNotes[0].provenanceIds.end(), "source-graph-note:note:source:1") != acceptedFromJson.committedNotes[0].provenanceIds.end());
    CHECK(std::find(acceptedFromJson.committedNotes[0].provenanceIds.begin(), acceptedFromJson.committedNotes[0].provenanceIds.end(), proposal.id) != acceptedFromJson.committedNotes[0].provenanceIds.end());

    Proposal accepted = parseProposalJson(R"json({
      "schemaVersion": "musicgraph-proposal/v1",
      "proposalId": "proposal:not-pending",
      "status": "accepted",
      "target": {"sectionId": "section:a", "instrumentRole": "bass", "trackId": "track:bass"},
      "notes": [{"pitch": 40, "velocity": 88, "startBeat": 0.0, "durationBeats": 0.25}]
    })json");
    bool rejectedByAdd = false;
    try {
        addPendingProposal(project, accepted);
    } catch (const std::invalid_argument&) {
        rejectedByAdd = true;
    }
    CHECK(rejectedByAdd);

    bool rejectedBadNote = false;
    try {
        parseProposalJson(R"json({
          "schemaVersion": "musicgraph-proposal/v1",
          "proposalId": "proposal:bad-note",
          "status": "pending",
          "target": {"sectionId": "section:a", "instrumentRole": "bass", "trackId": "track:bass"},
          "notes": [{"pitch": 200, "velocity": 88, "startBeat": 0.0, "durationBeats": 0.25}]
        })json");
    } catch (const std::invalid_argument&) {
        rejectedBadNote = true;
    }
    CHECK(rejectedBadNote);

    bool rejectedEmptySource = false;
    try {
        parseProposalJson(R"json({
          "schemaVersion": "musicgraph-proposal/v1",
          "proposalId": "proposal:empty-source",
          "status": "pending",
          "target": {"sectionId": "section:a", "instrumentRole": "bass", "trackId": "track:bass"},
          "notes": [{"pitch": 40, "velocity": 88, "startBeat": 0.0, "durationBeats": 0.25, "sourceCatalogPatternId": ""}]
        })json");
    } catch (const std::invalid_argument&) {
        rejectedEmptySource = true;
    }
    CHECK(rejectedEmptySource);

    bool rejectedNegativeSourceTick = false;
    try {
        parseProposalJson(R"json({
          "schemaVersion": "musicgraph-proposal/v1",
          "proposalId": "proposal:negative-source-tick",
          "status": "pending",
          "target": {"sectionId": "section:a", "instrumentRole": "bass", "trackId": "track:bass"},
          "notes": [{"pitch": 40, "velocity": 88, "startBeat": 0.0, "durationBeats": 0.25, "sourceCatalogStartTick": -1}]
        })json");
    } catch (const std::invalid_argument&) {
        rejectedNegativeSourceTick = true;
    }
    CHECK(rejectedNegativeSourceTick);
}

void testProposalCatalogEvidenceValidationAgainstContext() {
    const std::string context = R"json({
      "schemaVersion": "musicgraph-proposal-context/v1",
      "catalog": {
        "queryEvidence": {
          "results": [
            {"songId": "song:query", "sectionPatternId": "section:query:a"}
          ]
        },
        "detailEvidence": [
          {
            "songId": "song:detail:a",
            "matchingSections": [
              {"sectionPatternId": "section:detail:a"}
            ]
          },
          {
            "songId": "song:detail:b",
            "matchingSections": [
              {"sectionPatternId": "section:detail:b"}
            ]
          }
        ],
        "relevanceHints": [
          {
            "songId": "song:hint",
            "matchingSections": [
              {"sectionPatternId": "section:hint:a"}
            ]
          }
        ],
        "noteEvidence": [
          {
            "sourcePatternId": "pattern:source:a",
            "notes": [
              {"sourcePatternId": "pattern:source:a", "sourceStartTick": 1920}
            ]
          }
        ]
      }
    })json";

    Proposal valid;
    valid.id = "proposal:catalog-valid";
    valid.catalogEvidence.push_back({"song:detail:a", "Detail A", "section:detail:a", "main_theme", "bass", "grounded"});
    valid.catalogEvidence.push_back({"song:query", "Query", "section:query:a", "main_theme", "bass", "query result"});
    valid.catalogEvidence.push_back({"song:hint", "Hint", "section:hint:a", "main_theme", "bass", "relevance hint"});
    valid.notes.push_back({"", 40, 90, 0.0, 0.25, "pending_proposal", {"source-catalog-pattern:pattern:source:a", "source-catalog-start-tick:1920"}});
    CHECK(validateProposalCatalogEvidenceAgainstContextJson(valid, context).empty());

    Proposal fabricatedSong = valid;
    fabricatedSong.catalogEvidence = {{"song:fabricated", "Fake", "section:detail:a", "main_theme", "bass", "not grounded"}};
    const auto fabricatedSongIssues = validateProposalCatalogEvidenceAgainstContextJson(fabricatedSong, context);
    CHECK(std::any_of(fabricatedSongIssues.begin(), fabricatedSongIssues.end(), [](const auto& issue) {
        return issue.find("songId is not present") != std::string::npos;
    }));

    Proposal fabricatedSection = valid;
    fabricatedSection.catalogEvidence = {{"song:detail:a", "Detail A", "section:fabricated", "main_theme", "bass", "not grounded"}};
    const auto fabricatedSectionIssues = validateProposalCatalogEvidenceAgainstContextJson(fabricatedSection, context);
    CHECK(std::any_of(fabricatedSectionIssues.begin(), fabricatedSectionIssues.end(), [](const auto& issue) {
        return issue.find("sectionPatternId is not present in proposal context") != std::string::npos;
    }));

    Proposal wrongSongSection = valid;
    wrongSongSection.catalogEvidence = {{"song:detail:a", "Detail A", "section:detail:b", "main_theme", "bass", "wrong song"}};
    const auto wrongSongSectionIssues = validateProposalCatalogEvidenceAgainstContextJson(wrongSongSection, context);
    CHECK(std::any_of(wrongSongSectionIssues.begin(), wrongSongSectionIssues.end(), [](const auto& issue) {
        return issue.find("sectionPatternId is not present for catalogEvidence songId") != std::string::npos;
    }));

    Proposal missingSourcePattern;
    missingSourcePattern.notes.push_back({"", 40, 90, 0.0, 0.25, "pending_proposal", {"source-catalog-pattern:pattern:missing", "source-catalog-start-tick:1920"}});
    const auto missingSourcePatternIssues = validateProposalCatalogEvidenceAgainstContextJson(missingSourcePattern, context);
    CHECK(std::any_of(missingSourcePatternIssues.begin(), missingSourcePatternIssues.end(), [](const auto& issue) {
        return issue.find("sourceCatalogPatternId is not present") != std::string::npos;
    }));

    Proposal missingSourceTick;
    missingSourceTick.notes.push_back({"", 40, 90, 0.0, 0.25, "pending_proposal", {"source-catalog-pattern:pattern:source:a", "source-catalog-start-tick:960"}});
    const auto missingSourceTickIssues = validateProposalCatalogEvidenceAgainstContextJson(missingSourceTick, context);
    CHECK(std::any_of(missingSourceTickIssues.begin(), missingSourceTickIssues.end(), [](const auto& issue) {
        return issue.find("sourceCatalogStartTick is not present for sourceCatalogPatternId") != std::string::npos;
    }));
}

void testProposalContextJsonExport() {
    auto project = createCheckpointProject();
    auto emptyContext = serializeProposalContextJson(
        project,
        "write a bassline for the current section in the style of MMX",
        "section:a",
        "track:bass");
    CHECK(emptyContext.find("\"musicalQuery\":{\"source\":\"none\",\"ticksPerBeat\":384,\"noteCount\":0,\"pitchClasses\":[],\"durationTicks\":[],\"onsetIntervalTicks\":[]}") != std::string::npos);

    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 1.0, 1.25, 0.25);

    auto context = serializeProposalContextJson(
        project,
        "write a bassline for the current section in the style of MMX",
        "section:a",
        "track:bass");

    CHECK(context.find("\"schemaVersion\":\"musicgraph-proposal-context/v1\"") != std::string::npos);
    CHECK(context.find("\"prompt\":\"write a bassline for the current section in the style of MMX\"") != std::string::npos);
    CHECK(context.find("\"sectionId\":\"section:a\"") != std::string::npos);
    CHECK(context.find("\"trackId\":\"track:bass\"") != std::string::npos);
    CHECK(context.find("\"instrumentRole\":\"bass\"") != std::string::npos);
    CHECK(context.find("\"currentSection\"") != std::string::npos);
    CHECK(context.find("\"targetTrack\":{\"id\":\"track:bass\",\"sectionId\":\"section:a\",\"role\":\"bass\",\"instrumentSlotId\":\"instrument:builtin:sine\",\"muted\":false,\"soloed\":false,\"recordArmed\":true}") != std::string::npos);
    CHECK(context.find("\"rootNode\"") != std::string::npos);
    CHECK(context.find("\"instrumentRoleTracks\":[{\"id\":\"track:bass\",\"sectionId\":\"section:a\",\"role\":\"bass\",\"instrumentSlotId\":\"instrument:builtin:sine\",\"muted\":false,\"soloed\":false,\"recordArmed\":true}]") != std::string::npos);
    CHECK(context.find("\"projectTiming\"") != std::string::npos);
    CHECK(context.find("\"tempoMap\":[{\"beat\":0,\"bpm\":120}]") != std::string::npos);
    CHECK(context.find("\"relationships\"") != std::string::npos);
    CHECK(context.find("\"clips\"") != std::string::npos);
    CHECK(context.find("\"inspection\"") != std::string::npos);
    CHECK(context.find("\"primitiveInventory\"") != std::string::npos);
    CHECK(context.find("\"sectionPurposes\":{\"main_theme\":1}") != std::string::npos);
    CHECK(context.find("\"generationPipeline\"") != std::string::npos);
    CHECK(context.find("\"function\":\"instantiate_complete_song\"") != std::string::npos);
    CHECK(context.find("\"function\":\"decompose_song_root\"") != std::string::npos);
    CHECK(context.find("\"function\":\"expand_subsection_skeleton\"") != std::string::npos);
    CHECK(context.find("\"function\":\"resolve_role_layer\"") != std::string::npos);
    CHECK(context.find("\"function\":\"resolve_leaf_material\"") != std::string::npos);
    CHECK(context.find("\"recursiveDecomposition\":{\"kind\":\"complete_song\",\"id\":\"song-root:checkpoint\"") != std::string::npos);
    CHECK(context.find("\"currentTrack\":{\"id\":\"track:bass\",\"role\":\"bass\"") != std::string::npos);
    CHECK(context.find("\"subsectionSkeletonId\":\"skeleton:a:loop\"") != std::string::npos);
    CHECK(context.find("\"subsectionSkeletonFunction\":\"loop\"") != std::string::npos);
    CHECK(context.find("\"noteCount\":1") != std::string::npos);
    CHECK(context.find("\"patternInstanceCount\":5") != std::string::npos);
    CHECK(context.find("\"lineageCounts\":{\"contains\":10,\"repetition_of\":1,\"variation_of\":1,\"rhythmic_variation_of\":1,\"simplification_of\":1,\"imported_from\":1,\"derived_from_proposal\":0}") != std::string::npos);
    CHECK(context.find("\"catalog\"") != std::string::npos);
    CHECK(context.find("\"musicalQuery\":{\"source\":\"current_target_track_notes\",\"ticksPerBeat\":384,\"noteCount\":1,\"pitchClasses\":[4],\"durationTicks\":[96],\"onsetIntervalTicks\":[]}") != std::string::npos);

    auto takeProject = createCheckpointProject();
    recordQuantizedMidiNote(takeProject, "section:a", "track:bass", 40, 96, 0.0, 0.25, 0.25);
    recordQuantizedMidiNote(takeProject, "section:a", "track:bass", 43, 88, 0.5, 0.75, 0.25);
    auto take = createTakeLaneFromClip(takeProject, "clip:bass:a", "take:clip:bass:a:query", "Query take");
    updateNoteEvent(takeProject, take.notes[0].id, 51, 90, 0.0, 0.5);
    auto takeContext = serializeProposalContextJson(
        takeProject,
        "write from the active take",
        "section:a",
        "track:bass");
    CHECK(takeContext.find("\"musicalQuery\":{\"source\":\"current_target_track_notes\",\"ticksPerBeat\":384,\"noteCount\":2,\"pitchClasses\":[3,7],\"durationTicks\":[96,192],\"onsetIntervalTicks\":[192]}") != std::string::npos);

    auto catalog = parseCatalogPreviewJson(R"json({
      "schemaVersion": "musicgraph-catalog/v1",
      "source": "catalog.json",
      "summary": {
        "songs": 11,
        "sections": 44,
        "patterns": 834,
        "patternInstances": 834,
        "relationships": 1274,
        "collections": 177
      },
      "facets": {
        "relationshipTypes": {"variation": 159},
        "sectionPurposes": {"main_theme": 11},
        "subsectionFunctions": {"loop": 171}
      },
      "songs": [
        {
          "songId": "mmx_chill_penguin",
          "label": "MMX Chill Penguin",
          "sections": 4,
          "patterns": 51,
          "patternInstances": 51,
          "relationships": 55,
          "collections": 7,
          "sectionPlans": [
            {
              "id": "section:source:a",
              "name": "Source A",
              "sectionPurpose": "main_theme",
              "loopPolicy": "loop",
              "sectionFamilyId": "section-family:source",
              "sectionFamilyMode": "new",
              "sectionSkeletonId": "skeleton:source:a",
              "assetManifest": {"assetNormalizedLabels": ["bass", "lead"]}
            }
          ],
          "patternDetails": [
            {
              "id": "root",
              "name": "Whole song",
              "primitiveType": "complete_song",
              "containerKind": "structural",
              "orderedChildPatternIds": ["section:source:a"],
              "harmonicFingerprint": {
                "noteCount": 6,
                "pitchRange": {"low": 29, "high": 34},
                "bassPitchClass": 5,
                "strongestPitchClass": 8,
                "uniquePitchClasses": [5, 8, 10],
                "pitchClassCounts": [0, 0, 0, 0, 0, 2, 0, 0, 3, 0, 1, 0],
                "durationWeightedPitchClassCounts": [0, 0, 0, 0, 0, 144, 0, 0, 432, 0, 48, 0]
              },
              "rhythmicFingerprint": {
                "noteCount": 6,
                "spanTicks": 624,
                "totalDurationTicks": 624,
                "smallestGridTicks": 48,
                "uniqueDurationTicks": [48, 96, 288],
                "durationTickCounts": {"48": 3, "96": 2, "288": 1},
                "onsetIntervalTicks": [48, 96]
              }
            }
          ],
          "patternInstanceDetails": [
            {
              "id": "instance:root",
              "sourcePatternId": "root",
              "canonicalPatternId": "root",
              "materialRole": "song_root",
              "primitiveType": "complete_song",
              "orderPath": [0]
            }
          ],
          "relationshipEdges": [
            {
              "id": "catalog-edge:1",
              "edgeType": "contains",
              "oldType": "parent_child",
              "sourceKind": "catalog_pattern",
              "sourceId": "root",
              "targetKind": "catalog_pattern",
              "targetId": "section:source:a",
              "scope": "pattern"
            }
          ],
          "sourceSettingsRefs": [
            {
              "settingsPath": "MMX_Chill_Penguin.mid.json",
              "exists": true,
              "title": "MMX Chill Penguin",
              "scale": "minor",
              "copyMode": "range",
              "snapMode": "bar",
              "patternCount": 51
            }
          ]
        }
      ]
    })json");
    auto catalogContext = serializeProposalContextJson(
        project,
        "write a bassline for the current section in the style of MMX",
        "section:a",
        "track:bass",
        catalog);
    CHECK(catalogContext.find("\"songs\":11") != std::string::npos);
    CHECK(catalogContext.find("\"relationshipTypes\":{\"variation\":159}") != std::string::npos);
    CHECK(catalogContext.find("\"songId\":\"mmx_chill_penguin\"") != std::string::npos);
    CHECK(catalogContext.find("\"sectionPatternId\":\"section:source:a\"") != std::string::npos);
    CHECK(catalogContext.find("\"roleAssetLabels\":[\"bass\",\"lead\"]") != std::string::npos);
    CHECK(catalogContext.find("\"candidate source for bass proposal in main_theme section context\"") != std::string::npos);
    CHECK(catalogContext.find("\"detailEvidence\"") != std::string::npos);
    CHECK(catalogContext.find("\"patternDetails\":[{\"id\":\"root\",\"name\":\"Whole song\",\"primitiveType\":\"complete_song\"") != std::string::npos);
    CHECK(catalogContext.find("\"orderedChildPatternIds\":[\"section:source:a\"]") != std::string::npos);
    CHECK(catalogContext.find("\"harmonicFingerprint\":{\"noteCount\":6,\"bassPitchClass\":5,\"strongestPitchClass\":8}") != std::string::npos);
    CHECK(catalogContext.find("\"rhythmicFingerprint\":{\"noteCount\":6,\"spanTicks\":624,\"totalDurationTicks\":624,\"smallestGridTicks\":48,\"uniqueDurationTicks\":[48,96,288]") != std::string::npos);
    CHECK(catalogContext.find("\"durationTickCounts\":{\"288\":1,\"48\":3,\"96\":2}") != std::string::npos);
    CHECK(catalogContext.find("\"onsetIntervalTicks\":[48,96]") != std::string::npos);
    CHECK(catalogContext.find("\"patternInstanceDetails\":[{\"id\":\"instance:root\",\"sourcePatternId\":\"root\",\"canonicalPatternId\":\"root\"") != std::string::npos);
    CHECK(catalogContext.find("\"relationshipEdges\":[{\"edgeType\":\"contains\",\"oldType\":\"parent_child\",\"sourceId\":\"root\",\"targetId\":\"section:source:a\"") != std::string::npos);
    CHECK(catalogContext.find("\"sourceSettingsRefs\":[{\"settingsPath\":\"MMX_Chill_Penguin.mid.json\",\"exists\":true") != std::string::npos);

    bool rejectedWrongTrackSection = false;
    try {
        serializeProposalContextJson(project, "write", "missing-section", "track:bass");
    } catch (const std::invalid_argument&) {
        rejectedWrongTrackSection = true;
    }
    CHECK(rejectedWrongTrackSection);
}

void testSectionRangeValidation() {
    std::vector<SectionRange> valid{
        {"section:intro", 0.0, 4.0},
        {"section:a", 4.0, 12.0}
    };
    CHECK(validateSectionRanges(valid).empty());

    std::vector<SectionRange> overlapping{
        {"section:a", 0.0, 8.0},
        {"section:b", 7.0, 12.0}
    };
    CHECK(!validateSectionRanges(overlapping).empty());
}

void testProjectMetadataRoundTrip() {
    ProjectMetadata metadata{"musicgraph-project/v1", "project:test", "Checkpoint Song\nSecond Line"};
    auto serialized = serializeProjectMetadata(metadata);
    auto parsed = parseProjectMetadata(serialized);
    CHECK(parsed.schemaVersion == metadata.schemaVersion);
    CHECK(parsed.projectId == metadata.projectId);
    CHECK(parsed.title == metadata.title);
}

void testImportSummaryShape() {
    ImportSummary summary{11, 44, 834, 834, 1274, 177};
    CHECK(summary.songs == 11);
    CHECK(summary.sections == 44);
    CHECK(summary.collections == 177);
}

void testCatalogPreviewJsonParsing() {
    auto normalized = parseCatalogPreviewJson(R"json({
      "schemaVersion": "musicgraph-catalog/v1",
      "source": "heuristic_exports/index.json",
      "summary": {
        "songs": 11,
        "sections": 44,
        "patterns": 834,
        "patternInstances": 834,
        "relationships": 1274,
        "collections": 177
      },
      "facets": {
        "relationshipTypes": {"variation": 159, "repetition": 233},
        "sectionPurposes": {"main_theme": 11, "intro": 9},
        "subsectionFunctions": {"loop": 171, "fill": 37}
      },
      "songs": [
        {
          "songId": "mmx_chill_penguin",
          "label": "MMX Chill Penguin",
          "sections": 4,
          "patterns": 51,
          "patternInstances": 51,
          "relationships": 55,
          "collections": 7,
          "sectionPlans": [
            {
              "id": "section:source:a",
              "name": "Source A",
              "sectionPurpose": "main_theme",
              "loopPolicy": "loop",
              "sectionFamilyId": "section-family:source",
              "sectionFamilyMode": "new",
              "sectionSkeletonId": "skeleton:source:a",
              "assetManifest": {"assetNormalizedLabels": ["bass", "lead"]}
            }
          ],
          "patternDetails": [
            {
              "id": "root",
              "name": "Whole song",
              "primitiveType": "complete_song",
              "containerKind": "structural",
              "orderedChildPatternIds": ["section:source:a"],
              "harmonicFingerprint": {
                "noteCount": 6,
                "pitchRange": {"low": 29, "high": 34},
                "bassPitchClass": 5,
                "strongestPitchClass": 8,
                "uniquePitchClasses": [5, 8, 10],
                "pitchClassCounts": [0, 0, 0, 0, 0, 2, 0, 0, 3, 0, 1, 0],
                "durationWeightedPitchClassCounts": [0, 0, 0, 0, 0, 144, 0, 0, 432, 0, 48, 0]
              }
            }
          ],
          "patternInstanceDetails": [
            {
              "id": "instance:root",
              "sourcePatternId": "root",
              "canonicalPatternId": "root",
              "materialRole": "song_root",
              "primitiveType": "complete_song",
              "orderPath": [0]
            }
          ],
          "relationshipEdges": [
            {
              "id": "catalog-edge:1",
              "edgeType": "contains",
              "oldType": "parent_child",
              "sourceKind": "catalog_pattern",
              "sourceId": "root",
              "targetKind": "catalog_pattern",
              "targetId": "section:source:a",
              "scope": "pattern"
            }
          ],
          "sourceSettingsRefs": [
            {
              "settingsPath": "MMX_Chill_Penguin.mid.json",
              "exists": true,
              "title": "MMX Chill Penguin",
              "scale": "minor",
              "copyMode": "range",
              "snapMode": "bar",
              "patternCount": 51
            }
          ]
        }
      ]
    })json");

    CHECK(normalized.schemaVersion == "musicgraph-catalog/v1");
    CHECK(normalized.summary.songs == 11);
    CHECK(normalized.summary.sections == 44);
    CHECK(normalized.relationshipTypes.size() == 2);
    CHECK(normalized.relationshipTypes[0].name == "repetition");
    CHECK(normalized.songs.size() == 1);
    CHECK(normalized.songs[0].sections == 4);
    CHECK(normalized.songs[0].patternInstances == 51);
    CHECK(normalized.songs[0].sectionPlans.size() == 1);
    CHECK(normalized.songs[0].sectionPlans[0].roleAssetLabels.size() == 2);
    CHECK(normalized.songs[0].patternDetails.size() == 1);
    CHECK(normalized.songs[0].patternDetails[0].primitiveType == "complete_song");
    CHECK(normalized.songs[0].patternDetails[0].orderedChildPatternIds.size() == 1);
    CHECK(normalized.songs[0].patternDetails[0].harmonicNoteCount == 6);
    CHECK(normalized.songs[0].patternDetails[0].bassPitchClass == 5);
    CHECK(normalized.songs[0].patternDetails[0].strongestPitchClass == 8);
    CHECK(normalized.songs[0].patternInstanceDetails.size() == 1);
    CHECK(normalized.songs[0].patternInstanceDetails[0].materialRole == "song_root");
    CHECK(normalized.songs[0].patternInstanceDetails[0].orderPath.size() == 1);
    CHECK(normalized.songs[0].relationshipEdges.size() == 1);
    CHECK(normalized.songs[0].relationshipEdges[0].edgeType == "contains");
    CHECK(normalized.songs[0].relationshipEdges[0].oldType == "parent_child");
    CHECK(normalized.songs[0].sourceSettingsRefs.size() == 1);
    CHECK(normalized.songs[0].sourceSettingsRefs[0].exists);
    CHECK(normalized.songs[0].sourceSettingsRefs[0].patternCount == 51);

    auto raw = parseCatalogPreviewJson(R"json({
      "schemaVersion": "heuristic-song-export/v3",
      "exportPath": "heuristic_exports/index.json",
      "summaryCards": {
        "songCount": 11,
        "patternCount": 834,
        "patternInstanceCount": 834,
        "relationshipCount": 1274,
        "collectionCount": 177
      },
      "relationshipTypeCounts": {"variation": 159, "parent_child": 823},
      "sectionPurposeCounts": {"main_theme": 11},
      "items": [
        {"songId": "launch_octopus", "label": "Launch Octopus", "patternCount": 31, "relationshipCount": 34, "collectionCount": 6}
      ]
    })json");

    CHECK(raw.schemaVersion == "heuristic-song-export/v3");
    CHECK(raw.summary.songs == 11);
    CHECK(raw.summary.sections == 11);
    CHECK(raw.summary.patterns == 834);
    CHECK(raw.relationshipTypes[0].name == "parent_child");
    CHECK(raw.songs[0].patterns == 31);
}

void testInstrumentCatalogJsonParsing() {
    auto catalog = parseInstrumentCatalogJson(R"json({
      "schemaVersion": "musicgraph-instrument-catalog/v1",
      "sourceRoots": {
        "vst3": ["C:/Program Files/Common Files/VST3"],
        "sf2": ["soundfonts"]
      },
      "summary": {"total": 3, "builtin": 1, "vst3": 1, "sf2": 1},
      "instruments": [
        {"id": "instrument:builtin:sine", "kind": "builtin", "name": "Sine", "pluginFormat": "built_in", "available": true, "warnings": []},
        {"id": "instrument:vst3:chip-synth", "kind": "vst3", "name": "Chip Synth", "pluginFormat": "VST3", "path": "C:/Program Files/Common Files/VST3/Chip Synth.vst3", "available": true, "warnings": []},
        {
          "id": "instrument:sf2:snes-bass",
          "kind": "sf2",
          "name": "SNES Bass",
          "pluginFormat": "SoundFont2",
          "path": "soundfonts/SNES Bass.sf2",
          "available": true,
          "sf2PresetCount": 2,
          "sf2Presets": [
            {"name": "Bass", "bank": 0, "preset": 33},
            {"name": "Lead", "bank": 0, "preset": 80}
          ],
          "warnings": ["not loaded"]
        }
      ]
    })json");

    CHECK(catalog.schemaVersion == "musicgraph-instrument-catalog/v1");
    CHECK(catalog.summary.total == 3);
    CHECK(catalog.summary.builtin == 1);
    CHECK(catalog.summary.vst3 == 1);
    CHECK(catalog.summary.sf2 == 1);
    CHECK(catalog.vst3Roots.size() == 1);
    CHECK(catalog.sf2Roots.size() == 1);
    CHECK(catalog.instruments.size() == 3);
    CHECK(catalog.instruments[1].id == "instrument:vst3:chip-synth");
    CHECK(catalog.instruments[1].pluginFormat == "VST3");
    CHECK(catalog.instruments[2].sf2PresetCount == 2);
    CHECK(catalog.instruments[2].sf2Presets.size() == 2);
    CHECK(catalog.instruments[2].sf2Presets[0].name == "Bass");
    CHECK(catalog.instruments[2].sf2Presets[0].bank == 0);
    CHECK(catalog.instruments[2].sf2Presets[0].preset == 33);
    CHECK(catalog.instruments[2].warnings.size() == 1);

    bool rejectedSummaryDrift = false;
    try {
        parseInstrumentCatalogJson(R"json({
          "schemaVersion": "musicgraph-instrument-catalog/v1",
          "summary": {"total": 2, "builtin": 1, "vst3": 0, "sf2": 0},
          "instruments": [
            {"id": "instrument:builtin:sine", "kind": "builtin", "name": "Sine", "pluginFormat": "built_in", "available": true, "warnings": []}
          ]
        })json");
    } catch (const std::invalid_argument&) {
        rejectedSummaryDrift = true;
    }
    CHECK(rejectedSummaryDrift);

    bool rejectedExternalWithoutPath = false;
    try {
        parseInstrumentCatalogJson(R"json({
          "schemaVersion": "musicgraph-instrument-catalog/v1",
          "summary": {"total": 1, "builtin": 0, "vst3": 1, "sf2": 0},
          "instruments": [
            {"id": "instrument:vst3:missing", "kind": "vst3", "name": "Missing", "pluginFormat": "VST3", "available": true, "warnings": []}
          ]
        })json");
    } catch (const std::invalid_argument&) {
        rejectedExternalWithoutPath = true;
    }
    CHECK(rejectedExternalWithoutPath);

    bool rejectedBadSf2PresetCount = false;
    try {
        parseInstrumentCatalogJson(R"json({
          "schemaVersion": "musicgraph-instrument-catalog/v1",
          "summary": {"total": 1, "builtin": 0, "vst3": 0, "sf2": 1},
          "instruments": [
            {
              "id": "instrument:sf2:test",
              "kind": "sf2",
              "name": "Test",
              "pluginFormat": "SoundFont2",
              "path": "test.sf2",
              "available": true,
              "sf2PresetCount": 2,
              "sf2Presets": [{"name": "Preset", "bank": 0, "preset": 1}],
              "warnings": []
            }
          ]
        })json");
    } catch (const std::invalid_argument&) {
        rejectedBadSf2PresetCount = true;
    }
    CHECK(rejectedBadSf2PresetCount);
}

void testTrackInstrumentAssignmentUsesCatalog() {
    auto project = createCheckpointProject();
    auto catalog = parseInstrumentCatalogJson(R"json({
      "schemaVersion": "musicgraph-instrument-catalog/v1",
      "sourceRoots": {"vst3": [], "sf2": []},
      "summary": {"total": 3, "builtin": 1, "vst3": 1, "sf2": 1},
      "instruments": [
        {"id": "instrument:builtin:sine", "kind": "builtin", "name": "Sine", "pluginFormat": "built_in", "available": true, "warnings": []},
        {"id": "instrument:vst3:chip-synth", "kind": "vst3", "name": "Chip Synth", "pluginFormat": "VST3", "path": "C:/VST3/Chip Synth.vst3", "available": true, "warnings": []},
        {"id": "instrument:sf2:missing", "kind": "sf2", "name": "Missing", "pluginFormat": "SoundFont2", "path": "soundfonts/missing.sf2", "available": false, "warnings": ["missing file"]}
      ]
    })json");

    assignTrackInstrumentSlot(project, "track:bass", "instrument:vst3:chip-synth", catalog);
    CHECK(project.tracks[0].instrumentSlotId == "instrument:vst3:chip-synth");
    CHECK(project.commandLog.back().type == "assign_track_instrument");
    CHECK(validateProjectState(project).empty());

    bool rejectedMissingCatalogInstrument = false;
    try {
        assignTrackInstrumentSlot(project, "track:bass", "instrument:vst3:missing", catalog);
    } catch (const std::invalid_argument&) {
        rejectedMissingCatalogInstrument = true;
    }
    CHECK(rejectedMissingCatalogInstrument);
    CHECK(project.tracks[0].instrumentSlotId == "instrument:vst3:chip-synth");

    bool rejectedUnavailableInstrument = false;
    try {
        assignTrackInstrumentSlot(project, "track:bass", "instrument:sf2:missing", catalog);
    } catch (const std::invalid_argument&) {
        rejectedUnavailableInstrument = true;
    }
    CHECK(rejectedUnavailableInstrument);
    CHECK(project.tracks[0].instrumentSlotId == "instrument:vst3:chip-synth");
}

void testProjectStateCreatesNewSongProject() {
    auto project = createNewSongProject("project:My New Song", "My New Song");

    CHECK(validateProjectState(project).empty());
    CHECK(project.metadata.schemaVersion == "musicgraph-project/v1");
    CHECK(project.metadata.projectId == "project:My New Song");
    CHECK(project.metadata.title == "My New Song");
    CHECK(project.completeSongId == "song-root:my-new-song");
    CHECK(project.tempoMap.size() == 1);
    CHECK(project.tempoMap[0].bpm == 120.0);
    CHECK(project.timeSignatureMap.size() == 1);
    CHECK(project.timeSignatureMap[0].numerator == 4);
    CHECK(project.keyMap.size() == 1);
    CHECK(project.keyMap[0].root == "C");
    CHECK(project.sections.size() == 1);
    CHECK(project.sections[0].id == "section:intro");
    CHECK(project.tracks.size() == 1);
    CHECK(project.tracks[0].id == "track:bass:intro");
    CHECK(project.clips.size() == 1);
    CHECK(project.clips[0].notes.empty());
    CHECK(project.canonicalPatterns.empty());
    CHECK(project.commandLog.back().type == "create_new_song");

    addSectionToProject(project, {"section:a", "Part A", "main_theme", {4.0, 8.0}});
    recordQuantizedMidiNote(project, "section:intro", "track:bass:intro", 40, 92, 0.1, 0.35, 0.25);
    CHECK(validateProjectState(project).empty());

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.metadata.title == "My New Song");
    CHECK(parsed.tempoMap[0].bpm == 120.0);
    CHECK(parsed.timeSignatureMap[0].denominator == 4);
    CHECK(parsed.keyMap[0].mode == "major");
    CHECK(parsed.sections.size() == 2);
    CHECK(parsed.rawPerformanceEvents.size() == 2);
    CHECK(parsed.clips[0].notes.size() == 1);
}

void testProjectStateUpdatesProjectTempoMap() {
    auto project = createCheckpointProject();
    const auto beforeCommandCount = project.commandLog.size();

    auto updated = updateProjectTempoAtBeat(project, 0.0, 96.0);
    CHECK(updated.beat == 0.0);
    CHECK(updated.bpm == 96.0);
    CHECK(project.tempoMap.size() == 1);
    CHECK(project.tempoMap[0].bpm == 96.0);
    CHECK(project.commandLog.size() == beforeCommandCount + 1);
    CHECK(project.commandLog.back().type == "update_project_tempo");
    CHECK(validateProjectState(project).empty());

    auto inserted = updateProjectTempoAtBeat(project, 8.0, 132.0);
    CHECK(inserted.beat == 8.0);
    CHECK(inserted.bpm == 132.0);
    CHECK(project.tempoMap.size() == 2);
    CHECK(project.tempoMap[0].beat == 0.0);
    CHECK(project.tempoMap[1].beat == 8.0);

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.tempoMap.size() == 2);
    CHECK(parsed.tempoMap[0].bpm == 96.0);
    CHECK(parsed.tempoMap[1].bpm == 132.0);

    bool rejectedInvalidTempo = false;
    try {
        updateProjectTempoAtBeat(project, 0.0, 0.0);
    } catch (const std::invalid_argument&) {
        rejectedInvalidTempo = true;
    }
    CHECK(rejectedInvalidTempo);
}

void testProjectStateRecordingProposalAndPersistence() {
    auto project = createCheckpointProject();
    CHECK(validateProjectState(project).empty());
    CHECK(project.catalogSources.size() == 1);
    CHECK(project.sections.size() == 1);
    CHECK(project.subsectionSkeletons.size() == 1);
    CHECK(project.canonicalPatterns.size() == 1);
    CHECK(project.patternInstances.size() == 5);
    CHECK(project.patternCollections.size() == 1);
    CHECK(project.sectionFamilies.size() == 1);
    CHECK(project.variationFamilies.size() == 1);
    CHECK(project.callResponseGroups.size() == 1);
    CHECK(project.sections[0].loop.startBeat == 0.0);
    CHECK(project.sections[0].loop.endBeat == 4.0);
    CHECK(project.tempoMap.size() == 1);
    CHECK(project.timeSignatureMap.size() == 1);
    CHECK(project.keyMap.size() == 1);

    constexpr double rawOnBeat = 3.700000123456789;
    constexpr double rawOffBeat = 4.350000987654321;
    auto recorded = recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, rawOnBeat, rawOffBeat, 0.25);
    CHECK(near(recorded.startBeat, 3.75));
    CHECK(recorded.rawPerformanceEventIds.size() == 2);
    CHECK(project.rawPerformanceEvents.size() == 2);
    CHECK(project.rawPerformanceEvents[0].id == recorded.rawPerformanceEventIds[0]);
    CHECK(project.rawPerformanceEvents[0].type == "note_on");
    CHECK(project.rawPerformanceEvents[0].beat == rawOnBeat);
    CHECK(project.rawPerformanceEvents[1].id == recorded.rawPerformanceEventIds[1]);
    CHECK(project.rawPerformanceEvents[1].type == "note_off");
    CHECK(project.rawPerformanceEvents[1].beat == rawOffBeat);
    CHECK(project.clips[0].notes.size() == 2);
    CHECK(near(project.clips[0].notes[0].startBeat, 3.75));
    CHECK(near(project.clips[0].notes[0].durationBeats, 0.25));
    CHECK(near(project.clips[0].notes[1].startBeat, 0.0));
    CHECK(near(project.clips[0].notes[1].durationBeats, 0.5));
    const auto committedNotesBeforeProposalAccept = project.clips[0].notes;
    const auto relationshipCountBeforeProposalAccept = project.relationships.size();

    Proposal proposal;
    proposal.id = "proposal:test-bassline";
    proposal.sectionId = "section:a";
    proposal.instrumentRole = "bass";
    proposal.trackId = "track:bass";
    proposal.notes.push_back({"note:1:part:0", 43, 88, 1.0, 0.5, "pending_proposal", {"catalog:mmx"}, {}});

    addPendingProposal(project, proposal);
    CHECK(project.proposals.size() == 1);
    CHECK(project.proposals[0].status == ProposalStatus::Pending);

    auto accepted = acceptProposalIntoProject(project, "proposal:test-bassline");
    CHECK(accepted.committedNotes.size() == 1);
    CHECK(project.proposals[0].status == ProposalStatus::Accepted);
    CHECK(project.clips[0].notes.size() == committedNotesBeforeProposalAccept.size() + 1);
    for (std::size_t index = 0; index < committedNotesBeforeProposalAccept.size(); ++index) {
        CHECK(project.clips[0].notes[index].id == committedNotesBeforeProposalAccept[index].id);
        CHECK(project.clips[0].notes[index].pitch == committedNotesBeforeProposalAccept[index].pitch);
        CHECK(project.clips[0].notes[index].velocity == committedNotesBeforeProposalAccept[index].velocity);
        CHECK(near(project.clips[0].notes[index].startBeat, committedNotesBeforeProposalAccept[index].startBeat));
        CHECK(near(project.clips[0].notes[index].durationBeats, committedNotesBeforeProposalAccept[index].durationBeats));
        CHECK(project.clips[0].notes[index].source == committedNotesBeforeProposalAccept[index].source);
        CHECK(project.clips[0].notes[index].provenanceIds == committedNotesBeforeProposalAccept[index].provenanceIds);
        CHECK(project.clips[0].notes[index].rawPerformanceEventIds == committedNotesBeforeProposalAccept[index].rawPerformanceEventIds);
    }
    CHECK(project.clips[0].notes.back().source == "accepted_proposal");
    CHECK(project.clips[0].notes.back().id != "note:1:part:0");
    CHECK(project.clips[0].notes.back().provenanceIds.back() == "proposal:test-bassline");
    CHECK(project.relationships.size() == relationshipCountBeforeProposalAccept + 2);
    const auto acceptedNoteId = project.clips[0].notes.back().id;
    const bool hasAcceptedNoteContainment = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::Clip
            && edge.sourceId == "clip:bass:a"
            && edge.targetKind == EndpointKind::Note
            && edge.targetId == acceptedNoteId
            && edge.orderIndex.has_value()
            && *edge.orderIndex == committedNotesBeforeProposalAccept.size();
    });
    const bool hasAcceptedNoteProposalProvenance = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::DerivedFromProposal
            && edge.sourceKind == EndpointKind::Note
            && edge.sourceId == acceptedNoteId
            && edge.targetKind == EndpointKind::Proposal
            && edge.targetId == "proposal:test-bassline";
    });
    CHECK(hasAcceptedNoteContainment);
    CHECK(hasAcceptedNoteProposalProvenance);
    CHECK(validateProjectState(project).empty());

    auto serialized = serializeProjectState(project);
    auto parsed = parseProjectState(serialized);
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.metadata.projectId == project.metadata.projectId);
    CHECK(parsed.completeSongId == project.completeSongId);
    CHECK(parsed.tempoMap.size() == 1);
    CHECK(parsed.tempoMap[0].bpm == 120.0);
    CHECK(parsed.timeSignatureMap.size() == 1);
    CHECK(parsed.keyMap.size() == 1);
    CHECK(parsed.catalogSources.size() == 1);
    CHECK(parsed.subsectionSkeletons.size() == 1);
    CHECK(parsed.clips.size() == 1);
    CHECK(parsed.canonicalPatterns.size() == 1);
    CHECK(parsed.patternInstances.size() == 5);
    CHECK(parsed.patternInstances[0].canonicalPatternId == "pattern:bass:a");
    CHECK(parsed.patternInstances[0].materialRole == MaterialRole::CanonicalReuse);
    CHECK(parsed.patternCollections.size() == 1);
    CHECK(parsed.sectionFamilies.size() == 1);
    CHECK(parsed.sectionFamilies[0].purpose == "main_theme");
    CHECK(parsed.variationFamilies.size() == 1);
    CHECK(parsed.callResponseGroups.size() == 1);
    CHECK(parsed.clips[0].notes.size() == 3);
    CHECK(parsed.rawPerformanceEvents.size() == 2);
    CHECK(parsed.rawPerformanceEvents[0].beat == rawOnBeat);
    CHECK(parsed.rawPerformanceEvents[1].beat == rawOffBeat);
    CHECK(parsed.clips[0].notes[0].rawPerformanceEventIds.size() == 2);
    CHECK(parsed.proposals.size() == 1);
    CHECK(parsed.proposals[0].status == ProposalStatus::Accepted);
    CHECK(parsed.commandLog.size() == project.commandLog.size());
}

void testRawMidiEventsCanBeCapturedBeforeCommit() {
    auto project = createCheckpointProject();

    auto rawOn = captureRawPerformanceEvent(project, "note_on", 1.01, 40, 92);
    CHECK(project.rawPerformanceEvents.size() == 1);
    CHECK(project.rawPerformanceEvents[0].id == rawOn.id);
    CHECK(project.rawPerformanceEvents[0].type == "note_on");

    auto rawOff = captureRawPerformanceEvent(project, "note_off", 1.37, 40, 0);
    auto recorded = recordQuantizedMidiNoteFromRawEvents(project, "section:a", "track:bass", 40, 92, rawOn.id, rawOff.id, 0.25);
    CHECK(near(recorded.startBeat, 1.25));
    CHECK(recorded.rawPerformanceEventIds.size() == 2);
    CHECK(recorded.rawPerformanceEventIds[0] == rawOn.id);
    CHECK(recorded.rawPerformanceEventIds[1] == rawOff.id);
    CHECK(project.rawPerformanceEvents.size() == 2);
    CHECK(project.clips[0].notes.size() == 1);
    CHECK(validateProjectState(project).empty());

    auto wrongPitch = captureRawPerformanceEvent(project, "note_on", 2.0, 44, 90);
    bool mismatchRejected = false;
    try {
        recordQuantizedMidiNoteFromRawEvents(project, "section:a", "track:bass", 40, 90, wrongPitch.id, rawOff.id, 0.25);
    } catch (const std::invalid_argument&) {
        mismatchRejected = true;
    }
    CHECK(mismatchRejected);

    setTrackRecordArmed(project, "track:bass", false);
    auto disarmedRawOn = captureRawPerformanceEvent(project, "note_on", 2.5, 40, 92);
    auto disarmedRawOff = captureRawPerformanceEvent(project, "note_off", 2.75, 40, 0);
    const auto beforeDisarmedCommitNotes = project.clips[0].notes.size();
    bool disarmedCommitRejected = false;
    try {
        recordQuantizedMidiNoteFromRawEvents(
            project,
            "section:a",
            "track:bass",
            40,
            92,
            disarmedRawOn.id,
            disarmedRawOff.id,
            0.25);
    } catch (const std::invalid_argument&) {
        disarmedCommitRejected = true;
    }
    CHECK(disarmedCommitRejected);
    CHECK(project.rawPerformanceEvents.size() == 5);
    CHECK(project.clips[0].notes.size() == beforeDisarmedCommitNotes);
}

void testProjectStateAddsSectionsAndUpdatesLoopBounds() {
    auto project = createCheckpointProject();
    addSectionToProject(project, {"section:b", "Part B", "return", {4.0, 8.0}});
    addRoleTrackToSection(project, "section:b", "skeleton:b:loop", "loop",
        {"track:bass:b", "section:b", "bass", "instrument:builtin:sine"},
        {"clip:bass:b", "section:b", "track:bass:b", {}});

    CHECK(project.sections.size() == 2);
    CHECK(project.subsectionSkeletons.size() == 2);
    CHECK(project.tracks.size() == 2);
    CHECK(project.clips.size() == 2);
    CHECK(validateProjectState(project).empty());
    auto sectionEdge = std::find_if(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.sourceKind == EndpointKind::CompleteSong
            && edge.targetKind == EndpointKind::Section
            && edge.targetId == "section:b";
    });
    CHECK(sectionEdge != project.relationships.end());
    CHECK(sectionEdge->orderIndex == 1);
    CHECK(sectionEdge->orderPath.size() == 1);
    CHECK(sectionEdge->orderPath[0] == 1);
    CHECK(std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.sourceKind == EndpointKind::SubsectionSkeleton
            && edge.sourceId == "skeleton:b:loop"
            && edge.targetKind == EndpointKind::InstrumentRole
            && edge.targetId == "track:bass:b";
    }));

    updateSectionLoop(project, "section:b", {8.0, 12.0});
    CHECK(project.sections[1].loop.startBeat == 8.0);
    CHECK(project.sections[1].loop.endBeat == 12.0);
    CHECK(validateProjectState(project).empty());

    updateSectionPurpose(project, "section:b", "build_up");
    CHECK(project.sections[1].purpose == "build_up");
    CHECK(project.commandLog.back().type == "update_section_purpose");
    auto inspection = inspectProjectGraph(project, "section:b", "track:bass:b");
    CHECK(inspection.currentSectionPurpose == "build_up");
    auto context = serializeProposalContextJson(project, "write a bass build", "section:b", "track:bass:b");
    CHECK(context.find("\"purpose\":\"build_up\"") != std::string::npos);

    updateSectionLoopPolicy(project, "section:b", "loop_with_fill");
    CHECK(project.sections[1].loopPolicy == "loop_with_fill");
    CHECK(project.commandLog.back().type == "update_section_loop_policy");
    inspection = inspectProjectGraph(project, "section:b", "track:bass:b");
    CHECK(inspection.currentSectionLoopPolicy == "loop_with_fill");
    context = serializeProposalContextJson(project, "write a bass fill policy", "section:b", "track:bass:b");
    CHECK(context.find("\"loopPolicy\":\"loop_with_fill\"") != std::string::npos);

    updateSectionFamily(project, "section:b", {"section-family:b", "Part B family", "build_up", "variation"});
    CHECK(project.commandLog.back().type == "update_section_family");
    inspection = inspectProjectGraph(project, "section:b", "track:bass:b");
    CHECK(inspection.currentSectionFamilyId == "section-family:b");
    CHECK(inspection.currentSectionFamilyName == "Part B family");
    CHECK(inspection.currentSectionFamilyMode == "variation");
    context = serializeProposalContextJson(project, "write for a family variation", "section:b", "track:bass:b");
    CHECK(context.find("\"sectionFamilyId\":\"section-family:b\"") != std::string::npos);
    CHECK(context.find("\"sectionFamilyName\":\"Part B family\"") != std::string::npos);
    CHECK(context.find("\"sectionFamilyMode\":\"variation\"") != std::string::npos);

    updateCanonicalPatternVariationFamily(project, "pattern:bass:a", {"variation-family:bass:authored", "Authored bass variations", "rhythmic_variation"});
    CHECK(project.commandLog.back().type == "update_pattern_variation_family");
    inspection = inspectProjectGraph(project, "section:a", "track:bass");
    CHECK(inspection.currentTrackVariationFamilies.size() == 1);
    CHECK(inspection.currentTrackVariationFamilies[0].id == "variation-family:bass:authored");
    CHECK(inspection.currentTrackVariationFamilies[0].variationType == "rhythmic_variation");
    context = serializeProposalContextJson(project, "write for a bass variation family", "section:a", "track:bass");
    CHECK(context.find("\"variationFamilies\":[") != std::string::npos);
    CHECK(context.find("\"id\":\"variation-family:bass:authored\"") != std::string::npos);
    CHECK(context.find("\"variationType\":\"rhythmic_variation\"") != std::string::npos);

    updateCanonicalPatternCollection(project, "pattern:bass:a", {"collection:bass:authored", "Authored bass motifs"});
    CHECK(project.commandLog.back().type == "update_pattern_collection");
    inspection = inspectProjectGraph(project, "section:a", "track:bass");
    CHECK(inspection.currentTrackPatternCollections.size() == 1);
    CHECK(inspection.currentTrackPatternCollections[0].id == "collection:bass:authored");
    CHECK(inspection.currentTrackPatternCollections[0].name == "Authored bass motifs");
    context = serializeProposalContextJson(project, "write for a bass pattern collection", "section:a", "track:bass");
    CHECK(context.find("\"patternCollections\":[") != std::string::npos);
    CHECK(context.find("\"id\":\"collection:bass:authored\"") != std::string::npos);
    CHECK(context.find("\"name\":\"Authored bass motifs\"") != std::string::npos);

    updateSectionAssetManifest(project, {"section:b", {{"track:bass:b", "bass", "bass", true}}});
    CHECK(project.sectionAssetManifests.size() == 2);
    CHECK(project.sectionAssetManifests[1].roleAssets.size() == 1);
    CHECK(project.sectionAssetManifests[1].roleAssets[0].label == "bass");
    CHECK(project.commandLog.back().type == "update_section_asset_manifest");
    inspection = inspectProjectGraph(project, "section:b", "track:bass:b");
    CHECK(inspection.currentSectionAssetCount == 1);
    context = serializeProposalContextJson(project, "write for a bass asset manifest", "section:b", "track:bass:b");
    CHECK(context.find("\"assetManifest\":{\"roleAssets\":[") != std::string::npos);
    CHECK(context.find("\"trackId\":\"track:bass:b\"") != std::string::npos);
    CHECK(context.find("\"label\":\"bass\"") != std::string::npos);

    updateSubsectionSkeletonFunction(project, "skeleton:b:loop", "fill");
    CHECK(project.subsectionSkeletons[1].function == "fill");
    CHECK(project.commandLog.back().type == "update_subsection_skeleton_function");
    inspection = inspectProjectGraph(project, "section:b", "track:bass:b");
    CHECK(inspection.currentTrackSubsectionSkeletonId == "skeleton:b:loop");
    CHECK(inspection.currentTrackSubsectionSkeletonFunction == "fill");
    context = serializeProposalContextJson(project, "write a bass fill", "section:b", "track:bass:b");
    CHECK(context.find("\"subsectionSkeletonFunction\":\"fill\"") != std::string::npos);
    CHECK(context.find("\"function\":\"fill\"") != std::string::npos);

    updateSubsectionSkeletonCallResponseGroup(project, "skeleton:b:loop", {"call-response:b:authored", "Part B call response"});
    CHECK(project.commandLog.back().type == "update_skeleton_call_response_group");
    inspection = inspectProjectGraph(project, "section:b", "track:bass:b");
    CHECK(inspection.currentTrackCallResponseGroups.size() == 1);
    CHECK(inspection.currentTrackCallResponseGroups[0].id == "call-response:b:authored");
    CHECK(inspection.currentTrackCallResponseGroups[0].name == "Part B call response");
    context = serializeProposalContextJson(project, "write for a call response", "section:b", "track:bass:b");
    CHECK(context.find("\"callResponseGroups\":[") != std::string::npos);
    CHECK(context.find("\"id\":\"call-response:b:authored\"") != std::string::npos);
    CHECK(context.find("\"name\":\"Part B call response\"") != std::string::npos);

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.sections.size() == 2);
    CHECK(parsed.subsectionSkeletons.size() == 2);
    CHECK(parsed.tracks.size() == 2);
    CHECK(parsed.clips.size() == 2);
    CHECK(parsed.sections[1].loop.startBeat == 8.0);
    CHECK(parsed.sections[1].loop.endBeat == 12.0);
    CHECK(parsed.sections[1].purpose == "build_up");
    CHECK(parsed.sections[1].loopPolicy == "loop_with_fill");
    inspection = inspectProjectGraph(parsed, "section:b", "track:bass:b");
    CHECK(inspection.currentSectionFamilyId == "section-family:b");
    CHECK(inspection.currentSectionFamilyMode == "variation");
    inspection = inspectProjectGraph(parsed, "section:a", "track:bass");
    CHECK(inspection.currentTrackVariationFamilies.size() == 1);
    CHECK(inspection.currentTrackVariationFamilies[0].id == "variation-family:bass:authored");
    CHECK(inspection.currentTrackPatternCollections.size() == 1);
    CHECK(inspection.currentTrackPatternCollections[0].id == "collection:bass:authored");
    CHECK(parsed.sectionAssetManifests.size() == 2);
    CHECK(parsed.sectionAssetManifests[1].roleAssets[0].trackId == "track:bass:b");
    CHECK(parsed.subsectionSkeletons[1].function == "fill");
    inspection = inspectProjectGraph(parsed, "section:b", "track:bass:b");
    CHECK(inspection.currentTrackCallResponseGroups.size() == 1);
    CHECK(inspection.currentTrackCallResponseGroups[0].id == "call-response:b:authored");

    ProjectState legacyProject;
    legacyProject.metadata = {"musicgraph-project/v1", "project:legacy", "Legacy"};
    legacyProject.completeSongId = "song-root:legacy";
    legacyProject.sections.push_back({"section:legacy", "Legacy Section", "intro", {0.0, 4.0}});
    auto v3Serialized = serializeProjectState(legacyProject);
    const std::string v5Magic = "musicgraph-project-state/v5";
    const std::string v3Magic = "musicgraph-project-state/v3";
    v3Serialized.replace(0, v5Magic.size(), v3Magic);
    const auto firstLoopPolicy = v3Serialized.find("4\nloop\n");
    CHECK(firstLoopPolicy != std::string::npos);
    v3Serialized.erase(firstLoopPolicy, std::string("4\nloop\n").size());
    const auto firstManifestCount = v3Serialized.find("0\n0\n0\n", firstLoopPolicy);
    CHECK(firstManifestCount != std::string::npos);
    v3Serialized.erase(firstManifestCount + std::string("0\n0\n").size(), std::string("0\n").size());
    const auto oldParsed = parseProjectState(v3Serialized);
    CHECK(oldParsed.sections[0].loopPolicy == "loop");
    CHECK(oldParsed.sectionAssetManifests.empty());
}

void testProjectStateAddsMultipleRoleTracksToSection() {
    auto project = createCheckpointProject();
    addRoleTrackToSection(project, "section:a", "skeleton:a:lead", "response",
        {"track:lead:a", "section:a", "lead", "instrument:builtin:sine"},
        {"clip:lead:a", "section:a", "track:lead:a", {}});

    CHECK(project.subsectionSkeletons.size() == 2);
    CHECK(project.tracks.size() == 2);
    CHECK(project.clips.size() == 2);
    CHECK(validateProjectState(project).empty());

    auto context = serializeProposalContextJson(project, "write a lead response", "section:a", "track:lead:a");
    CHECK(context.find("\"trackId\":\"track:lead:a\"") != std::string::npos);
    CHECK(context.find("\"instrumentRole\":\"lead\"") != std::string::npos);

    updateSectionAssetManifest(project, {"section:a", {
        {"track:bass", "bass", "bass", true},
        {"track:lead:a", "lead", "lead", true},
    }});
    CHECK(inspectProjectGraph(project, "section:a", "track:lead:a").currentSectionAssetCount == 2);
    context = serializeProposalContextJson(project, "write with a lead asset", "section:a", "track:lead:a");
    CHECK(context.find("\"trackId\":\"track:lead:a\"") != std::string::npos);
    CHECK(context.find("\"label\":\"lead\"") != std::string::npos);

    auto recorded = recordQuantizedMidiNote(project, "section:a", "track:lead:a", 64, 90, 1.0, 1.25, 0.25);
    CHECK(recorded.pitch == 64);
    CHECK(project.clips[1].notes.size() == 1);
    CHECK(project.clips[1].notes[0].id == recorded.id);
    CHECK(validateProjectState(project).empty());

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.tracks.size() == 2);
    CHECK(parsed.tracks[1].role == "lead");
    CHECK(parsed.clips[1].notes.size() == 1);
}

void testProjectStateDuplicatesSectionAsVariation() {
    auto project = createCheckpointProject();
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 0.0, 0.25, 0.25);
    const auto beforeNotes = inspectProjectGraph(project, "section:a", "track:bass").noteCount;
    const auto beforeSectionFamilies = project.sectionFamilies.size();

    auto variation = duplicateSectionAsVariation(project, "section:a", {"section:a:variation", "Part A Variation", "main_theme", {4.0, 8.0}});
    auto inspection = inspectProjectGraph(project, variation.id, "track:bass:variation:section:a:variation");

    CHECK(variation.id == "section:a:variation");
    CHECK(project.sections.size() == 2);
    CHECK(project.sectionFamilies.size() >= beforeSectionFamilies);
    CHECK(inspection.currentSectionTrackCount == 1);
    CHECK(inspection.currentTrackNoteCount > 0);
    CHECK(inspection.noteCount > beforeNotes);
    CHECK(inspection.variationEdgeCount > 0);
    CHECK(project.commandLog.back().type == "duplicate_section_variation");
    CHECK(validateProjectState(project).empty());

    auto hasSectionFamilyEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::Section
            && edge.sourceId == "section:a:variation"
            && edge.targetKind == EndpointKind::SectionFamily;
    });
    auto hasPatternVariationEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::VariationOf
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.targetKind == EndpointKind::CanonicalPattern;
    });
    CHECK(hasSectionFamilyEdge);
    CHECK(hasPatternVariationEdge);

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.sections.size() == 2);
    CHECK(parsed.sectionFamilies.size() >= beforeSectionFamilies);
}

void testProjectHistoryUndoRedoSnapshots() {
    auto project = createCheckpointProject();
    ProjectHistory history;

    captureUndoState(history, project);
    addSectionToProject(project, {"section:b", "Part B", "return", {4.0, 8.0}});
    CHECK(project.sections.size() == 2);
    CHECK(history.undoStates.size() == 1);
    CHECK(history.redoStates.empty());

    CHECK(undoProjectState(project, history));
    CHECK(project.sections.size() == 1);
    CHECK(validateProjectState(project).empty());
    CHECK(history.undoStates.empty());
    CHECK(history.redoStates.size() == 1);

    CHECK(redoProjectState(project, history));
    CHECK(project.sections.size() == 2);
    CHECK(validateProjectState(project).empty());
    CHECK(history.undoStates.size() == 1);
    CHECK(history.redoStates.empty());

    captureUndoState(history, project);
    updateSectionLoop(project, "section:b", {8.0, 12.0});
    CHECK(history.undoStates.size() == 2);
    CHECK(history.redoStates.empty());
    CHECK(project.sections[1].loop.startBeat == 8.0);

    CHECK(undoProjectState(project, history));
    CHECK(project.sections[1].loop.startBeat == 4.0);
    CHECK(validateProjectState(project).empty());
}

void testProjectStateRejectsInvalidSectionCommands() {
    auto project = createCheckpointProject();

    bool duplicateRejected = false;
    try {
        addSectionToProject(project, {"section:a", "Duplicate", "main_theme", {4.0, 8.0}});
    } catch (const std::invalid_argument&) {
        duplicateRejected = true;
    }
    CHECK(duplicateRejected);

    bool overlapRejected = false;
    try {
        addSectionToProject(project, {"section:overlap", "Overlap", "bridge", {3.0, 5.0}});
    } catch (const std::invalid_argument&) {
        overlapRejected = true;
    }
    CHECK(overlapRejected);

    addSectionToProject(project, {"section:b", "Part B", "return", {4.0, 8.0}});

    bool loopRejected = false;
    try {
        updateSectionLoop(project, "section:b", {3.0, 5.0});
    } catch (const std::invalid_argument&) {
        loopRejected = true;
    }
    CHECK(loopRejected);

    bool emptyPurposeRejected = false;
    try {
        updateSectionPurpose(project, "section:b", "   ");
    } catch (const std::invalid_argument&) {
        emptyPurposeRejected = true;
    }
    CHECK(emptyPurposeRejected);
    CHECK(project.sections[1].purpose == "return");

    bool missingPurposeSectionRejected = false;
    try {
        updateSectionPurpose(project, "section:missing", "build_up");
    } catch (const std::invalid_argument&) {
        missingPurposeSectionRejected = true;
    }
    CHECK(missingPurposeSectionRejected);

    bool emptyLoopPolicyRejected = false;
    try {
        updateSectionLoopPolicy(project, "section:b", "  ");
    } catch (const std::invalid_argument&) {
        emptyLoopPolicyRejected = true;
    }
    CHECK(emptyLoopPolicyRejected);
    CHECK(project.sections[1].loopPolicy == "loop");

    bool missingLoopPolicySectionRejected = false;
    try {
        updateSectionLoopPolicy(project, "section:missing", "play_once");
    } catch (const std::invalid_argument&) {
        missingLoopPolicySectionRejected = true;
    }
    CHECK(missingLoopPolicySectionRejected);

    bool emptyFamilyIdRejected = false;
    try {
        updateSectionFamily(project, "section:a", {"  ", "Family", "main_theme", "new"});
    } catch (const std::invalid_argument&) {
        emptyFamilyIdRejected = true;
    }
    CHECK(emptyFamilyIdRejected);

    bool emptyFamilyModeRejected = false;
    try {
        updateSectionFamily(project, "section:a", {"section-family:test", "Family", "main_theme", "  "});
    } catch (const std::invalid_argument&) {
        emptyFamilyModeRejected = true;
    }
    CHECK(emptyFamilyModeRejected);

    bool missingFamilySectionRejected = false;
    try {
        updateSectionFamily(project, "section:missing", {"section-family:test", "Family", "main_theme", "new"});
    } catch (const std::invalid_argument&) {
        missingFamilySectionRejected = true;
    }
    CHECK(missingFamilySectionRejected);

    bool missingVariationPatternRejected = false;
    try {
        updateCanonicalPatternVariationFamily(project, "pattern:missing", {"variation-family:test", "Family", "motif_variation"});
    } catch (const std::invalid_argument&) {
        missingVariationPatternRejected = true;
    }
    CHECK(missingVariationPatternRejected);

    bool emptyVariationFamilyIdRejected = false;
    try {
        updateCanonicalPatternVariationFamily(project, "pattern:bass:a", {"  ", "Family", "motif_variation"});
    } catch (const std::invalid_argument&) {
        emptyVariationFamilyIdRejected = true;
    }
    CHECK(emptyVariationFamilyIdRejected);

    bool emptyVariationFamilyTypeRejected = false;
    try {
        updateCanonicalPatternVariationFamily(project, "pattern:bass:a", {"variation-family:test", "Family", "  "});
    } catch (const std::invalid_argument&) {
        emptyVariationFamilyTypeRejected = true;
    }
    CHECK(emptyVariationFamilyTypeRejected);

    bool missingCollectionPatternRejected = false;
    try {
        updateCanonicalPatternCollection(project, "pattern:missing", {"collection:test", "Collection"});
    } catch (const std::invalid_argument&) {
        missingCollectionPatternRejected = true;
    }
    CHECK(missingCollectionPatternRejected);

    bool emptyPatternCollectionIdRejected = false;
    try {
        updateCanonicalPatternCollection(project, "pattern:bass:a", {"  ", "Collection"});
    } catch (const std::invalid_argument&) {
        emptyPatternCollectionIdRejected = true;
    }
    CHECK(emptyPatternCollectionIdRejected);

    bool emptyPatternCollectionNameRejected = false;
    try {
        updateCanonicalPatternCollection(project, "pattern:bass:a", {"collection:test", "  "});
    } catch (const std::invalid_argument&) {
        emptyPatternCollectionNameRejected = true;
    }
    CHECK(emptyPatternCollectionNameRejected);

    bool emptyManifestRejected = false;
    try {
        updateSectionAssetManifest(project, {"section:b", {}});
    } catch (const std::invalid_argument&) {
        emptyManifestRejected = true;
    }
    CHECK(emptyManifestRejected);

    bool missingManifestSectionRejected = false;
    try {
        updateSectionAssetManifest(project, {"section:missing", {{"track:bass", "bass", "bass", true}}});
    } catch (const std::invalid_argument&) {
        missingManifestSectionRejected = true;
    }
    CHECK(missingManifestSectionRejected);

    bool missingManifestTrackRejected = false;
    try {
        updateSectionAssetManifest(project, {"section:b", {{"track:missing", "bass", "bass", true}}});
    } catch (const std::invalid_argument&) {
        missingManifestTrackRejected = true;
    }
    CHECK(missingManifestTrackRejected);

    bool crossSectionManifestTrackRejected = false;
    try {
        updateSectionAssetManifest(project, {"section:b", {{"track:bass", "bass", "bass", true}}});
    } catch (const std::invalid_argument&) {
        crossSectionManifestTrackRejected = true;
    }
    CHECK(crossSectionManifestTrackRejected);

    bool emptyManifestLabelRejected = false;
    try {
        updateSectionAssetManifest(project, {"section:a", {{"track:bass", "bass", "   ", true}}});
    } catch (const std::invalid_argument&) {
        emptyManifestLabelRejected = true;
    }
    CHECK(emptyManifestLabelRejected);

    bool emptySkeletonFunctionRejected = false;
    try {
        updateSubsectionSkeletonFunction(project, "skeleton:a:loop", "  ");
    } catch (const std::invalid_argument&) {
        emptySkeletonFunctionRejected = true;
    }
    CHECK(emptySkeletonFunctionRejected);
    CHECK(project.subsectionSkeletons[0].function == "loop");

    bool missingSkeletonRejected = false;
    try {
        updateSubsectionSkeletonFunction(project, "skeleton:missing", "call");
    } catch (const std::invalid_argument&) {
        missingSkeletonRejected = true;
    }
    CHECK(missingSkeletonRejected);

    bool missingCallResponseSkeletonRejected = false;
    try {
        updateSubsectionSkeletonCallResponseGroup(project, "skeleton:missing", {"call-response:test", "Call response"});
    } catch (const std::invalid_argument&) {
        missingCallResponseSkeletonRejected = true;
    }
    CHECK(missingCallResponseSkeletonRejected);

    bool emptyCallResponseGroupIdRejected = false;
    try {
        updateSubsectionSkeletonCallResponseGroup(project, "skeleton:a:loop", {"  ", "Call response"});
    } catch (const std::invalid_argument&) {
        emptyCallResponseGroupIdRejected = true;
    }
    CHECK(emptyCallResponseGroupIdRejected);

    bool emptyCallResponseGroupNameRejected = false;
    try {
        updateSubsectionSkeletonCallResponseGroup(project, "skeleton:a:loop", {"call-response:test", "  "});
    } catch (const std::invalid_argument&) {
        emptyCallResponseGroupNameRejected = true;
    }
    CHECK(emptyCallResponseGroupNameRejected);
}

void testLoopPlaybackSchedulingWindow() {
    auto project = createCheckpointProject();
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 3.70, 4.35, 0.25);

    auto lateWindow = scheduledNotesForLoopWindow(project, "section:a", 3.5, 4.0);
    CHECK(lateWindow.size() == 1);
    CHECK(lateWindow[0].pitch == 40);
    CHECK(near(lateWindow[0].startBeat, 3.75));
    CHECK(lateWindow[0].trackId == "track:bass");
    CHECK(lateWindow[0].clipId == "clip:bass:a");
    CHECK(near(lateWindow[0].triggerOffsetBeats, 0.25));

    auto earlyWindow = scheduledNotesForLoopWindow(project, "section:a", 0.0, 0.75);
    CHECK(earlyWindow.size() == 1);
    CHECK(near(earlyWindow[0].startBeat, 0.0));

    auto wrappedWindow = scheduledNotesForLoopWindow(project, "section:a", 3.5, 0.75);
    CHECK(wrappedWindow.size() == 2);
    CHECK(near(wrappedWindow[0].startBeat, 3.75));
    CHECK(near(wrappedWindow[0].triggerOffsetBeats, 0.25));
    CHECK(near(wrappedWindow[1].startBeat, 0.0));
    CHECK(near(wrappedWindow[1].triggerOffsetBeats, 0.5));
}

void testTrackMuteSoloRecordArmStateFiltersSectionPlayback() {
    auto project = createCheckpointProject();
    addRoleTrackToSection(project, "section:a", "skeleton:a:lead", "response",
        {"track:lead:a", "section:a", "lead", "instrument:builtin:sine"},
        {"clip:lead:a", "section:a", "track:lead:a", {}});
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 0.0, 0.25, 0.25);
    recordQuantizedMidiNote(project, "section:a", "track:lead:a", 64, 90, 0.0, 0.25, 0.25);

    auto allTracks = scheduledNotesForLoopWindow(project, "section:a", 0.0, 0.25);
    CHECK(allTracks.size() == 2);

    setTrackMuted(project, "track:bass", true);
    auto mutedBass = scheduledNotesForLoopWindow(project, "section:a", 0.0, 0.25);
    CHECK(mutedBass.size() == 1);
    CHECK(mutedBass[0].trackId == "track:lead:a");

    setTrackMuted(project, "track:bass", false);
    setTrackSoloed(project, "track:lead:a", true);
    auto soloLead = scheduledNotesForLoopWindow(project, "section:a", 0.0, 0.25);
    CHECK(soloLead.size() == 1);
    CHECK(soloLead[0].trackId == "track:lead:a");
    CHECK(!trackIsAudibleForSection(project, project.tracks[0]));
    CHECK(trackIsAudibleForSection(project, project.tracks[1]));

    setTrackRecordArmed(project, "track:lead:a", false);
    CHECK(!project.tracks[1].recordArmed);
    const auto beforeDisarmedLeadNotes = project.clips[1].notes.size();
    const auto beforeDisarmedRawEvents = project.rawPerformanceEvents.size();
    bool disarmedRecordingRejected = false;
    try {
        recordQuantizedMidiNote(project, "section:a", "track:lead:a", 67, 90, 0.5, 0.75, 0.25);
    } catch (const std::invalid_argument&) {
        disarmedRecordingRejected = true;
    }
    CHECK(disarmedRecordingRejected);
    CHECK(project.clips[1].notes.size() == beforeDisarmedLeadNotes);
    CHECK(project.rawPerformanceEvents.size() == beforeDisarmedRawEvents);

    const auto serialized = serializeProjectState(project);
    CHECK(serialized.find("musicgraph-project-state/v5") == 0);
    auto reloaded = parseProjectState(serialized);
    CHECK(reloaded.tracks[0].muted == false);
    CHECK(reloaded.tracks[0].soloed == false);
    CHECK(reloaded.tracks[0].recordArmed);
    CHECK(reloaded.tracks[1].soloed);
    CHECK(!reloaded.tracks[1].recordArmed);
    CHECK(validateProjectState(reloaded).empty());
}

void testLoopTransportAdvancesSelectedTrack() {
    auto project = createCheckpointProject();
    addRoleTrackToSection(project, "section:a", "skeleton:a:lead", "response",
        {"track:lead:a", "section:a", "lead", "instrument:builtin:sine"},
        {"clip:lead:a", "section:a", "track:lead:a", {}});
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 3.70, 4.35, 0.25);
    recordQuantizedMidiNote(project, "section:a", "track:lead:a", 64, 90, 3.70, 4.35, 0.25);

    auto bassTransport = createLoopTransport(project, "section:a", "track:bass", 0.25);
    bassTransport.cursorBeat = 3.5;
    bassTransport.absoluteBeat = 3.5;
    auto bassAdvance = advanceLoopTransport(project, bassTransport, 1.25);
    CHECK(near(bassAdvance.previousBeat, 3.5));
    CHECK(near(bassAdvance.currentBeat, 0.75));
    CHECK(near(bassTransport.absoluteBeat, 4.75));
    CHECK(bassAdvance.wrapped);
    CHECK(bassAdvance.scheduledNotes.size() == 2);
    CHECK(bassAdvance.scheduledNotes[0].trackId == "track:bass");
    CHECK(near(bassAdvance.scheduledNotes[0].startBeat, 3.75));
    CHECK(near(bassAdvance.scheduledNotes[1].startBeat, 0.0));

    auto leadTransport = createLoopTransport(project, "section:a", "track:lead:a", 0.25);
    leadTransport.cursorBeat = 3.5;
    leadTransport.absoluteBeat = 3.5;
    auto leadAdvance = advanceLoopTransport(project, leadTransport, 1.25);
    CHECK(leadAdvance.scheduledNotes.size() == 2);
    CHECK(leadAdvance.scheduledNotes[0].trackId == "track:lead:a");
    CHECK(leadAdvance.scheduledNotes[0].pitch == 64);

    bool invalidTrackRejected = false;
    try {
        createLoopTransport(project, "section:a", "track:missing", 0.25);
    } catch (const std::invalid_argument&) {
        invalidTrackRejected = true;
    }
    CHECK(invalidTrackRejected);
}

void testLoopTransportSchedulesQuantizedMonitoring() {
    auto project = createCheckpointProject();
    auto transport = createLoopTransport(project, "section:a", "track:bass", 0.25);

    transport.absoluteBeat = 1.01;
    auto monitor = scheduleQuantizedMonitorNote(project, transport, 40, 92, 1.01);
    CHECK(monitor.trackId == "track:bass");
    CHECK(near(monitor.scheduledBeat, 1.25));
    CHECK(near(monitor.scheduledAbsoluteBeat, 1.25));
    CHECK(near(monitor.triggerOffsetBeats, 0.24));

    transport.absoluteBeat = 3.99;
    auto wrapped = scheduleQuantizedMonitorNote(project, transport, 43, 88, 3.99);
    CHECK(near(wrapped.scheduledBeat, 0.0));
    CHECK(near(wrapped.scheduledAbsoluteBeat, 4.0));
    CHECK(near(wrapped.triggerOffsetBeats, 0.01));

    transport.absoluteBeat = 4.10;
    auto nextLoop = scheduleQuantizedMonitorNote(project, transport, 45, 80, 4.10);
    CHECK(near(nextLoop.scheduledBeat, 0.25));
    CHECK(near(nextLoop.scheduledAbsoluteBeat, 4.25));
}

void testProposalAuditionSchedulingWindow() {
    auto project = createCheckpointProject();
    Proposal proposal;
    proposal.id = "proposal:audition";
    proposal.sectionId = "section:a";
    proposal.instrumentRole = "bass";
    proposal.trackId = "track:bass";
    proposal.notes.push_back({"", 43, 88, 1.0, 0.5, "pending_proposal", {"catalog:mmx"}, {}});
    proposal.notes.push_back({"", 45, 82, 0.25, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    addPendingProposal(project, proposal);

    auto fullLoop = scheduledProposalNotesForLoopWindow(project, "proposal:audition", 0.0, 0.0);
    CHECK(fullLoop.size() == 2);
    CHECK(fullLoop[0].pitch == 45);
    CHECK(near(fullLoop[0].triggerOffsetBeats, 0.25));
    CHECK(fullLoop[1].pitch == 43);
    CHECK(near(fullLoop[1].triggerOffsetBeats, 1.0));
    CHECK(fullLoop[0].clipId == "proposal:audition");

    auditionProposal(project, "proposal:audition");
    auto auditioned = scheduledProposalNotesForLoopWindow(project, "proposal:audition", 0.0, 1.5);
    CHECK(auditioned.size() == 2);
    rejectProposal(project, "proposal:audition");
    bool rejectedNotAuditionable = false;
    try {
        scheduledProposalNotesForLoopWindow(project, "proposal:audition", 0.0, 0.0);
    } catch (const std::invalid_argument&) {
        rejectedNotAuditionable = true;
    }
    CHECK(rejectedNotAuditionable);
}

void testLoopTransportOverdubRecordsAcrossWrap() {
    auto project = createCheckpointProject();
    auto transport = createLoopTransport(project, "section:a", "track:bass", 0.25);
    transport.cursorBeat = 3.5;
    transport.absoluteBeat = 3.5;

    auto recorded = recordLoopTransportMidiNote(project, transport, 40, 92, 3.70, 4.35);
    CHECK(near(recorded.startBeat, 3.75));
    CHECK(project.clips[0].notes.size() == 2);
    CHECK(near(project.clips[0].notes[0].startBeat, 3.75));
    CHECK(near(project.clips[0].notes[1].startBeat, 0.0));
    CHECK(near(project.rawPerformanceEvents[0].beat, 3.70));
    CHECK(near(project.rawPerformanceEvents[1].beat, 4.35));
    CHECK(validateProjectState(project).empty());

    auto eighthGridProject = createCheckpointProject();
    auto eighthGridTransport = createLoopTransport(eighthGridProject, "section:a", "track:bass", 0.5);
    auto eighthGridRecorded = recordLoopTransportMidiNote(eighthGridProject, eighthGridTransport, 43, 88, 1.01, 1.37);
    CHECK(near(eighthGridRecorded.startBeat, 1.5));
    CHECK(near(eighthGridRecorded.durationBeats, 0.5));

    transport.overdubEnabled = false;
    bool disabledRejected = false;
    try {
        recordLoopTransportMidiNote(project, transport, 45, 80, 4.5, 4.75);
    } catch (const std::invalid_argument&) {
        disabledRejected = true;
    }
    CHECK(disabledRejected);
}

void testCommittedNoteEditingAndDeletion() {
    auto project = createCheckpointProject();
    auto recorded = recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 1.0, 1.25, 0.25);
    CHECK(validateProjectState(project).empty());

    updateNoteEvent(project, recorded.id, 45, 80, 1.5, 0.5);
    CHECK(project.clips[0].notes[0].pitch == 45);
    CHECK(project.clips[0].notes[0].velocity == 80);
    CHECK(near(project.clips[0].notes[0].startBeat, 1.5));
    CHECK(near(project.clips[0].notes[0].durationBeats, 0.5));
    CHECK(validateProjectState(project).empty());

    deleteNoteEvent(project, recorded.id);
    CHECK(project.clips[0].notes.empty());
    auto hasDanglingNoteEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return (edge.sourceKind == EndpointKind::Note && edge.sourceId == recorded.id)
            || (edge.targetKind == EndpointKind::Note && edge.targetId == recorded.id);
    });
    CHECK(!hasDanglingNoteEdge);
    CHECK(validateProjectState(project).empty());

    bool rejectedInvalidPitch = false;
    try {
        updateNoteEvent(project, "missing-note", 128, 80, 0.0, 0.25);
    } catch (const std::invalid_argument&) {
        rejectedInvalidPitch = true;
    }
    CHECK(rejectedInvalidPitch);
}

void testDrawnNotesAreCommittedWithoutRawMidiProvenance() {
    auto project = createCheckpointProject();
    const auto beforeRawEvents = project.rawPerformanceEvents.size();
    auto drawn = drawNoteIntoClip(project, "section:a", "track:bass", 48, 91, 1.25, 0.5);

    CHECK(drawn.source == "drawn");
    CHECK(drawn.rawPerformanceEventIds.empty());
    CHECK(drawn.provenanceIds.size() == 1);
    CHECK(project.rawPerformanceEvents.size() == beforeRawEvents);
    CHECK(project.clips[0].notes.size() == 1);
    CHECK(project.clips[0].notes[0].id == drawn.id);
    CHECK(project.commandLog.back().type == "draw_note");
    CHECK(validateProjectState(project).empty());

    bool rejectedOutsideLoop = false;
    try {
        drawNoteIntoClip(project, "section:a", "track:bass", 48, 91, 4.0, 0.25);
    } catch (const std::invalid_argument&) {
        rejectedOutsideLoop = true;
    }
    CHECK(rejectedOutsideLoop);
}

void testSelectedNoteBatchEditingAndDeletion() {
    auto project = createCheckpointProject();
    auto first = recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 0.0, 0.25, 0.25);
    auto second = recordQuantizedMidiNote(project, "section:a", "track:bass", 43, 88, 0.5, 0.75, 0.25);
    auto third = recordQuantizedMidiNote(project, "section:a", "track:bass", 47, 84, 1.0, 1.25, 0.25);

    moveNoteEvents(project, {first.id, second.id}, 0.25);
    resizeNoteEvents(project, {second.id}, 0.25);
    transposeNoteEvents(project, {first.id, second.id, third.id}, 12);

    CHECK(project.clips[0].notes[0].pitch == 52);
    CHECK(project.clips[0].notes[1].pitch == 55);
    CHECK(project.clips[0].notes[2].pitch == 59);
    CHECK(near(project.clips[0].notes[0].startBeat, 0.25));
    CHECK(near(project.clips[0].notes[1].startBeat, 0.75));
    CHECK(near(project.clips[0].notes[1].durationBeats, 0.5));
    CHECK(project.commandLog.back().type == "transpose_notes");
    CHECK(validateProjectState(project).empty());

    bool rejectedMoveBeforeStart = false;
    try {
        moveNoteEvents(project, {first.id, second.id}, -1.0);
    } catch (const std::invalid_argument&) {
        rejectedMoveBeforeStart = true;
    }
    CHECK(rejectedMoveBeforeStart);
    CHECK(near(project.clips[0].notes[0].startBeat, 0.25));
    CHECK(near(project.clips[0].notes[1].startBeat, 0.75));

    bool rejectedOutOfRangeTranspose = false;
    try {
        transposeNoteEvents(project, {first.id, second.id}, 80);
    } catch (const std::invalid_argument&) {
        rejectedOutOfRangeTranspose = true;
    }
    CHECK(rejectedOutOfRangeTranspose);
    CHECK(project.clips[0].notes[0].pitch == 52);
    CHECK(project.clips[0].notes[1].pitch == 55);

    bool rejectedDuplicateSelection = false;
    try {
        resizeNoteEvents(project, {first.id, first.id}, 0.25);
    } catch (const std::invalid_argument&) {
        rejectedDuplicateSelection = true;
    }
    CHECK(rejectedDuplicateSelection);

    deleteNoteEvents(project, {first.id, third.id});
    CHECK(project.clips[0].notes.size() == 1);
    CHECK(project.clips[0].notes[0].id == second.id);
    auto hasDeletedNoteEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return (edge.sourceKind == EndpointKind::Note && (edge.sourceId == first.id || edge.sourceId == third.id))
            || (edge.targetKind == EndpointKind::Note && (edge.targetId == first.id || edge.targetId == third.id));
    });
    CHECK(!hasDeletedNoteEdge);
    CHECK(project.commandLog.back().type == "delete_notes");
    CHECK(validateProjectState(project).empty());
}

void testClipNotesPromoteToCanonicalPattern() {
    auto project = createCheckpointProject();
    auto recorded = recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 1.0, 1.25, 0.25);

    auto instance = promoteClipNotesToCanonicalPattern(
        project,
        "clip:bass:a",
        "pattern:user:bass:1",
        "pattern-instance:user:bass:1",
        "User bass idea");

    CHECK(instance.id == "pattern-instance:user:bass:1");
    CHECK(instance.canonicalPatternId == "pattern:user:bass:1");
    CHECK(instance.materialRole == MaterialRole::NewMaterial);
    CHECK(project.canonicalPatterns.back().instrumentRole == "bass");
    CHECK(project.canonicalPatterns.back().sourceCatalogId.empty());
    CHECK(project.patternInstances.back().orderPath == instance.orderPath);
    auto hasInstanceContainment = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::InstrumentRole
            && edge.sourceId == "track:bass"
            && edge.targetKind == EndpointKind::PatternInstance
            && edge.targetId == instance.id;
    });
    CHECK(hasInstanceContainment);
    auto hasInstantiation = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::Instantiates
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.sourceId == instance.id
            && edge.targetKind == EndpointKind::CanonicalPattern
            && edge.targetId == "pattern:user:bass:1";
    });
    CHECK(hasInstantiation);
    auto hasNoteContainment = std::any_of(project.relationships.begin(), project.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.type == EdgeType::Contains
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.sourceId == instance.id
            && edge.targetKind == EndpointKind::Note
            && edge.targetId == recorded.id;
    });
    CHECK(hasNoteContainment);
    CHECK(validateProjectState(project).empty());

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.canonicalPatterns.back().id == "pattern:user:bass:1");
    CHECK(parsed.patternInstances.back().id == "pattern-instance:user:bass:1");
}

void testProposalLifecycleAuditionEditRejectAndPartialAccept() {
    auto project = createCheckpointProject();

    Proposal auditioned;
    auditioned.id = "proposal:lifecycle";
    auditioned.sectionId = "section:a";
    auditioned.instrumentRole = "bass";
    auditioned.trackId = "track:bass";
    auditioned.notes.push_back({"", 40, 90, 0.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    auditioned.notes.push_back({"", 43, 88, 0.5, 0.25, "pending_proposal", {"catalog:mmx"}, {}});

    addPendingProposal(project, auditioned);
    auditionProposal(project, "proposal:lifecycle");
    CHECK(project.proposals.back().status == ProposalStatus::Auditioned);

    std::vector<NoteEvent> editedNotes{
        {"", 45, 86, 1.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}},
        {"", 47, 82, 1.5, 0.25, "pending_proposal", {"catalog:mmx"}, {}}
    };
    replaceProposalNotes(project, "proposal:lifecycle", editedNotes);
    CHECK(project.proposals.back().notes[0].pitch == 45);

    bool rejectedInvalidEdit = false;
    try {
        replaceProposalNotes(project, "proposal:lifecycle", {
            {"", 200, 86, 1.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}}
        });
    } catch (const std::invalid_argument&) {
        rejectedInvalidEdit = true;
    }
    CHECK(rejectedInvalidEdit);

    bool rejectedOutOfLoopEdit = false;
    try {
        replaceProposalNotes(project, "proposal:lifecycle", {
            {"", 45, 86, 4.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}}
        });
    } catch (const std::invalid_argument&) {
        rejectedOutOfLoopEdit = true;
    }
    CHECK(rejectedOutOfLoopEdit);
    CHECK(project.proposals.back().notes[0].pitch == 45);
    CHECK(near(project.proposals.back().notes[0].startBeat, 1.0));

    std::size_t noteCountBeforePartialAccept = project.clips[0].notes.size();
    auto accepted = acceptProposalNotesIntoProject(project, "proposal:lifecycle", {1});
    CHECK(accepted.committedNotes.size() == 1);
    CHECK(accepted.committedNotes[0].pitch == 47);
    CHECK(project.proposals.back().status == ProposalStatus::PartiallyAccepted);
    CHECK(project.clips[0].notes.size() == noteCountBeforePartialAccept + 1);
    CHECK(validateProjectState(project).empty());

    Proposal rejected;
    rejected.id = "proposal:reject";
    rejected.sectionId = "section:a";
    rejected.instrumentRole = "bass";
    rejected.trackId = "track:bass";
    rejected.notes.push_back({"", 38, 80, 2.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    addPendingProposal(project, rejected);
    rejectProposal(project, "proposal:reject");
    CHECK(project.proposals.back().status == ProposalStatus::Rejected);

    bool rejectedAccept = false;
    try {
        acceptProposalIntoProject(project, "proposal:reject");
    } catch (const std::invalid_argument&) {
        rejectedAccept = true;
    }
    CHECK(rejectedAccept);
}

void testProposalAcceptanceRejectsLegacyInvalidMaterial() {
    auto project = createCheckpointProject();

    Proposal legacyInvalid;
    legacyInvalid.id = "proposal:legacy-invalid";
    legacyInvalid.sectionId = "section:a";
    legacyInvalid.instrumentRole = "bass";
    legacyInvalid.trackId = "track:bass";
    legacyInvalid.notes.push_back({"", 45, 86, 4.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    project.proposals.push_back(legacyInvalid);

    bool rejectedAccept = false;
    try {
        acceptProposalIntoProject(project, "proposal:legacy-invalid");
    } catch (const std::invalid_argument&) {
        rejectedAccept = true;
    }
    CHECK(rejectedAccept);
    CHECK(project.clips[0].notes.empty());
}

void testProposalAuditionRejectsLegacyInvalidMaterial() {
    auto project = createCheckpointProject();

    Proposal legacyInvalid;
    legacyInvalid.id = "proposal:legacy-invalid-audition";
    legacyInvalid.sectionId = "section:a";
    legacyInvalid.instrumentRole = "bass";
    legacyInvalid.trackId = "track:bass";
    legacyInvalid.notes.push_back({"", 45, 86, 4.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    project.proposals.push_back(legacyInvalid);

    bool rejectedAudition = false;
    try {
        auditionProposal(project, "proposal:legacy-invalid-audition");
    } catch (const std::invalid_argument&) {
        rejectedAudition = true;
    }
    CHECK(rejectedAudition);
    CHECK(project.proposals.back().status == ProposalStatus::Pending);

    bool rejectedScheduling = false;
    try {
        scheduledProposalNotesForLoopWindow(project, "proposal:legacy-invalid-audition", 0.0, 0.0);
    } catch (const std::invalid_argument&) {
        rejectedScheduling = true;
    }
    CHECK(rejectedScheduling);
}

void testProjectStateValidationRejectsPersistedInvalidProposalMaterial() {
    auto project = createCheckpointProject();

    Proposal legacyInvalid;
    legacyInvalid.id = "proposal:persisted-invalid";
    legacyInvalid.sectionId = "section:a";
    legacyInvalid.instrumentRole = "bass";
    legacyInvalid.trackId = "track:bass";
    legacyInvalid.notes.push_back({"", 45, 86, 4.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    project.proposals.push_back(legacyInvalid);

    const auto issues = validateProjectState(project);
    CHECK(!issues.empty());
    CHECK(std::any_of(issues.begin(), issues.end(), [](const ValidationIssue& issue) {
        return issue.message.find("proposal proposal:persisted-invalid is invalid") != std::string::npos;
    }));

    const auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(!validateProjectState(parsed).empty());
}

void testProjectStateValidationAcceptsProposalReviewHistory() {
    auto project = createCheckpointProject();

    Proposal rejected;
    rejected.id = "proposal:persisted-rejected";
    rejected.sectionId = "section:a";
    rejected.instrumentRole = "bass";
    rejected.trackId = "track:bass";
    rejected.notes.push_back({"", 40, 82, 1.0, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    addPendingProposal(project, rejected);
    rejectProposal(project, "proposal:persisted-rejected");

    Proposal accepted;
    accepted.id = "proposal:persisted-accepted";
    accepted.sectionId = "section:a";
    accepted.instrumentRole = "bass";
    accepted.trackId = "track:bass";
    accepted.notes.push_back({"", 43, 84, 1.5, 0.25, "pending_proposal", {"catalog:mmx"}, {}});
    addPendingProposal(project, accepted);
    acceptProposalIntoProject(project, "proposal:persisted-accepted");

    CHECK(validateProjectState(project).empty());
    const auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.proposals.size() == 2);
    const auto parsedRejected = std::find_if(parsed.proposals.begin(), parsed.proposals.end(), [](const Proposal& proposal) {
        return proposal.id == "proposal:persisted-rejected";
    });
    const auto parsedAccepted = std::find_if(parsed.proposals.begin(), parsed.proposals.end(), [](const Proposal& proposal) {
        return proposal.id == "proposal:persisted-accepted";
    });
    CHECK(parsedRejected != parsed.proposals.end());
    CHECK(parsedRejected->status == ProposalStatus::Rejected);
    CHECK(parsedRejected->notes.size() == 1);
    CHECK(parsedRejected->notes[0].pitch == 40);
    CHECK(parsedAccepted != parsed.proposals.end());
    CHECK(parsedAccepted->status == ProposalStatus::Accepted);
    CHECK(parsedAccepted->notes.size() == 1);
    CHECK(parsedAccepted->notes[0].pitch == 43);
}

void testProjectStateValidatesNestedSiblingOrder() {
    auto project = createCheckpointProject();
    project.relationships.push_back({
        "edge:contains:section:a:lead",
        EdgeType::Contains,
        EndpointKind::Section,
        "section:a",
        EndpointKind::InstrumentRole,
        "track:lead",
        0,
        {0, 0},
        "bad_fixture"
    });

    auto issues = validateProjectState(project);
    CHECK(!issues.empty());
}

void testProjectStateRejectsDanglingRootSection() {
    auto project = createCheckpointProject();
    project.relationships.push_back({
        "edge:contains:root:missing",
        EdgeType::Contains,
        EndpointKind::CompleteSong,
        project.completeSongId,
        EndpointKind::Section,
        "section:missing",
        1,
        {1},
        "bad_fixture"
    });

    auto issues = validateProjectState(project);
    CHECK(!issues.empty());
}

void testProjectStateRejectsUnrootedSection() {
    auto project = createCheckpointProject();
    project.sections.push_back({"section:b", "Part B", "bridge", {4.0, 8.0}});

    auto issues = validateProjectState(project);
    CHECK(!issues.empty());
}

void testProjectStateRejectsMalformedOrderPathPrefix() {
    auto project = createCheckpointProject();
    for (auto& edge : project.relationships) {
        if (edge.sourceKind == EndpointKind::SubsectionSkeleton && edge.targetKind == EndpointKind::InstrumentRole) {
            edge.orderPath = {99, *edge.orderIndex};
        }
    }

    auto issues = validateProjectState(project);
    CHECK(!issues.empty());
}

void testProjectStateRejectsClipTrackSectionMismatch() {
    auto project = createCheckpointProject();
    project.sections.push_back({"section:b", "Part B", "bridge", {4.0, 8.0}});
    project.clips.push_back({"clip:bass:b", "section:b", "track:bass", {}});

    auto issues = validateProjectState(project);
    CHECK(!issues.empty());
}

void testProjectStateRequiresStructuralContainsEdges() {
    auto missingTrackEdge = createCheckpointProject();
    missingTrackEdge.relationships.erase(
        std::remove_if(missingTrackEdge.relationships.begin(), missingTrackEdge.relationships.end(), [](const RelationshipEdge& edge) {
            return edge.type == EdgeType::Contains
                && edge.sourceKind == EndpointKind::SubsectionSkeleton
                && edge.targetKind == EndpointKind::InstrumentRole;
        }),
        missingTrackEdge.relationships.end());
    CHECK(!validateProjectState(missingTrackEdge).empty());

    auto missingClipEdge = createCheckpointProject();
    missingClipEdge.relationships.erase(
        std::remove_if(missingClipEdge.relationships.begin(), missingClipEdge.relationships.end(), [](const RelationshipEdge& edge) {
            return edge.type == EdgeType::Contains
                && edge.sourceKind == EndpointKind::InstrumentRole
                && edge.targetKind == EndpointKind::Clip;
        }),
        missingClipEdge.relationships.end());
    CHECK(!validateProjectState(missingClipEdge).empty());

    auto missingNoteEdge = createCheckpointProject();
    recordQuantizedMidiNote(missingNoteEdge, "section:a", "track:bass", 40, 92, 1.0, 1.25, 0.25);
    missingNoteEdge.relationships.erase(
        std::remove_if(missingNoteEdge.relationships.begin(), missingNoteEdge.relationships.end(), [](const RelationshipEdge& edge) {
            return edge.type == EdgeType::Contains
                && edge.sourceKind == EndpointKind::Clip
                && edge.targetKind == EndpointKind::Note;
        }),
        missingNoteEdge.relationships.end());
    CHECK(!validateProjectState(missingNoteEdge).empty());
}

void testProjectStateRejectsMissingCanonicalPatternProvenance() {
    auto project = createCheckpointProject();
    project.relationships.erase(
        std::remove_if(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
            return edge.type == EdgeType::ImportedFrom
                && edge.sourceKind == EndpointKind::CanonicalPattern
                && edge.targetKind == EndpointKind::CatalogSource;
        }),
        project.relationships.end());

    CHECK(!validateProjectState(project).empty());
}

void testCheckpointGraphFixtureRoundTripsStructure() {
    auto project = createCheckpointProject();

    auto hasInstantiatesEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::Instantiates
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.targetKind == EndpointKind::CanonicalPattern;
    });
    auto hasCollectionEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::CanonicalPattern
            && edge.targetKind == EndpointKind::PatternCollection;
    });
    auto hasSectionFamilyEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::Section
            && edge.targetKind == EndpointKind::SectionFamily;
    });
    auto hasVariationFamilyEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::CanonicalPattern
            && edge.targetKind == EndpointKind::VariationFamily;
    });
    auto hasCallResponseGroupEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::BelongsToFamily
            && edge.sourceKind == EndpointKind::SubsectionSkeleton
            && edge.targetKind == EndpointKind::CallResponseGroup;
    });
    auto hasImportedEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::ImportedFrom
            && edge.sourceKind == EndpointKind::CanonicalPattern
            && edge.targetKind == EndpointKind::CatalogSource;
    });
    auto hasRepetitionEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::RepetitionOf
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.targetKind == EndpointKind::PatternInstance;
    });
    auto hasVariationEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::VariationOf
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.targetKind == EndpointKind::CanonicalPattern;
    });
    auto hasRhythmicVariationEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::RhythmicVariationOf
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.targetKind == EndpointKind::CanonicalPattern;
    });
    auto hasSimplificationEdge = std::any_of(project.relationships.begin(), project.relationships.end(), [](const RelationshipEdge& edge) {
        return edge.type == EdgeType::SimplificationOf
            && edge.sourceKind == EndpointKind::PatternInstance
            && edge.targetKind == EndpointKind::CanonicalPattern;
    });

    CHECK(hasInstantiatesEdge);
    CHECK(hasCollectionEdge);
    CHECK(hasSectionFamilyEdge);
    CHECK(hasVariationFamilyEdge);
    CHECK(hasCallResponseGroupEdge);
    CHECK(hasImportedEdge);
    CHECK(hasRepetitionEdge);
    CHECK(hasVariationEdge);
    CHECK(hasRhythmicVariationEdge);
    CHECK(hasSimplificationEdge);
    CHECK(validateProjectState(project).empty());

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.subsectionSkeletons[0].function == "loop");
    CHECK(parsed.canonicalPatterns[0].sourceCatalogId == "catalog:heuristic_exports");
    CHECK(parsed.patternInstances[0].orderPath.size() == 4);
    CHECK(parsed.patternInstances[1].materialRole == MaterialRole::Repetition);
    CHECK(parsed.patternInstances[2].materialRole == MaterialRole::Variation);
    CHECK(parsed.patternInstances[3].materialRole == MaterialRole::RhythmicVariation);
    CHECK(parsed.patternInstances[4].materialRole == MaterialRole::Simplification);
    CHECK(parsed.sectionFamilies[0].id == "section-family:main-theme");
    CHECK(parsed.variationFamilies[0].id == "variation-family:bass:a");
    CHECK(parsed.callResponseGroups[0].id == "call-response:checkpoint:a");
}

void testProposalRequiresExplicitTargetTrack() {
    auto project = createCheckpointProject();
    Proposal proposal;
    proposal.id = "proposal:missing-track";
    proposal.sectionId = "section:a";
    proposal.instrumentRole = "bass";
    proposal.notes.push_back({"", 43, 88, 1.0, 0.5, "pending_proposal", {"catalog:mmx"}, {}});

    bool rejected = false;
    try {
        addPendingProposal(project, proposal);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    CHECK(rejected);
}

void testPendingProposalImportValidation() {
    auto project = createCheckpointProject();
    const auto sourceNote = recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 92, 1.0, 1.25, 0.25);

    Proposal valid;
    valid.id = "proposal:import-valid";
    valid.sectionId = "section:a";
    valid.instrumentRole = "bass";
    valid.trackId = "track:bass";
    valid.notes.push_back({"", 43, 88, 1.0, 0.5, "pending_proposal", {
        "source-graph-clip:clip:bass:a",
        "source-graph-note:" + sourceNote.id
    }, {}});

    validatePendingProposalImport(project, valid, "section:a", "track:bass", "bass");

    auto wrongTarget = valid;
    wrongTarget.id = "proposal:wrong-target";
    bool rejectedWrongTarget = false;
    try {
        validatePendingProposalImport(project, wrongTarget, "section:a", "track:bass", "lead");
    } catch (const std::invalid_argument&) {
        rejectedWrongTarget = true;
    }
    CHECK(rejectedWrongTarget);

    auto badRange = valid;
    badRange.id = "proposal:bad-range";
    badRange.notes[0].startBeat = 4.0;
    bool rejectedBadRange = false;
    try {
        validatePendingProposalImport(project, badRange, "section:a", "track:bass", "bass");
    } catch (const std::invalid_argument&) {
        rejectedBadRange = true;
    }
    CHECK(rejectedBadRange);

    auto badSource = valid;
    badSource.id = "proposal:bad-source";
    badSource.notes[0].provenanceIds = {"source-graph-clip:clip:bass:a", "source-graph-note:note:missing"};
    bool rejectedBadSource = false;
    try {
        validatePendingProposalImport(project, badSource, "section:a", "track:bass", "bass");
    } catch (const std::invalid_argument&) {
        rejectedBadSource = true;
    }
    CHECK(rejectedBadSource);

    auto acceptedStatus = valid;
    acceptedStatus.id = "proposal:accepted-status";
    acceptedStatus.status = ProposalStatus::Accepted;
    bool rejectedAcceptedStatus = false;
    try {
        validatePendingProposalImport(project, acceptedStatus, "section:a", "track:bass", "bass");
    } catch (const std::invalid_argument&) {
        rejectedAcceptedStatus = true;
    }
    CHECK(rejectedAcceptedStatus);
}

void testProjectExportsStandardMidiFile() {
    auto project = createCheckpointProject();
    project.tempoMap = {{0.0, 150.0}};
    project.timeSignatureMap = {{0.0, 3, 4}};
    project.keyMap = {{0.0, "E", "minor"}};
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 96, 0.0, 0.25, 0.25);
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 88, 0.25, 0.5, 0.25);

    auto midi = exportProjectToMidiFile(project, 480);
    CHECK(midi.size() > 32);
    CHECK(midi[0] == 'M');
    CHECK(midi[1] == 'T');
    CHECK(midi[2] == 'h');
    CHECK(midi[3] == 'd');
    CHECK(readU32(midi, 4) == 6);
    CHECK(readU16(midi, 8) == 1);
    CHECK(readU16(midi, 10) == static_cast<std::uint16_t>(project.tracks.size() + 1));
    CHECK(readU16(midi, 12) == 480);

    CHECK(containsBytes(midi, {'M', 'T', 'r', 'k'}));
    CHECK(containsBytes(midi, {0xff, 0x51, 0x03, 0x06, 0x1a, 0x80}));
    CHECK(containsBytes(midi, {0xff, 0x58, 0x04, 0x03, 0x02, 0x18, 0x08}));
    CHECK(containsBytes(midi, {0xff, 0x59, 0x02, 0x01, 0x01}));
    CHECK(containsBytes(midi, {0x90, 40, 96}));
    CHECK(containsBytes(midi, {0x80, 40, 0x00, 0x00, 0x90, 40, 88}));
}

void testProjectExportsEmptyMidiFileWithTrackNames() {
    auto project = createCheckpointProject();
    auto midi = exportProjectToMidiFile(project, 240);

    CHECK(readU16(midi, 8) == 1);
    CHECK(readU16(midi, 10) == static_cast<std::uint16_t>(project.tracks.size() + 1));
    CHECK(readU16(midi, 12) == 240);
    CHECK(containsBytes(midi, {0xff, 0x2f, 0x00}));
    CHECK(!containsBytes(midi, {0x90, 40}));
}

void testClipTakeLanesRoundTripAndDrivePlayback() {
    auto project = createCheckpointProject();
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 96, 0.0, 0.25, 0.25);
    recordQuantizedMidiNote(project, "section:a", "track:bass", 43, 88, 0.5, 0.75, 0.25);
    CHECK(project.clips[0].notes.size() == 2);

    auto take = createTakeLaneFromClip(project, "clip:bass:a", "take:clip:bass:a:1", "Take 1");
    CHECK(take.active);
    CHECK(take.notes.size() == 2);
    CHECK(project.clips[0].takeLanes.size() == 1);
    CHECK(project.clips[0].takeLanes[0].active);
    CHECK(validateProjectState(project).empty());

    updateNoteEvent(project, take.notes[0].id, 52, 90, 0.0, 0.25);
    auto scheduled = scheduledNotesForLoopWindow(project, "section:a", 0.0, 1.0);
    CHECK(!scheduled.empty());
    CHECK(scheduled[0].pitch == 52);
    CHECK(project.clips[0].notes[0].pitch == 40);

    recordQuantizedMidiNote(project, "section:a", "track:bass", 47, 77, 1.0, 1.25, 0.25);
    CHECK(project.clips[0].notes.size() == 2);
    CHECK(project.clips[0].takeLanes[0].notes.size() == 3);

    auto midi = exportProjectToMidiFile(project, 480);
    CHECK(containsBytes(midi, {0x90, 52, 90}));
    CHECK(containsBytes(midi, {0x90, 47, 77}));

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.clips[0].takeLanes.size() == 1);
    CHECK(parsed.clips[0].takeLanes[0].active);
    CHECK(parsed.clips[0].takeLanes[0].notes.size() == 3);
    CHECK(parsed.clips[0].takeLanes[0].notes[0].pitch == 52);

    auto instance = promoteClipNotesToCanonicalPattern(
        parsed,
        "clip:bass:a",
        "pattern:bass:take1",
        "pattern-instance:bass:take1",
        "Bass Take 1");
    CHECK(instance.id == "pattern-instance:bass:take1");
    bool promotedTakeNote = std::any_of(parsed.relationships.begin(), parsed.relationships.end(), [&](const RelationshipEdge& edge) {
        return edge.sourceKind == EndpointKind::PatternInstance
            && edge.sourceId == "pattern-instance:bass:take1"
            && edge.targetKind == EndpointKind::Note
            && edge.targetId == parsed.clips[0].takeLanes[0].notes[0].id;
    });
    CHECK(promotedTakeNote);
}

void testProjectGraphJsonImportsIntoProjectState() {
    const std::string projectJson = R"json({
      "schemaVersion": "musicgraph-project/v1",
      "projectId": "project:migrated:test",
      "title": "Migrated Test Song",
      "tempoMap": [{"beat": 0, "bpm": 150}],
      "timeSignatureMap": [{"beat": 0, "numerator": 3, "denominator": 4}],
      "keyMap": [{"beat": 0, "root": "E", "mode": "minor"}],
      "songStructure": {
          "rootNode": {
            "id": "song-root:test",
            "kind": "complete_song",
            "childEdgeIds": ["edge:contains:root:a", "edge:contains:root:b"]
        }
      },
      "catalogSources": [
        {"id": "catalog:test", "path": "songs/test.json", "schemaVersion": "heuristic-song-export/v3"}
      ],
      "sections": [
        {"id": "section:a", "name": "Part A", "purpose": "main_theme", "loop": {"startBeat": 0, "endBeat": 4}},
        {"id": "section:b", "name": "Part B", "purpose": "return", "loop": {"startBeat": 0, "endBeat": 4}}
      ],
      "subsectionSkeletons": [
        {"id": "skeleton:a:loop", "sectionId": "section:a", "function": "loop"}
      ],
      "instrumentRoleTracks": [
        {"id": "track:bass:a", "sectionId": "section:a", "role": "bass", "instrumentSlotId": "instrument:catalog:test:bass"}
      ],
      "clips": [
        {
          "id": "clip:bass:a",
          "sectionId": "section:a",
          "trackId": "track:bass:a",
          "notes": [
            {
              "id": "note:test:1",
              "pitch": 40,
              "velocity": 92,
              "startBeat": 0.5,
              "durationBeats": 0.25,
              "source": "catalog_s_notes",
              "provenanceIds": ["source-pattern:a"],
              "rawPerformanceEventIds": []
            }
          ]
        }
      ],
      "canonicalPatterns": [
        {"id": "pattern:bass:a", "name": "Bass Motif A", "instrumentRole": "bass", "sourceCatalogId": "catalog:test"}
      ],
      "patternInstances": [
        {"id": "instance:bass:a:1", "canonicalPatternId": "pattern:bass:a", "materialRole": "new_material", "orderPath": [0, 0, 0, 1]},
        {"id": "instance:bass:a:repeat", "canonicalPatternId": "pattern:bass:a", "materialRole": "repetition", "orderPath": [0, 0, 0, 2]},
        {"id": "instance:bass:a:variation", "canonicalPatternId": "pattern:bass:a", "materialRole": "variation", "orderPath": [0, 0, 0, 3]}
      ],
      "patternCollections": [
        {"id": "collection:test:bass", "name": "Bass Motifs"}
      ],
      "sectionFamilies": [
        {"id": "section-family:test:a", "name": "A Family", "purpose": "main_theme", "mode": "new"}
      ],
      "variationFamilies": [
        {"id": "variation-family:test:bass", "name": "Bass Variations", "variationType": "melodic"}
      ],
      "callResponseGroups": [
        {"id": "call-response:test:a", "name": "A Call Response"}
      ],
      "relationships": [
        {"id": "edge:contains:root:a", "type": "contains", "sourceKind": "complete_song", "sourceId": "song-root:test", "targetKind": "section", "targetId": "section:a", "orderIndex": 0, "orderPath": [0], "evidence": "catalog_migration"},
        {"id": "edge:contains:root:b", "type": "contains", "sourceKind": "complete_song", "sourceId": "song-root:test", "targetKind": "section", "targetId": "section:b", "orderIndex": 1, "orderPath": [1], "evidence": "catalog_migration"},
        {"id": "edge:contains:a:skeleton", "type": "contains", "sourceKind": "section", "sourceId": "section:a", "targetKind": "subsection_skeleton", "targetId": "skeleton:a:loop", "orderIndex": 0, "orderPath": [0, 0], "evidence": "catalog_migration"},
        {"id": "edge:contains:skeleton:track", "type": "contains", "sourceKind": "subsection_skeleton", "sourceId": "skeleton:a:loop", "targetKind": "instrument_role", "targetId": "track:bass:a", "orderIndex": 0, "orderPath": [0, 0, 0], "evidence": "catalog_migration"},
        {"id": "edge:contains:track:clip", "type": "contains", "sourceKind": "instrument_role", "sourceId": "track:bass:a", "targetKind": "clip", "targetId": "clip:bass:a", "orderIndex": 0, "orderPath": [0, 0, 0, 0], "evidence": "catalog_migration"},
        {"id": "edge:contains:clip:note", "type": "contains", "sourceKind": "clip", "sourceId": "clip:bass:a", "targetKind": "note", "targetId": "note:test:1", "orderIndex": 0, "orderPath": [0, 0, 0, 0, 0], "evidence": "catalog_migration"},
        {"id": "edge:contains:track:instance:1", "type": "contains", "sourceKind": "instrument_role", "sourceId": "track:bass:a", "targetKind": "pattern_instance", "targetId": "instance:bass:a:1", "orderIndex": 1, "orderPath": [0, 0, 0, 1], "evidence": "catalog_migration"},
        {"id": "edge:contains:track:instance:repeat", "type": "contains", "sourceKind": "instrument_role", "sourceId": "track:bass:a", "targetKind": "pattern_instance", "targetId": "instance:bass:a:repeat", "orderIndex": 2, "orderPath": [0, 0, 0, 2], "evidence": "catalog_migration"},
        {"id": "edge:contains:track:instance:variation", "type": "contains", "sourceKind": "instrument_role", "sourceId": "track:bass:a", "targetKind": "pattern_instance", "targetId": "instance:bass:a:variation", "orderIndex": 3, "orderPath": [0, 0, 0, 3], "evidence": "catalog_migration"},
        {"id": "edge:instantiates:1", "type": "instantiates", "sourceKind": "pattern_instance", "sourceId": "instance:bass:a:1", "targetKind": "canonical_pattern", "targetId": "pattern:bass:a", "orderIndex": null, "orderPath": null, "evidence": "catalog_migration"},
        {"id": "edge:instantiates:repeat", "type": "instantiates", "sourceKind": "pattern_instance", "sourceId": "instance:bass:a:repeat", "targetKind": "canonical_pattern", "targetId": "pattern:bass:a", "orderIndex": null, "orderPath": null, "evidence": "catalog_migration"},
        {"id": "edge:instantiates:variation", "type": "instantiates", "sourceKind": "pattern_instance", "sourceId": "instance:bass:a:variation", "targetKind": "canonical_pattern", "targetId": "pattern:bass:a", "orderIndex": null, "orderPath": null, "evidence": "catalog_migration"},
        {"id": "edge:repetition", "type": "repetition_of", "sourceKind": "pattern_instance", "sourceId": "instance:bass:a:repeat", "targetKind": "pattern_instance", "targetId": "instance:bass:a:1", "orderIndex": null, "orderPath": null, "evidence": "catalog_relationship"},
        {"id": "edge:variation", "type": "variation_of", "sourceKind": "pattern_instance", "sourceId": "instance:bass:a:variation", "targetKind": "canonical_pattern", "targetId": "pattern:bass:a", "orderIndex": null, "orderPath": null, "evidence": "catalog_relationship"},
        {"id": "edge:section-family", "type": "belongs_to_family", "sourceKind": "section", "sourceId": "section:a", "targetKind": "section_family", "targetId": "section-family:test:a", "orderIndex": null, "orderPath": null, "evidence": "catalog_migration"},
        {"id": "edge:variation-family", "type": "belongs_to_family", "sourceKind": "canonical_pattern", "sourceId": "pattern:bass:a", "targetKind": "variation_family", "targetId": "variation-family:test:bass", "orderIndex": null, "orderPath": null, "evidence": "catalog_migration"},
        {"id": "edge:collection", "type": "belongs_to_family", "sourceKind": "canonical_pattern", "sourceId": "pattern:bass:a", "targetKind": "pattern_collection", "targetId": "collection:test:bass", "orderIndex": null, "orderPath": null, "evidence": "catalog_migration"},
        {"id": "edge:imported", "type": "imported_from", "sourceKind": "canonical_pattern", "sourceId": "pattern:bass:a", "targetKind": "catalog_source", "targetId": "catalog:test", "orderIndex": null, "orderPath": null, "evidence": "catalog_migration"}
      ]
    })json";

    auto project = parseProjectGraphJson(projectJson);
    CHECK(project.metadata.projectId == "project:migrated:test");
    CHECK(project.completeSongId == "song-root:test");
    CHECK(project.tempoMap.size() == 1);
    CHECK(project.tempoMap[0].bpm == 150.0);
    CHECK(project.timeSignatureMap[0].numerator == 3);
    CHECK(project.keyMap[0].root == "E");
    CHECK(project.sections.size() == 2);
    CHECK(project.subsectionSkeletons.size() == 1);
    CHECK(project.tracks.size() == 1);
    CHECK(project.clips.size() == 1);
    CHECK(project.clips[0].notes.size() == 1);
    CHECK(project.clips[0].notes[0].source == "catalog_s_notes");
    CHECK(project.patternInstances.size() == 3);
    CHECK(project.patternInstances[1].materialRole == MaterialRole::Repetition);
    CHECK(project.relationships.size() == 18);
    CHECK(validateProjectState(project).empty());

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.tempoMap[0].bpm == 150.0);
    CHECK(parsed.timeSignatureMap[0].numerator == 3);
    CHECK(parsed.keyMap[0].mode == "minor");
    CHECK(parsed.canonicalPatterns[0].sourceCatalogId == "catalog:test");
    CHECK(parsed.clips[0].notes[0].pitch == 40);
}

void testProjectGraphJsonImportsRawMidiProvenance() {
    const std::string projectJson = R"json({
      "schemaVersion": "musicgraph-project/v1",
      "projectId": "project:midi:demo",
      "title": "Demo MIDI Import",
      "tempoMap": [{"beat": 0, "bpm": 120}],
      "timeSignatureMap": [{"beat": 0, "numerator": 4, "denominator": 4}],
      "keyMap": [{"beat": 0, "root": "C", "mode": "major"}],
      "songStructure": {
        "rootNode": {
          "id": "song-root:midi:demo",
          "kind": "complete_song",
          "childEdgeIds": ["edge:contains:midi:root:section"]
        }
      },
      "catalogSources": [
        {"id": "catalog:midi:demo", "path": "demo.mid", "schemaVersion": "standard-midi-file"}
      ],
      "rawPerformanceEvents": [
        {"id": "raw:midi:demo:1:on", "type": "note_on", "beat": 0, "pitch": 60, "velocity": 100},
        {"id": "raw:midi:demo:1:off", "type": "note_off", "beat": 1, "pitch": 60, "velocity": 0}
      ],
      "sections": [
        {"id": "section:midi:demo:imported", "name": "Imported MIDI", "purpose": "imported_midi", "loop": {"startBeat": 0, "endBeat": 4}}
      ],
      "subsectionSkeletons": [
        {"id": "skeleton:midi:demo:imported", "sectionId": "section:midi:demo:imported", "function": "imported_midi"}
      ],
      "instrumentRoleTracks": [
        {"id": "track:midi:demo:t1-ch1", "sectionId": "section:midi:demo:imported", "role": "lead", "instrumentSlotId": "instrument:builtin:sine"}
      ],
      "clips": [
        {
          "id": "clip:midi:demo:t1-ch1",
          "sectionId": "section:midi:demo:imported",
          "trackId": "track:midi:demo:t1-ch1",
          "notes": [
            {
              "id": "note:midi:demo:t1-ch1:1",
              "pitch": 60,
              "velocity": 100,
              "startBeat": 0,
              "durationBeats": 1,
              "channel": 1,
              "source": "imported_midi",
              "rawPerformanceEventIds": ["raw:midi:demo:1:on", "raw:midi:demo:1:off"]
            }
          ]
        }
      ],
      "canonicalPatterns": [],
      "patternInstances": [],
      "patternCollections": [],
      "sectionFamilies": [],
      "variationFamilies": [],
      "callResponseGroups": [],
      "relationships": [
        {"id": "edge:contains:midi:root:section", "type": "contains", "sourceKind": "complete_song", "sourceId": "song-root:midi:demo", "targetKind": "section", "targetId": "section:midi:demo:imported", "orderIndex": 0, "orderPath": [0], "evidence": "midi_import"},
        {"id": "edge:contains:midi:section:skeleton", "type": "contains", "sourceKind": "section", "sourceId": "section:midi:demo:imported", "targetKind": "subsection_skeleton", "targetId": "skeleton:midi:demo:imported", "orderIndex": 0, "orderPath": [0, 0], "evidence": "midi_import"},
        {"id": "edge:contains:midi:skeleton:track", "type": "contains", "sourceKind": "subsection_skeleton", "sourceId": "skeleton:midi:demo:imported", "targetKind": "instrument_role", "targetId": "track:midi:demo:t1-ch1", "orderIndex": 0, "orderPath": [0, 0, 0], "evidence": "midi_import"},
        {"id": "edge:contains:midi:track:clip", "type": "contains", "sourceKind": "instrument_role", "sourceId": "track:midi:demo:t1-ch1", "targetKind": "clip", "targetId": "clip:midi:demo:t1-ch1", "orderIndex": 0, "orderPath": [0, 0, 0, 0], "evidence": "midi_import"},
        {"id": "edge:contains:midi:clip:note", "type": "contains", "sourceKind": "clip", "sourceId": "clip:midi:demo:t1-ch1", "targetKind": "note", "targetId": "note:midi:demo:t1-ch1:1", "orderIndex": 0, "orderPath": [0, 0, 0, 0, 0], "evidence": "midi_import"}
      ]
    })json";

    auto project = parseProjectGraphJson(projectJson);
    CHECK(project.rawPerformanceEvents.size() == 2);
    CHECK(project.rawPerformanceEvents[0].id == "raw:midi:demo:1:on");
    CHECK(project.clips[0].notes[0].source == "imported_midi");
    CHECK(project.clips[0].notes[0].rawPerformanceEventIds.size() == 2);
    CHECK(validateProjectState(project).empty());

    auto parsed = parseProjectState(serializeProjectState(project));
    CHECK(validateProjectState(parsed).empty());
    CHECK(parsed.rawPerformanceEvents.size() == 2);
    CHECK(parsed.clips[0].notes[0].rawPerformanceEventIds[1] == "raw:midi:demo:1:off");

    auto midi = exportProjectToMidiFile(parsed, 480);
    CHECK(containsBytes(midi, {0x90, 60, 100}));
}

void testProjectGraphInspectionSummarizesStructureAndLineage() {
    auto project = createCheckpointProject();
    Proposal proposal;
    proposal.id = "proposal:inspection";
    proposal.sectionId = "section:a";
    proposal.instrumentRole = "bass";
    proposal.trackId = "track:bass";
    proposal.notes.push_back({"", 43, 88, 1.0, 0.5, "pending_proposal", {"catalog:mmx"}, {}});
    proposal.notes.push_back({"", 45, 82, 1.75, 0.5, "pending_proposal", {"catalog:mmx"}, {}});
    addPendingProposal(project, proposal);
    recordQuantizedMidiNote(project, "section:a", "track:bass", 40, 96, 0.0, 0.25, 0.25);
    auto accepted = acceptProposalIntoProject(project, "proposal:inspection");
    CHECK(accepted.committedNotes.size() == 2);

    auto inspection = inspectProjectGraph(project, "section:a", "track:bass");

    CHECK(inspection.sectionCount == 1);
    CHECK(inspection.subsectionSkeletonCount == 1);
    CHECK(inspection.trackCount == 1);
    CHECK(inspection.clipCount == 1);
    CHECK(inspection.noteCount == 3);
    CHECK(inspection.canonicalPatternCount == 1);
    CHECK(inspection.patternInstanceCount == 5);
    CHECK(inspection.patternCollectionCount == 1);
    CHECK(inspection.sectionFamilyCount == 1);
    CHECK(inspection.variationFamilyCount == 1);
    CHECK(inspection.callResponseGroupCount == 1);
    CHECK(inspection.proposalCount == 1);
    CHECK(inspection.currentSectionPurpose == "main_theme");
    CHECK(inspection.currentSectionFamilyId == "section-family:main-theme");
    CHECK(inspection.currentSectionFamilyName == "Main theme sections");
    CHECK(inspection.currentSectionFamilyMode == "new");
    CHECK(inspection.currentSectionSkeletonCount == 1);
    CHECK(inspection.currentSectionTrackCount == 1);
    CHECK(inspection.currentSectionClipCount == 1);
    CHECK(inspection.currentSectionNoteCount == 3);
    CHECK(inspection.currentSectionPatternInstanceCount == 5);
    CHECK(inspection.currentTrackRole == "bass");
    CHECK(inspection.currentTrackNoteCount == 3);
    CHECK(inspection.currentTrackPatternInstanceCount == 5);
    CHECK(inspection.currentTrackCanonicalPatternIds.size() == 1);
    CHECK(inspection.currentTrackCanonicalPatternIds[0] == "pattern:bass:a");
    CHECK(inspection.currentTrackVariationFamilies.size() == 1);
    CHECK(inspection.currentTrackVariationFamilies[0].id == "variation-family:bass:a");
    CHECK(inspection.currentTrackVariationFamilies[0].variationType == "motif_variation");
    CHECK(inspection.currentTrackPatternCollections.size() == 1);
    CHECK(inspection.currentTrackPatternCollections[0].id == "collection:mmx:bass");
    CHECK(inspection.currentTrackPatternCollections[0].name == "MMX bass motifs");
    CHECK(inspection.currentTrackCallResponseGroups.size() == 1);
    CHECK(inspection.currentTrackCallResponseGroups[0].id == "call-response:checkpoint:a");
    CHECK(inspection.currentTrackCallResponseGroups[0].name == "Checkpoint call response");
    CHECK(inspection.repetitionEdgeCount == 1);
    CHECK(inspection.variationEdgeCount == 1);
    CHECK(inspection.rhythmicVariationEdgeCount == 1);
    CHECK(inspection.simplificationEdgeCount == 1);
    CHECK(inspection.importedFromEdgeCount == 1);
    CHECK(inspection.proposalProvenanceEdgeCount == 2);
}

} // namespace

int main() {
    try {
        testNextGridPolicy();
        testLoopSplitAndWrap();
        testRelationshipValidation();
        testSiblingOrderValidation();
        testProposalAcceptance();
        testProposalJsonParsingAndAddPendingValidation();
        testProposalCatalogEvidenceValidationAgainstContext();
        testProposalContextJsonExport();
        testSectionRangeValidation();
        testProjectMetadataRoundTrip();
        testImportSummaryShape();
        testCatalogPreviewJsonParsing();
        testInstrumentCatalogJsonParsing();
        testTrackInstrumentAssignmentUsesCatalog();
        testProjectStateCreatesNewSongProject();
        testProjectStateUpdatesProjectTempoMap();
        testProjectStateRecordingProposalAndPersistence();
        testRawMidiEventsCanBeCapturedBeforeCommit();
        testProjectStateAddsSectionsAndUpdatesLoopBounds();
        testProjectStateAddsMultipleRoleTracksToSection();
        testProjectStateDuplicatesSectionAsVariation();
        testProjectHistoryUndoRedoSnapshots();
        testProjectStateRejectsInvalidSectionCommands();
        testLoopPlaybackSchedulingWindow();
        testTrackMuteSoloRecordArmStateFiltersSectionPlayback();
        testLoopTransportAdvancesSelectedTrack();
        testLoopTransportSchedulesQuantizedMonitoring();
        testProposalAuditionSchedulingWindow();
        testLoopTransportOverdubRecordsAcrossWrap();
        testCommittedNoteEditingAndDeletion();
        testDrawnNotesAreCommittedWithoutRawMidiProvenance();
        testSelectedNoteBatchEditingAndDeletion();
        testClipNotesPromoteToCanonicalPattern();
        testProposalLifecycleAuditionEditRejectAndPartialAccept();
        testProposalAcceptanceRejectsLegacyInvalidMaterial();
        testProposalAuditionRejectsLegacyInvalidMaterial();
        testProjectStateValidationRejectsPersistedInvalidProposalMaterial();
        testProjectStateValidationAcceptsProposalReviewHistory();
        testProjectStateValidatesNestedSiblingOrder();
        testProjectStateRejectsDanglingRootSection();
        testProjectStateRejectsUnrootedSection();
        testProjectStateRejectsMalformedOrderPathPrefix();
        testProjectStateRejectsClipTrackSectionMismatch();
        testProjectStateRequiresStructuralContainsEdges();
        testProjectStateRejectsMissingCanonicalPatternProvenance();
        testCheckpointGraphFixtureRoundTripsStructure();
        testProposalRequiresExplicitTargetTrack();
        testPendingProposalImportValidation();
        testProjectExportsStandardMidiFile();
        testProjectExportsEmptyMidiFileWithTrackNames();
        testClipTakeLanesRoundTripAndDrivePlayback();
        testProjectGraphJsonImportsIntoProjectState();
        testProjectGraphJsonImportsRawMidiProvenance();
        testProjectGraphInspectionSummarizesStructureAndLineage();

        std::cout << "musicgraph_domain_tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
