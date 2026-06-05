#!/usr/bin/env python3

from __future__ import annotations

import importlib.util
from pathlib import Path
from collections import Counter
import tempfile
import unittest


REPO_ROOT = Path(__file__).resolve().parents[2]


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


import_old_corpus = load_module(
    "import_old_corpus",
    REPO_ROOT / "tools" / "import_old_corpus" / "import_old_corpus.py",
)
export_proposal_context = load_module(
    "export_proposal_context",
    REPO_ROOT / "tools" / "export_proposal_context" / "export_proposal_context.py",
)
query_catalog = load_module(
    "query_catalog",
    REPO_ROOT / "tools" / "query_catalog" / "query_catalog.py",
)
migrate_catalog_song = load_module(
    "migrate_catalog_song",
    REPO_ROOT / "tools" / "migrate_catalog_song" / "migrate_catalog_song.py",
)
migrate_catalog_corpus = load_module(
    "migrate_catalog_corpus",
    REPO_ROOT / "tools" / "migrate_catalog_corpus" / "migrate_catalog_corpus.py",
)
validate_project_graph = load_module(
    "validate_project_graph",
    REPO_ROOT / "tools" / "validate_project_graph" / "validate_project_graph.py",
)
summarize_project_graph = load_module(
    "summarize_project_graph",
    REPO_ROOT / "tools" / "summarize_project_graph" / "summarize_project_graph.py",
)
validate_corpus_migration = load_module(
    "validate_corpus_migration",
    REPO_ROOT / "tools" / "validate_corpus_migration" / "validate_corpus_migration.py",
)
project_arrangement_projection = load_module(
    "project_arrangement_projection",
    REPO_ROOT / "tools" / "project_arrangement_projection" / "project_arrangement_projection.py",
)
sequencer_projection_smoke = load_module(
    "sequencer_projection_smoke",
    REPO_ROOT / "tools" / "sequencer_projection_smoke" / "sequencer_projection_smoke.py",
)
sequencer_capture_smoke = load_module(
    "sequencer_capture_smoke",
    REPO_ROOT / "tools" / "sequencer_capture_smoke" / "sequencer_capture_smoke.py",
)
import_midi_project = load_module(
    "import_midi_project",
    REPO_ROOT / "tools" / "import_midi_project" / "import_midi_project.py",
)


class QueryArgs:
    def __init__(self, **overrides):
        self.style = ""
        self.section_purpose = ""
        self.instrument_role = ""
        self.subsection_function = ""
        self.loop_policy = ""
        self.relationship_type = ""
        self.section_family = ""
        self.skeleton = ""
        self.pitch_class = []
        self.duration_tick = []
        self.onset_interval_tick = []
        self.limit = 10
        for key, value in overrides.items():
            setattr(self, key, value)


