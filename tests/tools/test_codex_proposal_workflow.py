#!/usr/bin/env python3

from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

try:
    import jsonschema
except ImportError:
    jsonschema = None


REPO_ROOT = Path(__file__).resolve().parents[2]


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


codex_proposal_workflow = load_module(
    "codex_proposal_workflow",
    REPO_ROOT / "tools" / "codex_proposal_workflow" / "codex_proposal_workflow.py",
)
generate_proposal = load_module(
    "generate_proposal",
    REPO_ROOT / "tools" / "proposal_service" / "generate_proposal.py",
)
validate_proposal_context = load_module(
    "validate_proposal_context",
    REPO_ROOT / "tools" / "proposal_context_validator" / "validate_proposal_context.py",
)


def write_json(path: Path, data: dict) -> None:
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")


TARGET_TRACK = {
    "id": "track:bass",
    "sectionId": "section:a",
    "role": "bass",
    "instrumentSlotId": "instrument:builtin:sine",
    "muted": False,
    "soloed": False,
    "recordArmed": True,
}


def graph_seed_context() -> dict:
    return {
        "schemaVersion": "musicgraph-proposal-context/v1",
        "request": {
            "prompt": "write a variation of this bassline",
            "sectionId": "section:a",
            "trackId": "track:bass",
            "instrumentRole": "bass",
        },
        "currentSection": {"id": "section:a", "purpose": "main_theme", "loop": {"startBeat": 0, "endBeat": 4}},
        "targetTrack": TARGET_TRACK,
        "graph": {
            "rootNode": {"id": "song-root:test", "kind": "complete_song"},
            "instrumentRoleTracks": [TARGET_TRACK],
            "primitiveInventory": {
                "structural": {"complete_song": 1, "sections": 1},
                "lineage": {"variation": 1},
                "grouping": {"variation_families": 1},
                "functions": {"sectionPurposes": {"main_theme": 1}, "subsectionFunctions": {"loop": 1}},
            },
            "generationPipeline": [
                {"function": "instantiate_complete_song", "outputKind": "complete_song", "outputId": "song-root:test"},
                {"function": "decompose_song_root", "sourceKind": "complete_song", "sourceId": "song-root:test", "childCount": 1, "children": [{"kind": "section", "id": "section:a", "orderIndex": 0, "orderPath": [0]}]},
                {"function": "resolve_role_layer", "sourceKind": "instrument_role", "sourceId": "track:bass", "role": "bass", "childCount": 1, "children": [{"kind": "clip", "id": "clip:bass:a", "orderIndex": 0, "orderPath": [0, 0, 0, 0]}]},
                {"function": "resolve_leaf_material", "committedNoteCount": 2, "patternInstanceCount": 0},
            ],
            "recursiveDecomposition": {
                "kind": "complete_song",
                "id": "song-root:test",
                "children": [{"kind": "section", "id": "section:a", "orderIndex": 0, "orderPath": [0]}],
            },
            "relationships": [],
            "clips": [
                {
                    "id": "clip:bass:a",
                    "sectionId": "section:a",
                    "trackId": "track:bass",
                    "notes": [
                        {"id": "note:a", "pitch": 76, "velocity": 91, "startBeat": 1.0, "durationBeats": 0.5},
                        {"id": "note:b", "pitch": 79, "velocity": 88, "startBeat": 1.5, "durationBeats": 0.25},
                    ],
                }
            ],
        },
        "catalog": {"summary": {}, "relevanceHints": []},
    }


def catalog_seed_context() -> dict:
    context = graph_seed_context()
    context["catalog"]["noteEvidence"] = [
        {
            "clipId": "catalog:clip:bass",
            "reason": "materialized source notes from migrated catalog project",
            "sourcePatternId": "catalog:pattern:bass",
            "notes": [
                {
                    "pitch": 44,
                    "velocity": 92,
                    "startBeat": 0.5,
                    "durationBeats": 0.25,
                    "sourcePatternId": "catalog:pattern:bass",
                    "sourceStartTick": 1920,
                }
            ],
        }
    ]
    return context


