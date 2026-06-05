#!/usr/bin/env python3

from __future__ import annotations

import copy
import importlib.util
from pathlib import Path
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
generate_proposal = load_module(
    "generate_proposal",
    REPO_ROOT / "tools" / "proposal_service" / "generate_proposal.py",
)
validate_proposal = load_module(
    "validate_proposal",
    REPO_ROOT / "tools" / "proposal_validator" / "validate_proposal.py",
)
validate_proposal_context = load_module(
    "validate_proposal_context",
    REPO_ROOT / "tools" / "proposal_context_validator" / "validate_proposal_context.py",
)
migrate_catalog_song = load_module(
    "migrate_catalog_song",
    REPO_ROOT / "tools" / "migrate_catalog_song" / "migrate_catalog_song.py",
)


TARGET_TRACK = {
    "id": "track:bass",
    "sectionId": "section:a",
    "role": "bass",
    "instrumentSlotId": "instrument:builtin:sine",
    "muted": False,
    "soloed": False,
    "recordArmed": True,
}


class ProposalServiceTests(unittest.TestCase):
    def test_generated_proposal_is_pending_reviewable_and_valid(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-checkpoint.graph.json")
        context = export_proposal_context.build_context(
            project,
            catalog,
            "write a bassline for the current section in the style of MMX",
            "section:a",
            "track:bass",
            3,
        )

        self.assertEqual(validate_proposal_context.validate(context), [])
        self.assertEqual(context["targetTrack"], TARGET_TRACK)
        self.assertEqual(context["graph"]["instrumentRoleTracks"][0], TARGET_TRACK)
        proposal = generate_proposal.build_proposal(context)

        self.assertEqual(validate_proposal.validate(proposal), [])
        self.assertEqual(proposal["status"], "pending")
        self.assertEqual(proposal["target"]["sectionId"], "section:a")
        self.assertEqual(proposal["target"]["trackId"], "track:bass")
        self.assertEqual(proposal["target"]["instrumentRole"], "bass")
        self.assertTrue(proposal["catalogEvidence"])
        self.assertIn("queryScore", proposal["catalogEvidence"][0])
        self.assertIn("role_asset", proposal["catalogEvidence"][0]["queryEvidence"])
        self.assertTrue(proposal["proposalId"].startswith("proposal:generated:section-a:bass:"))
        self.assertIn("section purpose main_theme", proposal["rationale"])
        self.assertIn("subsection function loop", proposal["rationale"])
        self.assertIn("pipeline decompose_song_root", proposal["rationale"])
        self.assertIn("recursive root complete_song", proposal["rationale"])

        for note in proposal["notes"]:
            self.assertGreaterEqual(note["startBeat"], 0.0)
            self.assertLess(note["startBeat"], 4.0)
            self.assertEqual(note["source"], "generated_proposal")

    def test_generated_proposal_requires_request_target(self) -> None:
        with self.assertRaises(ValueError):
            generate_proposal.build_proposal({"request": {"prompt": "write a bassline"}})

    def test_generated_proposal_can_use_materialized_note_evidence(self) -> None:
        catalog = import_old_corpus.load_catalog(REPO_ROOT / "heuristic_exports" / "index.json")
        source_project = migrate_catalog_song.migrate_song(catalog, "mmx_flame_mammoth_stage", REPO_ROOT / "user_settings")
        project = export_proposal_context.load_json(REPO_ROOT / "examples" / "project-checkpoint.graph.json")
        context = export_proposal_context.build_context(
            project,
            catalog,
            "write a bassline for the current section in the style of Flame Mammoth",
            "section:a",
            "track:bass",
            3,
            "flame",
            [source_project],
        )

        self.assertTrue(context["catalog"]["noteEvidence"])
        self.assertEqual(validate_proposal_context.validate(context), [])
        proposal = generate_proposal.build_proposal(context)

        self.assertEqual(validate_proposal.validate(proposal), [])
        self.assertTrue(proposal["notes"])
        self.assertEqual(proposal["notes"][0]["pitch"], 44)
        self.assertEqual(proposal["notes"][0]["sourceCatalogPatternId"], "88fe8e7b-f56c-4467-bcb6-d2b0a4e83ef2")
        self.assertEqual(proposal["notes"][0]["sourceCatalogStartTick"], 1920)
        self.assertEqual(proposal["notes"][0]["source"], "generated_proposal")

    def test_generated_proposal_can_seed_from_current_graph_notes(self) -> None:
        context = {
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
                "rootNode": {},
                "instrumentRoleTracks": [TARGET_TRACK],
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

        self.assertEqual(validate_proposal_context.validate(context), [])
        proposal = generate_proposal.build_proposal(context)

        self.assertEqual(validate_proposal.validate(proposal), [])
        self.assertEqual(proposal["notes"][0]["pitch"], 52)
        self.assertEqual(proposal["notes"][0]["startBeat"], 1.0)
        self.assertEqual(proposal["notes"][0]["durationBeats"], 0.5)
        self.assertEqual(proposal["notes"][0]["sourceGraphClipId"], "clip:bass:a")
        self.assertEqual(proposal["notes"][0]["sourceGraphNoteId"], "note:a")
        self.assertNotIn("sourceCatalogPatternId", proposal["notes"][0])

    def test_generated_proposal_uses_catalog_detail_evidence_fallback(self) -> None:
        context = {
            "schemaVersion": "musicgraph-proposal-context/v1",
            "request": {
                "prompt": "write a bassline from app-exported detail evidence",
                "sectionId": "section:a",
                "trackId": "track:bass",
                "instrumentRole": "bass",
            },
            "currentSection": {"id": "section:a", "purpose": "main_theme", "loop": {"startBeat": 0, "endBeat": 4}},
            "targetTrack": TARGET_TRACK,
            "graph": {
                "rootNode": {},
                "instrumentRoleTracks": [TARGET_TRACK],
                "relationships": [],
                "primitiveInventory": {"functions": {"sectionPurposes": {"main_theme": 1}}},
            },
            "catalog": {
                "summary": {},
                "relevanceHints": [],
                "detailEvidence": [
                    {
                        "songId": "mmx_chill_penguin",
                        "label": "MMX Chill Penguin",
                        "matchingSections": [
                            {
                                "sectionPatternId": "section:source:a",
                                "sectionName": "Source A",
                                "sectionPurpose": "main_theme",
                                "sectionFamilyId": "section-family:source",
                                "sectionFamilyMode": "new",
                                "roleAssetLabels": ["bass", "lead"],
                            }
                        ],
                        "patternDetails": [{"id": "root", "primitiveType": "complete_song"}],
                        "patternInstanceDetails": [{"id": "instance:root", "orderPath": [0]}],
                        "relationshipEdges": [{"edgeType": "contains", "sourceId": "root", "targetId": "section:source:a"}],
                        "sourceSettingsRefs": [{"settingsPath": "MMX_Chill_Penguin.mid.json", "exists": True}],
                    }
                ],
            },
        }

        self.assertEqual(validate_proposal_context.validate(context), [])
        proposal = generate_proposal.build_proposal(context)

        self.assertEqual(validate_proposal.validate(proposal), [])
        self.assertEqual(proposal["catalogEvidence"][0]["songId"], "mmx_chill_penguin")
        self.assertEqual(proposal["catalogEvidence"][0]["sectionPatternId"], "section:source:a")
        self.assertEqual(proposal["catalogEvidence"][0]["relationshipTypes"], ["contains"])
        self.assertEqual(proposal["catalogEvidence"][0]["patternDetailCount"], 1)
        self.assertIn("catalog detail MMX Chill Penguin", proposal["rationale"])
        self.assertIn("catalog primitive complete_song", proposal["rationale"])
        self.assertIn("catalog relationship contains", proposal["rationale"])

    def test_proposal_context_validator_rejects_bad_note_evidence(self) -> None:
        context = {
            "schemaVersion": "musicgraph-proposal-context/v1",
            "request": {
                "prompt": "write",
                "sectionId": "section:a",
                "trackId": "track:bass",
                "instrumentRole": "bass",
            },
            "currentSection": {"id": "section:a", "purpose": "main_theme", "loop": {"startBeat": 0, "endBeat": 4}},
            "targetTrack": TARGET_TRACK,
            "graph": {"rootNode": {}, "instrumentRoleTracks": [TARGET_TRACK], "relationships": []},
            "catalog": {
                "summary": {},
                "relevanceHints": [],
                "noteEvidence": [
                    {
                        "clipId": "clip:a",
                        "reason": "bad",
                        "notes": [{"pitch": 200, "startBeat": 0, "durationBeats": 1, "sourceStartTick": -1}],
                    }
                ],
            },
        }

        issues = validate_proposal_context.validate(context)
        self.assertTrue(any("pitch must be 0..127" in issue for issue in issues))
        self.assertTrue(any("sourceStartTick must be non-negative numeric or null" in issue for issue in issues))

    def test_proposal_context_validator_rejects_bad_track_context(self) -> None:
        context = {
            "schemaVersion": "musicgraph-proposal-context/v1",
            "request": {
                "prompt": "write",
                "sectionId": "section:a",
                "trackId": "track:bass",
                "instrumentRole": "bass",
            },
            "currentSection": {"id": "section:a", "purpose": "main_theme", "loop": {"startBeat": 0, "endBeat": 4}},
            "targetTrack": copy.deepcopy(TARGET_TRACK),
            "graph": {"rootNode": {}, "instrumentRoleTracks": [copy.deepcopy(TARGET_TRACK)], "relationships": []},
            "catalog": {"summary": {}, "relevanceHints": []},
        }
        context["targetTrack"].pop("recordArmed")
        context["graph"]["instrumentRoleTracks"][0]["id"] = "track:other"
        context["graph"]["instrumentRoleTracks"][0]["muted"] = "false"

        issues = validate_proposal_context.validate(context)
        self.assertTrue(any("targetTrack.recordArmed must be a boolean" in issue for issue in issues))
        self.assertTrue(any("graph.instrumentRoleTracks[0].muted must be a boolean" in issue for issue in issues))
        self.assertTrue(any("targetTrack.id must be present in graph.instrumentRoleTracks" in issue for issue in issues))

    def test_proposal_context_validator_rejects_bad_detail_evidence(self) -> None:
        context = {
            "schemaVersion": "musicgraph-proposal-context/v1",
            "request": {
                "prompt": "write",
                "sectionId": "section:a",
                "trackId": "track:bass",
                "instrumentRole": "bass",
            },
            "currentSection": {"id": "section:a", "purpose": "main_theme", "loop": {"startBeat": 0, "endBeat": 4}},
            "targetTrack": TARGET_TRACK,
            "graph": {"rootNode": {}, "instrumentRoleTracks": [TARGET_TRACK], "relationships": []},
            "catalog": {
                "summary": {},
                "musicalQuery": {
                    "ticksPerBeat": 0,
                    "pitchClasses": [12],
                    "durationTicks": ["long"],
                },
                "relevanceHints": [],
                "detailEvidence": [
                    {
                        "songId": "",
                        "sections": -1,
                        "matchingSections": [{"roleAssetLabels": ["bass", 7]}],
                        "patternDetails": [{
                            "harmonicFingerprint": {"noteCount": "six"},
                            "rhythmicFingerprint": {
                                "spanTicks": "long",
                                "uniqueDurationTicks": [48, "bad"],
                            },
                        }],
                        "patternInstanceDetails": [{"orderPath": [0, -1]}],
                        "sourceSettingsRefs": [{"exists": "yes"}],
                    }
                ],
            },
        }

        issues = validate_proposal_context.validate(context)
        self.assertTrue(any("catalog.detailEvidence[0].songId must be a non-empty string" in issue for issue in issues))
        self.assertTrue(any("catalog.detailEvidence[0].sections must be a non-negative integer" in issue for issue in issues))
        self.assertTrue(any("catalog.musicalQuery.ticksPerBeat must be positive" in issue for issue in issues))
        self.assertTrue(any("catalog.musicalQuery.pitchClasses[0] must be <= 11" in issue for issue in issues))
        self.assertTrue(any("catalog.musicalQuery.durationTicks[0] must be an integer" in issue for issue in issues))
        self.assertTrue(any("roleAssetLabels[1] must be a string" in issue for issue in issues))
        self.assertTrue(any("harmonicFingerprint.noteCount must be an integer" in issue for issue in issues))
        self.assertTrue(any("rhythmicFingerprint.spanTicks must be an integer" in issue for issue in issues))
        self.assertTrue(any("rhythmicFingerprint.uniqueDurationTicks[1] must be an integer" in issue for issue in issues))
        self.assertTrue(any("orderPath[1] must be a non-negative integer" in issue for issue in issues))
        self.assertTrue(any("sourceSettingsRefs[0].exists must be a boolean" in issue for issue in issues))

    def test_proposal_validator_rejects_empty_source_reference(self) -> None:
        proposal = {
            "schemaVersion": "musicgraph-proposal/v1",
            "proposalId": "proposal:test",
            "status": "pending",
            "target": {"sectionId": "section:a", "trackId": "track:bass", "instrumentRole": "bass"},
            "notes": [
                {
                    "pitch": 40,
                    "velocity": 90,
                    "startBeat": 0,
                    "durationBeats": 0.25,
                    "sourceCatalogPatternId": "",
                }
            ],
        }

        issues = validate_proposal.validate(proposal)
        self.assertTrue(any("sourceCatalogPatternId must be a non-empty string" in issue for issue in issues))

    def test_proposal_validator_rejects_bad_catalog_evidence(self) -> None:
        proposal = {
            "schemaVersion": "musicgraph-proposal/v1",
            "proposalId": "proposal:test",
            "status": "pending",
            "target": {"sectionId": "section:a", "trackId": "track:bass", "instrumentRole": "bass"},
            "notes": [{"pitch": 40, "velocity": 90, "startBeat": 0, "durationBeats": 0.25}],
            "catalogEvidence": [
                {
                    "songId": "",
                    "reason": "",
                    "roleAssetLabels": ["bass", 7],
                    "relationshipTypes": ["contains", None],
                    "patternDetailCount": -1,
                    "queryScore": "high",
                    "relationshipsByType": {"variation": -1},
                }
            ],
        }

        issues = validate_proposal.validate(proposal)
        self.assertTrue(any("catalogEvidence[0].songId must be a non-empty string" in issue for issue in issues))
        self.assertTrue(any("catalogEvidence[0].reason must be a non-empty string" in issue for issue in issues))
        self.assertTrue(any("catalogEvidence[0].roleAssetLabels[1] must be a string" in issue for issue in issues))
        self.assertTrue(any("catalogEvidence[0].relationshipTypes[1] must be a string" in issue for issue in issues))
        self.assertTrue(any("catalogEvidence[0].patternDetailCount must be a non-negative integer" in issue for issue in issues))
        self.assertTrue(any("catalogEvidence[0].queryScore must be numeric" in issue for issue in issues))
        self.assertTrue(any("catalogEvidence[0].relationshipsByType.variation must be a non-negative integer" in issue for issue in issues))


if __name__ == "__main__":
    unittest.main()