class CatalogToolTests(unittest.TestCase):
    def test_midi_import_builds_valid_project_graph_with_raw_provenance(self) -> None:
        midi_bytes = import_midi_project.demo_midi_bytes()
        project = import_midi_project.build_project_from_midi(midi_bytes, Path("demo-midi-import.mid"))

        self.assertEqual(import_midi_project.validate_imported_project(project, midi_bytes), [])
        self.assertEqual(validate_project_graph.validate_project(project), [])
        self.assertEqual(project["midiImport"]["schemaVersion"], "musicgraph-midi-import/v1")
        self.assertEqual(project["midiImport"]["counts"]["importedTracks"], 1)
        self.assertEqual(project["midiImport"]["counts"]["importedNotes"], 2)
        self.assertEqual(project["midiImport"]["counts"]["rawPerformanceEvents"], 4)
        self.assertEqual(project["tempoMap"][0]["bpm"], 120.0)
        self.assertEqual(project["sections"][0]["purpose"], "imported_midi")
        self.assertEqual(project["subsectionSkeletons"][0]["function"], "imported_midi")
        notes = project["clips"][0]["notes"]
        self.assertEqual(notes[0]["pitch"], 60)
        self.assertEqual(notes[0]["durationBeats"], 1.0)
        self.assertEqual(notes[0]["rawPerformanceEventIds"][0], project["rawPerformanceEvents"][0]["id"])
        note_edges = [
            edge
            for edge in project["relationships"]
            if edge["type"] == "contains" and edge["targetKind"] == "note"
        ]
        self.assertEqual(len(note_edges), 2)

    def test_midi_import_prepends_beat_zero_timing_defaults_for_late_meta_events(self) -> None:
        header = (
            b"MThd"
            + (6).to_bytes(4, "big")
            + (1).to_bytes(2, "big")
            + (2).to_bytes(2, "big")
            + (480).to_bytes(2, "big")
        )
        conductor = import_midi_project.track_chunk([
            import_midi_project.vlq(0) + b"\xff\x03\x09Conductor",
            import_midi_project.vlq(480) + b"\xff\x51\x03\x09\x27\xc0",
            import_midi_project.vlq(0) + b"\xff\x58\x04\x03\x02\x18\x08",
            import_midi_project.vlq(0) + b"\xff\x2f\x00",
        ])
        lead = import_midi_project.track_chunk([
            import_midi_project.vlq(0) + b"\xff\x03\x04Lead",
            import_midi_project.vlq(0) + bytes([0x90, 60, 100]),
            import_midi_project.vlq(480) + bytes([60, 0]),
            import_midi_project.vlq(0) + b"\xff\x2f\x00",
        ])
        midi_bytes = header + conductor + lead

        project = import_midi_project.build_project_from_midi(midi_bytes, Path("late-timing.mid"))

        self.assertEqual(validate_project_graph.validate_project(project), [])
        self.assertEqual(project["tempoMap"][0], {"beat": 0.0, "bpm": 120.0})
        self.assertEqual(project["tempoMap"][1], {"beat": 1.0, "bpm": 100.0})
        self.assertEqual(project["timeSignatureMap"][0], {"beat": 0.0, "numerator": 4, "denominator": 4})
        self.assertEqual(project["timeSignatureMap"][1], {"beat": 1.0, "numerator": 3, "denominator": 4})

    def test_midi_import_validation_rejects_missing_raw_event_reference(self) -> None:
        midi_bytes = import_midi_project.demo_midi_bytes()
        project = import_midi_project.build_project_from_midi(midi_bytes, Path("demo-midi-import.mid"))
        project["clips"][0]["notes"][0]["rawPerformanceEventIds"][0] = "raw:missing"

        issues = import_midi_project.validate_imported_project(project, midi_bytes)

        self.assertIn("notes[0] references missing raw performance event: raw:missing", issues)
        self.assertIn("clips[0].notes[0] references missing raw performance event: raw:missing", issues)

    def test_project_graph_validator_rejects_raw_performance_event_drift(self) -> None:
        project = import_midi_project.build_project_from_midi(
            import_midi_project.demo_midi_bytes(),
            Path("demo-midi-import.mid"),
        )
        project["rawPerformanceEvents"][0]["type"] = "control_change"
        project["rawPerformanceEvents"][1]["pitch"] = 200
        project["rawPerformanceEvents"].append(dict(project["rawPerformanceEvents"][0]))
        project["clips"][0]["notes"][1]["rawPerformanceEventIds"].append("")

        issues = validate_project_graph.validate_project(project)

        self.assertIn("duplicate endpoint id: raw_performance_event:raw:midi:demo-midi-import:t2-ch1:1:on", issues)
        self.assertIn("rawPerformanceEvents[0].type must be note_on or note_off", issues)
        self.assertIn("rawPerformanceEvents[1].pitch must be 0..127", issues)
        self.assertIn("clips[0].notes[1].rawPerformanceEventIds[2] must be a non-empty string", issues)

    def test_project_graph_validator_rejects_timing_map_drift(self) -> None:
        project = import_midi_project.build_project_from_midi(
            import_midi_project.demo_midi_bytes(),
            Path("demo-midi-import.mid"),
        )
        project["tempoMap"] = [
            {"beat": 1.0, "bpm": 0},
            {"beat": 0.5, "bpm": 120.0},
        ]
        project["timeSignatureMap"] = [
            {"beat": 0.0, "numerator": 0, "denominator": 3},
        ]
        project["keyMap"] = [
            {"beat": 0.0, "root": "", "mode": False},
        ]

        issues = validate_project_graph.validate_project(project)

        self.assertIn("tempoMap[0].beat must be 0", issues)
        self.assertIn("tempoMap[0].bpm must be a finite positive number", issues)
        self.assertIn("tempoMap[1].beat must be greater than the previous entry", issues)
        self.assertIn("timeSignatureMap[0].numerator must be 1..255", issues)
        self.assertIn("timeSignatureMap[0].denominator must be a positive power of two", issues)
        self.assertIn("keyMap[0].root must be a non-empty string", issues)
        self.assertIn("keyMap[0].mode must be a non-empty string", issues)

    def test_importer_preserves_section_plans_and_role_assets(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")

        self.assertEqual(catalog["schemaVersion"], "musicgraph-catalog/v1")
        self.assertEqual(catalog["summary"]["songs"], 11)
        self.assertGreater(catalog["summary"]["sections"], 0)

        songs = {song["songId"]: song for song in catalog["songs"]}
        launch_octopus = songs["launch_octopus"]
        self.assertEqual(launch_octopus["sections"], len(launch_octopus["sectionPlans"]))
        self.assertGreaterEqual(len(launch_octopus["sectionPlans"]), 5)
        self.assertIn("slap bass 1", launch_octopus["roleAssets"])

        part_a = next(section for section in launch_octopus["sectionPlans"] if section["sectionPurpose"] == "main_theme")
        self.assertEqual(part_a["primitiveType"], "section_container")
        self.assertIn("assetManifest", part_a)
        self.assertGreater(part_a["assetManifest"]["assetCount"], 0)

        self.assertEqual(len(launch_octopus["patternDetails"]), launch_octopus["patterns"])
        self.assertEqual(len(launch_octopus["patternInstanceDetails"]), launch_octopus["patternInstances"])
        self.assertEqual(len(launch_octopus["relationshipEdges"]), launch_octopus["relationships"])
        root_pattern = launch_octopus["patternDetails"][0]
        self.assertEqual(root_pattern["primitiveType"], "complete_song")
        root_instance = launch_octopus["patternInstanceDetails"][0]
        self.assertEqual(root_instance["materialRole"], "song_root")
        contains_edges = [
            edge for edge in launch_octopus["relationshipEdges"]
            if edge["oldType"] == "parent_child"
        ]
        self.assertTrue(contains_edges)
        self.assertEqual(contains_edges[0]["edgeType"], "contains")
        self.assertEqual(contains_edges[0]["sourceKind"], "catalog_pattern")
        self.assertTrue(launch_octopus["sourceSettingsRefs"])
        self.assertTrue(launch_octopus["sourceSettingsRefs"][0]["exists"])
        self.assertGreater(launch_octopus["sourceSettingsRefs"][0]["patternCount"], 0)

    def test_proposal_context_ranks_by_section_purpose_and_role_assets(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-checkpoint.graph.json")
        context = export_proposal_context.build_context(
            project,
            catalog,
            "write a bassline for the current section in the style of MMX",
            "section:a",
            "track:bass",
            3,
            "mmx",
        )

        hints = context["catalog"]["relevanceHints"]
        self.assertEqual(len(hints), 3)
        top_hint = hints[0]
        self.assertGreater(top_hint["sectionPurposeMatches"], 0)
        self.assertGreater(top_hint["roleAssetMatches"], 0)
        self.assertTrue(top_hint["matchingSections"])
        self.assertEqual(top_hint["matchingSections"][0]["sectionPurpose"], "main_theme")
        self.assertTrue(top_hint["matchingSections"][0]["roleAssetLabels"])
        self.assertEqual(context["graph"]["sectionFamilies"][0]["id"], "section-family:main-theme")
        self.assertEqual(context["graph"]["variationFamilies"][0]["id"], "variation-family:bass:a")
        self.assertEqual(context["graph"]["callResponseGroups"][0]["id"], "call-response:checkpoint:a")
        self.assertEqual(context["graph"]["primitiveInventory"]["structural"]["complete_song"], 1)
        self.assertEqual(context["graph"]["primitiveInventory"]["functions"]["sectionPurposes"]["main_theme"], 1)
        self.assertEqual(context["graph"]["generationPipeline"][0]["function"], "instantiate_complete_song")
        self.assertEqual(context["graph"]["generationPipeline"][1]["function"], "decompose_song_root")
        self.assertTrue(any(step["function"] == "resolve_role_layer" for step in context["graph"]["generationPipeline"]))
        self.assertEqual(context["graph"]["recursiveDecomposition"]["kind"], "complete_song")
        self.assertTrue(context["graph"]["recursiveDecomposition"]["children"])
        query_evidence = context["catalog"]["queryEvidence"]
        self.assertEqual(query_evidence["schemaVersion"], "musicgraph-catalog-query/v1")
        self.assertTrue(query_evidence["results"])
        self.assertIn("role_asset", query_evidence["results"][0]["evidence"])
        self.assertEqual(context["catalog"]["musicalQuery"]["source"], "none")
        self.assertEqual(context["catalog"]["musicalQuery"]["noteCount"], 0)
        self.assertEqual(query_evidence["query"]["pitchClasses"], [])
        self.assertEqual(query_evidence["query"]["durationTicks"], [])

    def test_proposal_context_derives_catalog_query_fingerprint_from_current_track_notes(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        context = export_proposal_context.build_context(
            project,
            catalog,
            "write a variation using the current bass rhythm",
            "section:a",
            "track:bass:a",
            3,
        )

        musical_query = context["catalog"]["musicalQuery"]
        self.assertEqual(musical_query["source"], "current_target_track_notes")
        self.assertEqual(musical_query["ticksPerBeat"], 384)
        self.assertEqual(musical_query["noteCount"], 1)
        self.assertEqual(musical_query["pitchClasses"], [4])
        self.assertEqual(musical_query["durationTicks"], [192])
        self.assertEqual(musical_query["onsetIntervalTicks"], [])
        query = context["catalog"]["queryEvidence"]["query"]
        self.assertEqual(query["pitchClasses"], [4])
        self.assertEqual(query["durationTicks"], [192])
        self.assertEqual(query["onsetIntervalTicks"], [])
        self.assertEqual(validate_project_graph.validate_project(project), [])

    def test_importer_adds_harmonic_fingerprints_when_source_notes_exist(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        songs = {song["songId"]: song for song in catalog["songs"]}
        flame_mammoth = songs["mmx_flame_mammoth_stage"]

        fingerprinted = [
            pattern for pattern in flame_mammoth["patternDetails"]
            if "harmonicFingerprint" in pattern
        ]
        self.assertTrue(fingerprinted)

        return_theme = next(
            pattern for pattern in fingerprinted
            if pattern["name"] == "return of Theme A"
        )
        fingerprint = return_theme["harmonicFingerprint"]
        self.assertEqual(fingerprint["noteCount"], 6)
        self.assertEqual(fingerprint["pitchRange"], {"low": 29, "high": 34})
        self.assertEqual(fingerprint["bassPitchClass"], 5)
        self.assertEqual(fingerprint["strongestPitchClass"], 8)
        self.assertEqual(fingerprint["uniquePitchClasses"], [5, 8, 10])
        self.assertEqual(fingerprint["durationWeightedPitchClassCounts"][8], 432)
        rhythm = return_theme["rhythmicFingerprint"]
        self.assertEqual(rhythm["noteCount"], 6)
        self.assertEqual(rhythm["spanTicks"], 624)
        self.assertEqual(rhythm["totalDurationTicks"], 624)
        self.assertEqual(rhythm["smallestGridTicks"], 48)
        self.assertEqual(rhythm["uniqueDurationTicks"], [48, 96, 288])
        self.assertEqual(rhythm["durationTickCounts"], {"48": 3, "96": 2, "288": 1})
        self.assertEqual(rhythm["onsetIntervalTicks"], [48, 96])

    def test_catalog_query_ranks_role_purpose_and_relationship_evidence(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        result = query_catalog.query_catalog(
            catalog,
            QueryArgs(
                style="mmx",
                section_purpose="main_theme",
                instrument_role="bass",
                relationship_type="variation",
                limit=5,
            ),
        )

        self.assertEqual(result["schemaVersion"], "musicgraph-catalog-query/v1")
        self.assertEqual(result["resultCount"], 5)
        top = result["results"][0]
        self.assertEqual(top["resultType"], "section")
        self.assertEqual(top["sectionPurpose"], "main_theme")
        self.assertIn("role_asset", top["evidence"])
        self.assertIn("section_purpose", top["evidence"])
        self.assertIn("relationship_type", top["evidence"])
        self.assertTrue(any("bass" in label for label in top["roleAssetLabels"]))
        self.assertGreater(top["relationshipTypeCount"], 0)

    def test_catalog_query_can_load_raw_index_and_filter_harmonic_pitch_class(self) -> None:
        catalog = query_catalog.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        result = query_catalog.query_catalog(
            catalog,
            QueryArgs(
                style="flame",
                pitch_class=[8],
                limit=10,
            ),
        )

        pattern_results = [
            item for item in result["results"]
            if item["resultType"] == "pattern"
        ]
        self.assertTrue(pattern_results)
        self.assertTrue(any(8 in item["matchedPitchClasses"] for item in pattern_results))
        self.assertTrue(all("flame" in item["songId"] for item in pattern_results))

    def test_catalog_query_filters_rhythmic_fingerprint(self) -> None:
        catalog = query_catalog.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        result = query_catalog.query_catalog(
            catalog,
            QueryArgs(
                style="flame",
                duration_tick=[288],
                onset_interval_tick=[48],
                limit=10,
            ),
        )

        pattern_results = [
            item for item in result["results"]
            if item["resultType"] == "pattern"
        ]
        self.assertTrue(pattern_results)
        self.assertIn("rhythmic_duration", pattern_results[0]["evidence"])
        self.assertIn("rhythmic_onset_interval", pattern_results[0]["evidence"])
        self.assertTrue(any(288 in item["matchedDurationTicks"] for item in pattern_results))
        self.assertTrue(any(48 in item["matchedOnsetIntervalTicks"] for item in pattern_results))
        self.assertTrue(all("flame" in item["songId"] for item in pattern_results))

    def test_catalog_song_migration_exports_recursive_project_graph(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "launch_octopus")

        self.assertEqual(project["schemaVersion"], "musicgraph-project/v1")
        self.assertEqual(project["projectId"], "project:migrated:launch_octopus")
        self.assertEqual(len(project["sections"]), 5)
        self.assertEqual(project["migration"]["sourceCounts"]["patterns"], 31)
        self.assertEqual(len(project["canonicalPatterns"]), 31)
        self.assertTrue(project["subsectionSkeletons"])
        self.assertTrue(project["instrumentRoleTracks"])
        self.assertEqual(len(project["clips"]), len(project["instrumentRoleTracks"]))
        self.assertEqual(len(project["patternInstances"]), project["migration"]["sourceCounts"]["patternInstances"] - 1)

        root_edges = [
            edge for edge in project["relationships"]
            if edge["sourceKind"] == "complete_song" and edge["targetKind"] == "section"
        ]
        self.assertEqual(len(root_edges), 5)
        self.assertEqual(root_edges[0]["orderPath"], [0])
        self.assertEqual(project["songStructure"]["rootNode"]["childEdgeIds"][0], root_edges[0]["id"])

        first_section_id = project["sections"][0]["id"]
        section_to_skeleton = [
            edge for edge in project["relationships"]
            if edge["sourceId"] == first_section_id and edge["targetKind"] == "subsection_skeleton"
        ]
        self.assertTrue(section_to_skeleton)
        skeleton_to_track = [
            edge for edge in project["relationships"]
            if edge["sourceId"] == section_to_skeleton[0]["targetId"] and edge["targetKind"] == "instrument_role"
        ]
        self.assertTrue(skeleton_to_track)
        track_to_clip = [
            edge for edge in project["relationships"]
            if edge["sourceId"] == skeleton_to_track[0]["targetId"] and edge["targetKind"] == "clip"
        ]
        self.assertTrue(track_to_clip)

        instantiates = [
            edge for edge in project["relationships"]
            if edge["type"] == "instantiates"
        ]
        section_instances = [
            edge for edge in project["relationships"]
            if edge["sourceKind"] == "section" and edge["targetKind"] == "pattern_instance"
        ]
        imported = [
            edge for edge in project["relationships"]
            if edge["type"] == "imported_from"
        ]
        self.assertEqual(len(instantiates), len(project["patternInstances"]))
        self.assertEqual(len(section_instances), len(project["sections"]))
        self.assertEqual(len(imported), len(project["canonicalPatterns"]))
        self.assertTrue(project["sectionFamilies"])
        self.assertTrue(project["patternCollections"])
        self.assertEqual(validate_project_graph.validate_project(project), [])

    def test_catalog_song_migration_preserves_lineage_relationships(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "mmx_armored_armadillo_stage")

        relationship_counts = Counter(edge["type"] for edge in project["relationships"])
        self.assertEqual(relationship_counts["repetition_of"], 52)
        self.assertEqual(relationship_counts["variation_of"], 25)
        self.assertEqual(relationship_counts["rhythmic_variation_of"], 6)
        self.assertGreater(relationship_counts["belongs_to_family"], 0)
        self.assertGreater(len(project["migration"]["skippedUncontainedPatternInstanceIds"]), 0)
        self.assertEqual(validate_project_graph.validate_project(project), [])

    def test_catalog_corpus_migration_validates_all_songs_and_lineage_totals(self) -> None:
        manifest = migrate_catalog_corpus.migrate_corpus(REPO_ROOT / "heuristic_exports" / "index.json")

        self.assertEqual(manifest["schemaVersion"], "musicgraph-corpus-migration/v1")
        self.assertEqual(manifest["songCount"], 11)
        self.assertEqual(manifest["validSongCount"], 11)
        self.assertEqual(manifest["invalidSongCount"], 0)
        self.assertEqual(manifest["aggregateRelationshipCounts"]["repetition_of"], 233)
        self.assertEqual(manifest["aggregateRelationshipCounts"]["variation_of"], 159)
        self.assertEqual(manifest["aggregateRelationshipCounts"]["rhythmic_variation_of"], 31)
        self.assertEqual(manifest["aggregateMigratedCounts"]["canonicalPatterns"], 834)
        self.assertGreater(manifest["skippedUncontainedPatternInstanceCount"], 0)
        self.assertTrue(all(song["valid"] for song in manifest["songs"]))

    def test_catalog_song_migration_can_materialize_available_source_notes(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "mmx_flame_mammoth_stage", REPO_ROOT / "user_settings")

        clips_with_notes = [clip for clip in project["clips"] if clip["notes"]]
        note_count = sum(len(clip["notes"]) for clip in clips_with_notes)
        note_edges = [
            edge for edge in project["relationships"]
            if edge["sourceKind"] == "clip" and edge["targetKind"] == "note"
        ]
        self.assertEqual(project["migration"]["migratedCounts"]["materializedNotes"], 30)
        self.assertEqual(note_count, 30)
        self.assertEqual(len(note_edges), 30)
        self.assertEqual(clips_with_notes[0]["notes"][0]["source"], "catalog_s_notes")
        self.assertEqual(clips_with_notes[0]["notes"][0]["pitch"], 29)
        part_a_note = next(
            note for clip in clips_with_notes for note in clip["notes"]
            if note["sourceStartTick"] == 1920
        )
        self.assertEqual(part_a_note["startBeat"], 0.0)
        self.assertEqual(validate_project_graph.validate_project(project), [])

    def test_catalog_corpus_migration_reports_materialized_note_total(self) -> None:
        manifest = migrate_catalog_corpus.migrate_corpus(
            REPO_ROOT / "heuristic_exports" / "index.json",
            source_settings_dir=REPO_ROOT / "user_settings",
        )

        self.assertEqual(manifest["validSongCount"], 11)
        self.assertEqual(manifest["materializedNoteCount"], 30)
        flame = next(song for song in manifest["songs"] if song["songId"] == "mmx_flame_mammoth_stage")
        self.assertEqual(flame["materializedNoteCount"], 30)

    def test_corpus_migration_validator_verifies_generated_project_outputs(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            manifest = migrate_catalog_corpus.migrate_corpus(
                REPO_ROOT / "heuristic_exports" / "index.json",
                output_dir=Path(temp_dir),
                source_settings_dir=REPO_ROOT / "user_settings",
            )

            issues = validate_corpus_migration.validate_manifest(
                manifest,
                Path(temp_dir) / "corpus-migration.json",
                verify_output_projects=True,
            )

        self.assertEqual(issues, [])

    def test_corpus_migration_validator_rejects_aggregate_drift(self) -> None:
        manifest = migrate_catalog_corpus.migrate_corpus(REPO_ROOT / "heuristic_exports" / "index.json")
        manifest["aggregateRelationshipCounts"]["variation_of"] += 1

        issues = validate_corpus_migration.validate_manifest(manifest)

        self.assertIn("aggregateRelationshipCounts must equal sum of per-song counts", issues)

    def test_project_graph_validator_accepts_checkpoint_fixture(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-checkpoint.graph.json")
        self.assertEqual(validate_project_graph.validate_project(project), [])

    def test_project_graph_validator_rejects_mismatched_instance_order_path(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "launch_octopus")
        project["patternInstances"][0]["orderPath"] = [99]

        issues = validate_project_graph.validate_project(project)
        self.assertTrue(any("pattern instance orderPath must match contains edge" in issue for issue in issues))

    def test_project_graph_validator_rejects_duplicate_sibling_order_index(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "launch_octopus")
        root_edges = [
            edge for edge in project["relationships"]
            if edge["sourceKind"] == "complete_song" and edge["targetKind"] == "section"
        ]
        root_edges[1]["orderIndex"] = root_edges[0]["orderIndex"]
        root_edges[1]["orderPath"] = root_edges[0]["orderPath"]

        issues = validate_project_graph.validate_project(project)
        self.assertTrue(any("duplicate contains orderIndex" in issue for issue in issues))

    def test_project_graph_validator_rejects_root_child_edge_drift(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "launch_octopus")
        root = project["songStructure"]["rootNode"]
        original_child_edges = list(root["childEdgeIds"])
        first_root_edge_id = original_child_edges[0]
        root["childEdgeIds"] = [
            first_root_edge_id,
            "edge:missing",
            "",
            next(
                edge["id"]
                for edge in project["relationships"]
                if edge["type"] == "contains" and edge["sourceKind"] == "section"
            ),
        ]

        issues = validate_project_graph.validate_project(project)

        self.assertIn("root childEdgeIds references missing edge: edge:missing", issues)
        self.assertIn("root childEdgeIds[2] must be a non-empty string", issues)
        self.assertTrue(any("root childEdgeIds must reference complete_song -> section contains edges" in issue for issue in issues))
        self.assertTrue(any("root childEdgeIds is missing root section edge" in issue for issue in issues))

    def test_project_graph_validator_rejects_empty_root_child_edge_list(self) -> None:
        project = import_midi_project.build_project_from_midi(
            import_midi_project.demo_midi_bytes(),
            Path("demo-midi-import.mid"),
        )
        project["songStructure"]["rootNode"]["childEdgeIds"] = []

        issues = validate_project_graph.validate_project(project)

        self.assertIn("songStructure.rootNode.childEdgeIds must contain at least one root section edge", issues)
        self.assertTrue(any("root childEdgeIds is missing root section edge" in issue for issue in issues))

    def test_project_graph_validator_rejects_core_entity_drift(self) -> None:
        project = import_midi_project.build_project_from_midi(
            import_midi_project.demo_midi_bytes(),
            Path("demo-midi-import.mid"),
        )
        project["sections"][0]["loop"]["endBeat"] = 0.0
        project["subsectionSkeletons"][0]["sectionId"] = "section:missing"
        project["instrumentRoleTracks"][0]["role"] = ""
        project["instrumentRoleTracks"][0]["sectionId"] = "section:missing"
        project["clips"][0]["trackId"] = "track:missing"
        project["clips"][0]["notes"][0]["pitch"] = 200
        project["clips"][0]["notes"][0]["velocity"] = 0
        project["clips"][0]["notes"][0]["startBeat"] = -1.0
        project["clips"][0]["notes"][0]["durationBeats"] = 0.0

        issues = validate_project_graph.validate_project(project)

        self.assertIn("sections[0].loop must have finite startBeat/endBeat with endBeat > startBeat", issues)
        self.assertIn("subsectionSkeletons[0] references missing section: section:missing", issues)
        self.assertIn("instrumentRoleTracks[0].role must be a non-empty string", issues)
        self.assertIn("instrumentRoleTracks[0] references missing section: section:missing", issues)
        self.assertIn("clips[0] references missing track: track:missing", issues)
        self.assertIn("clips[0].notes[0].pitch must be 0..127", issues)
        self.assertIn("clips[0].notes[0].velocity must be 1..127", issues)
        self.assertIn("clips[0].notes[0].startBeat must be a finite non-negative number", issues)
        self.assertIn("clips[0].notes[0].durationBeats must be a finite positive number", issues)

    def test_project_graph_validator_rejects_instantiation_target_drift(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "launch_octopus")
        instance = project["patternInstances"][0]
        replacement = next(
            pattern["id"]
            for pattern in project["canonicalPatterns"]
            if pattern["id"] != instance["canonicalPatternId"]
        )
        instantiates = next(
            edge for edge in project["relationships"]
            if edge["type"] == "instantiates" and edge["sourceId"] == instance["id"]
        )
        instantiates["targetId"] = replacement

        issues = validate_project_graph.validate_project(project)

        self.assertIn(f"pattern instance instantiates edge must target its canonicalPatternId: {instance['id']}", issues)

    def test_project_graph_validator_accepts_explicit_proposal_provenance_endpoint(self) -> None:
        project = import_midi_project.build_project_from_midi(
            import_midi_project.demo_midi_bytes(),
            Path("demo-midi-import.mid"),
        )
        note_id = project["clips"][0]["notes"][0]["id"]
        project["proposals"] = [{"proposalId": "proposal:test"}]
        project["relationships"].append({
            "id": "edge:proposal:test:note",
            "type": "derived_from_proposal",
            "sourceKind": "note",
            "sourceId": note_id,
            "targetKind": "proposal",
            "targetId": "proposal:test",
            "orderIndex": None,
            "orderPath": None,
            "evidence": "accepted",
        })

        self.assertEqual(validate_project_graph.validate_project(project), [])

    def test_project_graph_validator_rejects_relationship_semantic_drift(self) -> None:
        project = import_midi_project.build_project_from_midi(
            import_midi_project.demo_midi_bytes(),
            Path("demo-midi-import.mid"),
        )
        note_id = project["clips"][0]["notes"][0]["id"]
        project["patternCollections"] = [{"id": "collection:test", "name": "Test"}]
        project["proposals"] = [{"proposalId": "proposal:test"}]
        project["relationships"].extend([
            {
                "id": "edge:unknown:type",
                "type": "varation_of",
                "sourceKind": "note",
                "sourceId": note_id,
                "targetKind": "proposal",
                "targetId": "proposal:test",
                "orderIndex": None,
                "orderPath": None,
                "evidence": "typo",
            },
            {
                "id": "edge:invalid:family",
                "type": "belongs_to_family",
                "sourceKind": "note",
                "sourceId": note_id,
                "targetKind": "pattern_collection",
                "targetId": "collection:test",
                "orderIndex": None,
                "orderPath": None,
                "evidence": "bad_family",
            },
            {
                "id": "edge:invalid:derived",
                "type": "derived_from_proposal",
                "sourceKind": "section",
                "sourceId": project["sections"][0]["id"],
                "targetKind": "proposal",
                "targetId": "proposal:test",
                "orderIndex": None,
                "orderPath": None,
                "evidence": "bad_proposal",
            },
            {
                "id": "edge:invalid:import",
                "type": "imported_from",
                "sourceKind": "proposal",
                "sourceId": "proposal:test",
                "targetKind": "catalog_source",
                "targetId": project["catalogSources"][0]["id"],
                "orderIndex": None,
                "orderPath": None,
                "evidence": "bad_import",
            },
        ])

        issues = validate_project_graph.validate_project(project)

        self.assertIn("relationship type is unsupported: varation_of", issues)
        self.assertIn("belongs_to_family edge endpoints are invalid: edge:invalid:family", issues)
        self.assertIn("derived_from_proposal edge must be note, clip, pattern_instance, or canonical_pattern -> proposal: edge:invalid:derived", issues)
        self.assertIn("imported_from edge must link an imported graph endpoint to catalog_source: edge:invalid:import", issues)

    def test_project_graph_summary_reports_validation_counts_and_targets(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "mmx_flame_mammoth_stage", REPO_ROOT / "user_settings")

        summary = summarize_project_graph.summarize_project(project)

        self.assertEqual(summary["schemaVersion"], "musicgraph-project-summary/v1")
        self.assertTrue(summary["valid"])
        self.assertEqual(summary["issues"], [])
        self.assertEqual(summary["counts"]["sections"], 4)
        self.assertEqual(summary["counts"]["materializedNotes"], 30)
        self.assertEqual(summary["relationshipCounts"]["repetition_of"], 20)
        self.assertEqual(summary["relationshipCounts"]["variation_of"], 21)
        self.assertEqual(summary["relationshipCounts"]["rhythmic_variation_of"], 2)
        self.assertEqual(sum(section["materializedNoteCount"] for section in summary["sections"]), 30)
        self.assertTrue(summary["proposalTargets"])
        self.assertTrue(any(target["hasEditableNotes"] and target["materializedNoteCount"] > 0 for target in summary["proposalTargets"]))
        self.assertEqual(summary["primitiveInventory"]["structural"]["complete_song"], 1)
        self.assertEqual(summary["primitiveInventory"]["structural"]["sections"], 4)
        self.assertGreater(summary["primitiveInventory"]["structural"]["subsection_skeletons"], 0)
        self.assertEqual(summary["primitiveInventory"]["lineage"]["variation"], 21)
        self.assertEqual(summary["primitiveInventory"]["lineage"]["rhythmic_variation"], 2)
        self.assertIn("main_theme", summary["primitiveInventory"]["functions"]["sectionPurposes"])
        self.assertEqual(summary["generationPipeline"][0]["function"], "instantiate_complete_song")
        self.assertEqual(summary["generationPipeline"][1]["function"], "decompose_song_root")
        self.assertEqual(summary["generationPipeline"][1]["childCount"], 4)
        self.assertTrue(any(step["function"] == "expand_subsection_skeleton" for step in summary["generationPipeline"]))
        self.assertTrue(any(step["function"] == "resolve_role_layer" for step in summary["generationPipeline"]))
        self.assertEqual(summary["generationPipeline"][-1]["function"], "resolve_leaf_material")
        self.assertEqual(summary["generationPipeline"][-1]["committedNoteCount"], 30)
        self.assertEqual(summary["recursiveDecomposition"]["kind"], "complete_song")
        self.assertEqual(len(summary["recursiveDecomposition"]["children"]), 4)
        self.assertEqual(summary["recursiveDecomposition"]["children"][0]["kind"], "section")
        self.assertTrue(summary["recursiveDecomposition"]["children"][0]["children"])

    def test_project_graph_summary_reports_validator_issues(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "launch_octopus")
        project["relationships"] = [
            edge for edge in project["relationships"]
            if not (edge["sourceKind"] == "complete_song" and edge["targetKind"] == "section")
        ]

        summary = summarize_project_graph.summarize_project(project)

        self.assertFalse(summary["valid"])
        self.assertTrue(summary["issues"])
        self.assertTrue(any("not reachable from complete_song" in issue for issue in summary["issues"]))

    def test_arrangement_projection_preserves_graph_truth_for_sequencer_adapter(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = migrate_catalog_song.migrate_song(catalog, "mmx_flame_mammoth_stage", REPO_ROOT / "user_settings")

        projection = project_arrangement_projection.build_projection(project)

        self.assertEqual(projection["schemaVersion"], "musicgraph-arrangement-projection/v1")
        self.assertTrue(projection["sourceGraph"]["canonicalSourceOfTruth"])
        self.assertEqual(projection["projectId"], project["projectId"])
        self.assertEqual(projection["counts"]["sections"], len(project["sections"]))
        self.assertGreater(projection["counts"]["lanes"], 0)
        self.assertEqual(projection["counts"]["tracks"], len(project["instrumentRoleTracks"]))
        self.assertEqual(projection["counts"]["clips"], len(project["clips"]))
        self.assertEqual(projection["counts"]["noteEvents"], 30)
        self.assertEqual(projection["sections"][0]["sourceGraphSectionId"], project["sections"][0]["id"])
        first_note = next(
            note
            for section in projection["sections"]
            for track in section["tracks"]
            for clip in track["clips"]
            for note in clip["noteEvents"]
        )
        self.assertIn(first_note["sourceGraphNoteId"], {
            note["id"]
            for clip in project["clips"]
            for note in clip["notes"]
        })
        self.assertEqual(project_arrangement_projection.validate_projection(projection, project), [])

    def test_arrangement_projection_adds_contiguous_sequencer_timeline(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")

        projection = project_arrangement_projection.build_projection(project)

        self.assertEqual(projection["arrangement"], {
            "startBeat": 0.0,
            "endBeat": 8.0,
            "durationBeats": 8.0,
        })
        self.assertEqual(projection["counts"]["markers"], 2)
        self.assertEqual(projection["counts"]["timingEvents"], 3)
        self.assertEqual(
            [(marker["sourceGraphSectionId"], marker["arrangementStartBeat"], marker["arrangementEndBeat"], marker["purpose"]) for marker in projection["markers"]],
            [("section:a", 0.0, 4.0, "main_theme"), ("section:b", 4.0, 8.0, "return")],
        )
        self.assertEqual(
            [(event["type"], event["arrangementBeat"]) for event in projection["timingEvents"]],
            [("tempo", 0.0), ("time_signature", 0.0), ("key", 0.0)],
        )
        self.assertEqual(
            [(section["sourceGraphSectionId"], section["arrangementStartBeat"], section["arrangementEndBeat"]) for section in projection["sections"]],
            [("section:a", 0.0, 4.0), ("section:b", 4.0, 8.0)],
        )
        self.assertEqual(projection["counts"]["lanes"], 2)
        self.assertEqual(
            [(lane["role"], lane["instrumentSlotId"], lane["clipCount"], lane["noteCount"]) for lane in projection["lanes"]],
            [
                ("bass", "instrument:builtin:sine", 1, 1),
                ("pad", "instrument:builtin:square", 1, 1),
            ],
        )
        self.assertEqual(projection["counts"]["midiEvents"], 4)
        bass_lane = projection["lanes"][0]
        self.assertEqual(bass_lane["midiEventCount"], 2)
        self.assertEqual(
            [(event["type"], event["arrangementBeat"], event["sourceGraphNoteId"], event["velocity"]) for event in bass_lane["midiEvents"]],
            [
                ("note_on", 0.0, "note:bass:a:1", 96),
                ("note_off", 0.5, "note:bass:a:1", 0),
            ],
        )
        section_b_note = next(
            note
            for section in projection["sections"]
            if section["sourceGraphSectionId"] == "section:b"
            for track in section["tracks"]
            for clip in track["clips"]
            for note in clip["noteEvents"]
        )
        self.assertEqual(section_b_note["sourceStartBeat"], 4.0)
        self.assertEqual(section_b_note["localStartBeat"], 0.0)
        self.assertEqual(section_b_note["arrangementStartBeat"], 4.0)
        self.assertEqual(section_b_note["arrangementEndBeat"], 4.5)
        self.assertEqual(project_arrangement_projection.validate_projection(projection, project), [])

    def test_arrangement_projection_validator_rejects_drift_from_source_graph(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-render-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        projection["counts"]["noteEvents"] += 1

        issues = project_arrangement_projection.validate_projection(projection, project)

        self.assertIn("counts.noteEvents must equal projected noteEvents (3)", issues)
        self.assertIn("counts.noteEvents must match source project graph", issues)

    def test_arrangement_projection_validator_rejects_timeline_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        projection["sections"][1]["arrangementStartBeat"] = 5.0

        issues = project_arrangement_projection.validate_projection(projection, project)

        self.assertIn("section arrangementStartBeat must be contiguous: section:b", issues)
        self.assertTrue(any("track arrangementStartBeat must match section" in issue for issue in issues))

    def test_arrangement_projection_validator_rejects_lane_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-render-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        projection["lanes"][0]["clips"].append(dict(projection["lanes"][0]["clips"][0]))
        projection["lanes"][0]["clipCount"] += 1

        issues = project_arrangement_projection.validate_projection(projection, project)

        self.assertIn("lane clip total must equal projected clip count", issues)
        self.assertTrue(any("lane clips must be unique by source graph clip" in issue for issue in issues))

    def test_arrangement_projection_validator_rejects_marker_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        projection["markers"][1]["arrangementStartBeat"] = 3.0
        projection["markers"][1]["purpose"] = "build_up"

        issues = project_arrangement_projection.validate_projection(projection, project)

        self.assertIn("marker arrangementStartBeat must match projected section: section:b", issues)
        self.assertIn("marker purpose must match projected section: section:b", issues)

    def test_arrangement_projection_validator_rejects_midi_event_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        projection["lanes"][0]["midiEvents"][0]["arrangementBeat"] = 2.0

        issues = project_arrangement_projection.validate_projection(projection, project)

        self.assertIn(f"lane midiEvents must be sorted by arrangement beat: {projection['lanes'][0]['id']}", issues)
        self.assertTrue(any("midi event arrangementBeat must match source note boundary" in issue for issue in issues))

    def test_arrangement_projection_validator_rejects_timing_event_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        projection["timingEvents"][0]["bpm"] = 140.0

        issues = project_arrangement_projection.validate_projection(projection, project)

        self.assertIn("timingEvents must match projection timing maps", issues)

    def test_arrangement_projection_validator_rejects_source_timing_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        projection["timing"]["tempoMap"][0]["bpm"] = 140.0
        projection["timingEvents"] = project_arrangement_projection.build_timing_events(projection["timing"])

        issues = project_arrangement_projection.validate_projection(projection, project)

        self.assertIn("timing maps must match source project graph", issues)

    def test_corpus_arrangement_projection_manifest_validates_all_generated_graphs(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            project_dir = root / "projects"
            projection_dir = root / "arrangements"
            migration_manifest = migrate_catalog_corpus.migrate_corpus(
                REPO_ROOT / "heuristic_exports" / "index.json",
                output_dir=project_dir,
                source_settings_dir=REPO_ROOT / "user_settings",
            )
            migration_manifest_path = root / "corpus-migration.json"
            migrate_catalog_corpus.write_manifest(migration_manifest_path, migration_manifest)

            projection_manifest = project_arrangement_projection.build_corpus_projection_manifest(
                migration_manifest,
                migration_manifest_path,
                projection_dir,
            )
            projection_manifest_path = root / "arrangement-projections.json"
            project_arrangement_projection.write_json(projection_manifest_path, projection_manifest)

            issues = project_arrangement_projection.validate_corpus_projection_manifest(
                projection_manifest,
                projection_manifest_path,
                verify_output_projections=True,
            )

        self.assertEqual(issues, [])
        self.assertEqual(projection_manifest["schemaVersion"], "musicgraph-arrangement-projection-corpus/v1")
        self.assertEqual(projection_manifest["songCount"], 11)
        self.assertEqual(projection_manifest["validProjectionCount"], 11)
        self.assertEqual(projection_manifest["invalidProjectionCount"], 0)
        self.assertGreater(projection_manifest["aggregateCounts"]["lanes"], 0)
        self.assertEqual(projection_manifest["aggregateCounts"]["noteEvents"], 30)
        self.assertEqual(projection_manifest["aggregateCounts"]["midiEvents"], 60)
        self.assertEqual(projection_manifest["aggregateCounts"]["markers"], projection_manifest["aggregateCounts"]["sections"])
        self.assertGreater(projection_manifest["aggregateCounts"]["timingEvents"], 0)
        self.assertTrue(all(song["sourceGraphDigest"] for song in projection_manifest["songs"]))

    def test_corpus_arrangement_projection_manifest_rejects_aggregate_drift(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            migration_manifest = migrate_catalog_corpus.migrate_corpus(
                REPO_ROOT / "heuristic_exports" / "index.json",
                output_dir=root / "projects",
            )
            migration_manifest_path = root / "corpus-migration.json"
            migrate_catalog_corpus.write_manifest(migration_manifest_path, migration_manifest)
            projection_manifest = project_arrangement_projection.build_corpus_projection_manifest(
                migration_manifest,
                migration_manifest_path,
            )
            projection_manifest["aggregateCounts"]["tracks"] += 1

            issues = project_arrangement_projection.validate_corpus_projection_manifest(projection_manifest)

        self.assertIn("aggregateCounts.tracks must equal sum of per-song counts", issues)

    def test_sequencer_projection_smoke_report_maps_projection_to_edit_creates(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)

        report = sequencer_projection_smoke.build_smoke_report(projection)

        self.assertEqual(report["schemaVersion"], "musicgraph-sequencer-projection-smoke/v1")
        self.assertEqual(report["sourceProjection"]["projectId"], projection["projectId"])
        self.assertEqual(report["edit"]["durationBeats"], 8.0)
        self.assertEqual(report["counts"]["tracksCreated"], projection["counts"]["lanes"])
        self.assertEqual(report["counts"]["clipsCreated"], projection["counts"]["clips"])
        self.assertEqual(report["counts"]["markersCreated"], projection["counts"]["markers"])
        self.assertEqual(report["counts"]["timingEventsCreated"], projection["counts"]["timingEvents"])
        self.assertEqual(report["counts"]["midiEventsCreated"], projection["counts"]["midiEvents"])
        self.assertEqual(
            [(track["sourceLaneId"], track["clipCount"], track["midiEventCount"]) for track in report["trackCreates"]],
            [
                ("arr-lane:bass-instrument-builtin-sine", 1, 2),
                ("arr-lane:pad-instrument-builtin-square", 1, 2),
            ],
        )
        self.assertEqual(
            [(marker["sourceGraphSectionId"], marker["startBeat"], marker["endBeat"]) for marker in report["markerCreates"]],
            [("section:a", 0.0, 4.0), ("section:b", 4.0, 8.0)],
        )
        self.assertEqual(sequencer_projection_smoke.validate_smoke_report(report, projection), [])

    def test_sequencer_projection_smoke_rejects_report_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        report = sequencer_projection_smoke.build_smoke_report(projection)
        report["counts"]["midiEventsCreated"] += 1
        report["midiEventCreates"][0]["sourceGraphNoteId"] = "note:missing"
        report["sourceProjection"]["digest"] = "bad"

        issues = sequencer_projection_smoke.validate_smoke_report(report, projection)

        self.assertIn("sourceProjection.digest must match arrangement projection", issues)
        self.assertIn("counts.midiEventsCreated must equal projection-derived count (4)", issues)
        self.assertTrue(any("midiEventCreate references missing source graph note" in issue for issue in issues))

    def test_corpus_sequencer_projection_smoke_manifest_validates_all_reports(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            project_dir = root / "projects"
            projection_dir = root / "arrangements"
            report_dir = root / "sequencer-smoke"
            migration_manifest = migrate_catalog_corpus.migrate_corpus(
                REPO_ROOT / "heuristic_exports" / "index.json",
                output_dir=project_dir,
                source_settings_dir=REPO_ROOT / "user_settings",
            )
            migration_manifest_path = root / "corpus-migration.json"
            migrate_catalog_corpus.write_manifest(migration_manifest_path, migration_manifest)
            projection_manifest = project_arrangement_projection.build_corpus_projection_manifest(
                migration_manifest,
                migration_manifest_path,
                projection_dir,
            )
            projection_manifest_path = root / "arrangement-projections.json"
            project_arrangement_projection.write_json(projection_manifest_path, projection_manifest)

            smoke_manifest = sequencer_projection_smoke.build_corpus_smoke_manifest(
                projection_manifest,
                projection_manifest_path,
                report_dir,
            )
            smoke_manifest_path = root / "sequencer-projection-smoke.json"
            sequencer_projection_smoke.write_json(smoke_manifest_path, smoke_manifest)

            issues = sequencer_projection_smoke.validate_corpus_smoke_manifest(
                smoke_manifest,
                smoke_manifest_path,
                verify_output_reports=True,
            )

        self.assertEqual(issues, [])
        self.assertEqual(smoke_manifest["schemaVersion"], "musicgraph-sequencer-projection-smoke-corpus/v1")
        self.assertEqual(smoke_manifest["songCount"], 11)
        self.assertEqual(smoke_manifest["validReportCount"], 11)
        self.assertEqual(smoke_manifest["invalidReportCount"], 0)
        self.assertEqual(smoke_manifest["aggregateCounts"]["midiEventsCreated"], 60)
        self.assertEqual(smoke_manifest["aggregateCounts"]["markersCreated"], projection_manifest["aggregateCounts"]["markers"])
        self.assertEqual(smoke_manifest["aggregateCounts"]["clipsCreated"], projection_manifest["aggregateCounts"]["clips"])
        self.assertTrue(all(song["sourceProjectionDigest"] for song in smoke_manifest["songs"]))

    def test_corpus_sequencer_projection_smoke_manifest_rejects_aggregate_drift(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            migration_manifest = migrate_catalog_corpus.migrate_corpus(
                REPO_ROOT / "heuristic_exports" / "index.json",
                output_dir=root / "projects",
                source_settings_dir=REPO_ROOT / "user_settings",
            )
            migration_manifest_path = root / "corpus-migration.json"
            migrate_catalog_corpus.write_manifest(migration_manifest_path, migration_manifest)
            projection_manifest = project_arrangement_projection.build_corpus_projection_manifest(
                migration_manifest,
                migration_manifest_path,
                root / "arrangements",
            )
            projection_manifest_path = root / "arrangement-projections.json"
            project_arrangement_projection.write_json(projection_manifest_path, projection_manifest)
            smoke_manifest = sequencer_projection_smoke.build_corpus_smoke_manifest(
                projection_manifest,
                projection_manifest_path,
            )
            smoke_manifest["aggregateCounts"]["tracksCreated"] += 1

            issues = sequencer_projection_smoke.validate_corpus_smoke_manifest(smoke_manifest)

        self.assertIn("aggregateCounts.tracksCreated must equal sum of per-song counts", issues)

    def test_sequencer_capture_smoke_report_maps_loop_recording_to_domain_commands(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)

        report = sequencer_capture_smoke.build_capture_report(projection, project=project)

        self.assertEqual(report["schemaVersion"], "musicgraph-sequencer-capture-smoke/v1")
        self.assertEqual(report["sourceProjection"]["projectId"], projection["projectId"])
        self.assertEqual(report["target"]["sectionId"], "section:a")
        self.assertEqual(report["target"]["sourceGraphTrackId"], "track:bass:a")
        self.assertEqual(report["counts"], {
            "capturedSequencerEvents": 2,
            "rawPerformanceEvents": 2,
            "domainCommandDrafts": 3,
            "committedSegments": 2,
        })
        record_command = report["domainCommandDrafts"][2]
        self.assertEqual(record_command["type"], "record_loop_transport_midi_note")
        self.assertEqual(record_command["rawNoteOnEventId"], "raw:note-on:1")
        self.assertEqual(record_command["rawNoteOffEventId"], "raw:note-off:2")
        self.assertEqual(record_command["committedSegments"], [
            {"startBeat": 3.75, "durationBeats": 0.25, "endBeat": 4.0},
            {"startBeat": 0.0, "durationBeats": 0.5, "endBeat": 0.5},
        ])
        self.assertEqual(sequencer_capture_smoke.validate_capture_report(report, projection, project), [])

    def test_sequencer_capture_smoke_rejects_capture_report_drift(self) -> None:
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-multisection-app-smoke.graph.json")
        projection = project_arrangement_projection.build_projection(project)
        report = sequencer_capture_smoke.build_capture_report(projection, project=project)
        report["sourceProjection"]["digest"] = "bad"
        report["domainCommandDrafts"][2]["rawNoteOnEventId"] = "raw:missing"
        report["domainCommandDrafts"][2]["committedSegments"][0]["durationBeats"] = 0.5
        report["target"]["sourceGraphClipId"] = "clip:missing"

        issues = sequencer_capture_smoke.validate_capture_report(report, projection, project)

        self.assertIn("sourceProjection.digest must match arrangement projection", issues)
        self.assertIn("record command rawNoteOnEventId must reference raw capture command", issues)
        self.assertIn("record command committedSegments must match quantized loop split", issues)
        self.assertIn("target sourceGraphClipId must exist in source project graph", issues)

    def test_corpus_sequencer_capture_smoke_manifest_validates_all_reports(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            project_dir = root / "projects"
            projection_dir = root / "arrangements"
            report_dir = root / "capture-smoke"
            migration_manifest = migrate_catalog_corpus.migrate_corpus(
                REPO_ROOT / "heuristic_exports" / "index.json",
                output_dir=project_dir,
                source_settings_dir=REPO_ROOT / "user_settings",
            )
            migration_manifest_path = root / "corpus-migration.json"
            migrate_catalog_corpus.write_manifest(migration_manifest_path, migration_manifest)
            projection_manifest = project_arrangement_projection.build_corpus_projection_manifest(
                migration_manifest,
                migration_manifest_path,
                projection_dir,
            )
            projection_manifest_path = root / "arrangement-projections.json"
            project_arrangement_projection.write_json(projection_manifest_path, projection_manifest)

            capture_manifest = sequencer_capture_smoke.build_corpus_capture_manifest(
                projection_manifest,
                projection_manifest_path,
                report_dir,
            )
            capture_manifest_path = root / "sequencer-capture-smoke.json"
            sequencer_capture_smoke.write_json(capture_manifest_path, capture_manifest)

            issues = sequencer_capture_smoke.validate_corpus_capture_manifest(
                capture_manifest,
                capture_manifest_path,
                verify_output_reports=True,
            )
            no_capture_songs = [
                song
                for song in capture_manifest["songs"]
                if song["counts"]["capturedSequencerEvents"] == 0
            ]
            no_capture_report = sequencer_capture_smoke.load_json(Path(no_capture_songs[0]["outputPath"]))

        self.assertEqual(issues, [])
        self.assertEqual(capture_manifest["schemaVersion"], "musicgraph-sequencer-capture-smoke-corpus/v1")
        self.assertEqual(capture_manifest["songCount"], 11)
        self.assertEqual(capture_manifest["validReportCount"], 11)
        self.assertEqual(capture_manifest["invalidReportCount"], 0)
        self.assertEqual(capture_manifest["aggregateCounts"]["capturedSequencerEvents"], 20)
        self.assertEqual(capture_manifest["aggregateCounts"]["rawPerformanceEvents"], 20)
        self.assertEqual(capture_manifest["aggregateCounts"]["domainCommandDrafts"], 30)
        self.assertGreaterEqual(capture_manifest["aggregateCounts"]["committedSegments"], 10)
        self.assertTrue(all(song["sourceGraphDigest"] for song in capture_manifest["songs"]))
        self.assertEqual(len(no_capture_songs), 1)
        self.assertIsNotNone(no_capture_songs[0]["outputPath"])
        self.assertIs(no_capture_report["captureAvailable"], False)
        self.assertEqual(no_capture_report["counts"]["domainCommandDrafts"], 0)

    def test_corpus_sequencer_capture_smoke_manifest_rejects_aggregate_drift(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            migration_manifest = migrate_catalog_corpus.migrate_corpus(
                REPO_ROOT / "heuristic_exports" / "index.json",
                output_dir=root / "projects",
                source_settings_dir=REPO_ROOT / "user_settings",
            )
            migration_manifest_path = root / "corpus-migration.json"
            migrate_catalog_corpus.write_manifest(migration_manifest_path, migration_manifest)
            projection_manifest = project_arrangement_projection.build_corpus_projection_manifest(
                migration_manifest,
                migration_manifest_path,
                root / "arrangements",
            )
            projection_manifest_path = root / "arrangement-projections.json"
            project_arrangement_projection.write_json(projection_manifest_path, projection_manifest)
            capture_manifest = sequencer_capture_smoke.build_corpus_capture_manifest(
                projection_manifest,
                projection_manifest_path,
            )
            capture_manifest["aggregateCounts"]["domainCommandDrafts"] += 1

            issues = sequencer_capture_smoke.validate_corpus_capture_manifest(capture_manifest)

        self.assertIn("aggregateCounts.domainCommandDrafts must equal sum of per-song counts", issues)


if __name__ == "__main__":
    unittest.main()