def catalog_detail_seed_context() -> dict:
    context = graph_seed_context()
    context["catalog"]["detailEvidence"] = [
        {
            "songId": "mmx_chill_penguin",
            "label": "MMX Chill Penguin",
            "matchingSections": [
                {
                    "sectionPatternId": "section:source:a",
                    "sectionName": "Source A",
                    "sectionPurpose": "main_theme",
                    "roleAssetLabels": ["bass"],
                }
            ],
            "patternDetails": [{"id": "root", "primitiveType": "complete_song"}],
            "patternInstanceDetails": [{"id": "instance:root", "orderPath": [0]}],
            "relationshipEdges": [{"edgeType": "contains", "sourceId": "root", "targetId": "section:source:a"}],
            "sourceSettingsRefs": [{"settingsPath": "MMX_Chill_Penguin.mid.json", "exists": True}],
        }
    ]
    return context


class CodexProposalWorkflowTests(unittest.TestCase):
    def test_prepare_and_check_bundle_round_trip(self) -> None:
        context = graph_seed_context()
        context["catalog"]["musicalQuery"] = {
            "source": "current_target_track_notes",
            "ticksPerBeat": 384,
            "noteCount": 2,
            "pitchClasses": [4, 7],
            "durationTicks": [96, 192],
            "onsetIntervalTicks": [192],
        }
        context["catalog"]["queryEvidence"] = {"schemaVersion": "musicgraph-catalog-query/v1", "query": {}, "results": []}
        context["catalog"]["detailEvidence"] = []
        context["catalog"]["noteEvidence"] = [
            {
                "clipId": "catalog:clip:bass",
                "reason": "materialized source notes from migrated catalog project",
                "sourcePatternId": "catalog:pattern:bass",
                "notes": [
                    {
                        "pitch": 44,
                        "velocity": 92,
                        "startBeat": 0.5,
                        "durationBeats": 0.25,
                        "sourcePatternId": "catalog:pattern:bass",
                        "sourceStartTick": 1920,
                    }
                ],
            }
        ]
        self.assertEqual(validate_proposal_context.validate(context), [])

        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)

            manifest = codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)
            schema = json.loads((REPO_ROOT / "schemas" / "musicgraph-codex-proposal-workflow-v1.schema.json").read_text(encoding="utf-8"))
            if jsonschema is not None:
                jsonschema.validate(manifest, schema)
            self.assertIn("catalogContext", schema["required"])
            self.assertEqual(codex_proposal_workflow.validate_manifest(manifest), [])
            self.assertEqual(manifest["schemaVersion"], "musicgraph-codex-proposal-workflow/v1")
            self.assertEqual(manifest["contextDigest"], codex_proposal_workflow.context_file_digest(context_path))
            self.assertEqual(manifest["structureContext"]["pipelineFunctions"][0], "instantiate_complete_song")
            self.assertEqual(manifest["structureContext"]["recursiveRoot"]["kind"], "complete_song")
            self.assertTrue(manifest["structureContext"]["hasPrimitiveInventory"])
            self.assertTrue((bundle_dir / "proposal-context.json").exists())
            self.assertTrue((bundle_dir / "CODEX_PROMPT.md").exists())
            self.assertTrue((bundle_dir / "workflow.manifest.json").exists())
            prompt = (bundle_dir / "CODEX_PROMPT.md").read_text(encoding="utf-8")
            self.assertIn("graph.generationPipeline", prompt)
            self.assertIn("graph.recursiveDecomposition", prompt)
            self.assertIn("catalog.musicalQuery", prompt)
            self.assertIn("catalog.queryEvidence", prompt)
            self.assertIn("catalog.detailEvidence", prompt)
            self.assertIn("catalog.noteEvidence", prompt)
            self.assertIn("Do not overwrite, delete, or replace committed notes", prompt)
            self.assertIn("proposal acceptance is append-only", prompt)
            self.assertIn("Do not overwrite, delete, or replace committed notes", "\n".join(manifest["rules"]))
            self.assertTrue(manifest["catalogContext"]["hasMusicalQuery"])
            self.assertTrue(manifest["catalogContext"]["hasQueryEvidence"])
            self.assertTrue(manifest["catalogContext"]["hasDetailEvidence"])
            self.assertTrue(manifest["catalogContext"]["hasNoteEvidence"])

            proposal = generate_proposal.build_proposal(context)
            write_json(bundle_dir / "proposal.pending.json", proposal)
            self.assertEqual(codex_proposal_workflow.check_bundle(bundle_dir), [])

    def test_check_rejects_stale_manifest_without_catalog_context(self) -> None:
        context = graph_seed_context()
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            manifest = json.loads((bundle_dir / "workflow.manifest.json").read_text(encoding="utf-8"))
            del manifest["catalogContext"]
            write_json(bundle_dir / "workflow.manifest.json", manifest)

            proposal = generate_proposal.build_proposal(context)
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertIn("manifest catalogContext must be an object", issues)

    def test_check_rejects_context_drift_after_prepare(self) -> None:
        context = graph_seed_context()
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            bundled_context = json.loads((bundle_dir / "proposal-context.json").read_text(encoding="utf-8"))
            bundled_context["currentSection"]["loop"]["endBeat"] = 8
            write_json(bundle_dir / "proposal-context.json", bundled_context)

            proposal = generate_proposal.build_proposal(context)
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertTrue(any("contextDigest" in issue for issue in issues))

    def test_check_rejects_target_drift(self) -> None:
        context = graph_seed_context()
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            proposal["target"]["trackId"] = "track:lead"
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertTrue(any("trackId" in issue for issue in issues))

    def test_check_rejects_missing_graph_source_note(self) -> None:
        context = graph_seed_context()
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            proposal["notes"][0]["sourceGraphNoteId"] = "note:missing"
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertTrue(any("sourceGraphNoteId" in issue for issue in issues))

    def test_check_accepts_catalog_source_note_evidence(self) -> None:
        context = catalog_seed_context()
        self.assertEqual(validate_proposal_context.validate(context), [])
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            write_json(bundle_dir / "proposal.pending.json", proposal)

            self.assertEqual(codex_proposal_workflow.check_bundle(bundle_dir), [])

    def test_check_rejects_catalog_source_without_note_evidence(self) -> None:
        context = graph_seed_context()
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            proposal["notes"][0]["sourceCatalogPatternId"] = "catalog:pattern:missing"
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertTrue(any("sourceCatalogPatternId is not present in catalog note evidence" in issue for issue in issues))

    def test_check_rejects_catalog_start_tick_outside_source_pattern(self) -> None:
        context = catalog_seed_context()
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            proposal["notes"][0]["sourceCatalogStartTick"] = 960
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertTrue(any("sourceCatalogStartTick is not present for sourceCatalogPatternId" in issue for issue in issues))

    def test_check_accepts_catalog_evidence_from_detail_context(self) -> None:
        context = catalog_detail_seed_context()
        self.assertEqual(validate_proposal_context.validate(context), [])
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            write_json(bundle_dir / "proposal.pending.json", proposal)

            self.assertEqual(codex_proposal_workflow.check_bundle(bundle_dir), [])

    def test_check_rejects_catalog_evidence_not_in_context(self) -> None:
        context = catalog_detail_seed_context()
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            proposal["catalogEvidence"][0]["songId"] = "fabricated_song"
            proposal["catalogEvidence"][0]["sectionPatternId"] = "section:fabricated"
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertTrue(any("catalogEvidence[0].songId is not present" in issue for issue in issues))
            self.assertTrue(any("catalogEvidence[0].sectionPatternId is not present" in issue for issue in issues))

    def test_check_rejects_catalog_section_for_wrong_song(self) -> None:
        context = catalog_detail_seed_context()
        context["catalog"]["detailEvidence"].append(
            {
                "songId": "mmx_storm_eagle",
                "matchingSections": [{"sectionPatternId": "section:storm:a"}],
            }
        )
        with tempfile.TemporaryDirectory() as tmp:
            temp_dir = Path(tmp)
            context_path = temp_dir / "context.json"
            bundle_dir = temp_dir / "bundle"
            write_json(context_path, context)
            codex_proposal_workflow.prepare_bundle(context_path, bundle_dir)

            proposal = generate_proposal.build_proposal(context)
            proposal["catalogEvidence"][0]["sectionPatternId"] = "section:storm:a"
            write_json(bundle_dir / "proposal.pending.json", proposal)

            issues = codex_proposal_workflow.check_bundle(bundle_dir)
            self.assertTrue(any("sectionPatternId is not present for catalogEvidence songId" in issue for issue in issues))


if __name__ == "__main__":
    unittest.main()
