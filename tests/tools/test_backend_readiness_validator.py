#!/usr/bin/env python3

from __future__ import annotations

import importlib.util
from pathlib import Path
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


validate_backend_readiness = load_module(
    "validate_backend_readiness",
    REPO_ROOT / "tools" / "validate_backend_readiness" / "validate_backend_readiness.py",
)


def native_production_readiness() -> dict:
    return {
        "schemaVersion": "musicgraph-backend-readiness/v1",
        "backend": "native-production",
        "inputs": {
            "projectGraph": {
                "path": "examples/project-native-production-readiness.graph.json",
                "digest": "0123456789abcdef",
            },
            "instrumentCatalog": {
                "path": "examples/instrument-catalog-smoke.json",
                "digest": "abcdef0123456789",
            },
        },
        "capabilities": {
            "builtinPreview": True,
            "vst3PluginHosting": True,
            "sf2Sampling": True,
            "arrangementEngine": False,
        },
        "projectId": "project:native-production-readiness",
        "summary": {
            "totalTracks": 3,
            "audibleTracks": 3,
            "fallbackTracks": 0,
            "unavailableTracks": 0,
            "builtinPreviewTracks": 1,
            "vst3PluginTracks": 1,
            "soundFontTracks": 1,
        },
        "tracks": [
            {
                "trackId": "track:bass",
                "instrumentSlotId": "instrument:builtin:sine",
                "renderMode": "builtin_preview",
                "canRenderAudibly": True,
                "usesPreviewFallback": False,
                "detail": "built-in preview oscillator",
            },
            {
                "trackId": "track:lead",
                "instrumentSlotId": "instrument:vst3:test-synth",
                "renderMode": "vst3_plugin",
                "canRenderAudibly": True,
                "usesPreviewFallback": False,
                "detail": "VST3 plugin host path",
            },
            {
                "trackId": "track:pad",
                "instrumentSlotId": "instrument:sf2:snes-bass",
                "renderMode": "soundfont",
                "canRenderAudibly": True,
                "usesPreviewFallback": False,
                "detail": "SoundFont sampler path",
            },
        ],
    }


class BackendReadinessValidatorTests(unittest.TestCase):
    def test_accepts_native_production_vst3_and_sf2_artifact(self) -> None:
        self.assertEqual(validate_backend_readiness.validate(native_production_readiness()), [])

    def test_rejects_summary_drift(self) -> None:
        readiness = native_production_readiness()
        readiness["summary"]["soundFontTracks"] = 0
        readiness["summary"]["fallbackTracks"] = 1

        issues = validate_backend_readiness.validate(readiness)

        self.assertIn("summary.soundFontTracks must match tracks (1)", issues)
        self.assertIn("summary.fallbackTracks must match tracks (0)", issues)

    def test_rejects_missing_or_bad_input_provenance(self) -> None:
        missing = native_production_readiness()
        del missing["inputs"]["projectGraph"]

        bad_digest = native_production_readiness()
        bad_digest["inputs"]["projectGraph"]["digest"] = "not-a-digest"
        bad_digest["inputs"]["instrumentCatalog"]["path"] = ""

        missing_issues = validate_backend_readiness.validate(missing)
        bad_digest_issues = validate_backend_readiness.validate(bad_digest)

        self.assertIn("inputs.projectGraph object is required", missing_issues)
        self.assertIn("inputs.projectGraph.digest must be a 16-character lowercase hex string", bad_digest_issues)
        self.assertIn("inputs.instrumentCatalog.path must be a non-empty string", bad_digest_issues)

    def test_can_verify_input_digests_against_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            examples = root / "examples"
            examples.mkdir()
            project_path = examples / "project.graph.json"
            catalog_path = examples / "instrument-catalog.json"
            project_path.write_bytes(b'{"project":true}\n')
            catalog_path.write_bytes(b'{"catalog":true}\n')

            readiness = native_production_readiness()
            readiness["inputs"]["projectGraph"] = {
                "path": "examples/project.graph.json",
                "digest": validate_backend_readiness.fnv1a64_hex(project_path.read_bytes()),
            }
            readiness["inputs"]["instrumentCatalog"] = {
                "path": "examples/instrument-catalog.json",
                "digest": validate_backend_readiness.fnv1a64_hex(catalog_path.read_bytes()),
            }

            self.assertEqual(
                validate_backend_readiness.validate(readiness, verify_digests=True, input_root=root),
                [],
            )

            catalog_path.write_bytes(b'{"catalog":false}\n')
            issues = validate_backend_readiness.validate(readiness, verify_digests=True, input_root=root)
            self.assertTrue(any("inputs.instrumentCatalog.digest does not match" in issue for issue in issues))

    def test_can_verify_project_graph_semantics_against_input(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            examples = root / "examples"
            examples.mkdir()
            project_path = examples / "project.graph.json"
            project_path.write_text(
                """{
  "schemaVersion": "musicgraph-project/v1",
  "projectId": "project:native-production-readiness",
  "instrumentRoleTracks": [
    {"id": "track:bass", "instrumentSlotId": "instrument:builtin:sine"},
    {"id": "track:lead", "instrumentSlotId": "instrument:vst3:test-synth"},
    {"id": "track:pad", "instrumentSlotId": "instrument:sf2:snes-bass"}
  ]
}
""",
                encoding="utf-8",
            )

            readiness = native_production_readiness()
            readiness["inputs"]["projectGraph"] = {
                "path": "examples/project.graph.json",
                "digest": validate_backend_readiness.fnv1a64_hex(project_path.read_bytes()),
            }
            self.assertEqual(
                validate_backend_readiness.validate(readiness, verify_project_graph=True, input_root=root),
                [],
            )

            readiness["projectId"] = "project:wrong"
            readiness["tracks"][1]["instrumentSlotId"] = "instrument:vst3:other"
            readiness["tracks"] = readiness["tracks"][:2]
            issues = validate_backend_readiness.validate(readiness, verify_project_graph=True, input_root=root)

            self.assertIn("projectId must match inputs.projectGraph.projectId", issues)
            self.assertIn("tracks[1].instrumentSlotId must match inputs.projectGraph for track:lead", issues)
            self.assertIn("tracks is missing project instrument role track track:pad", issues)

    def test_rejects_capability_drift_from_backend_name(self) -> None:
        readiness = native_production_readiness()
        readiness["capabilities"]["sf2Sampling"] = False
        readiness["capabilities"]["arrangementEngine"] = True

        issues = validate_backend_readiness.validate(readiness)

        self.assertIn("capabilities.sf2Sampling must match backend native-production (true)", issues)
        self.assertIn("capabilities.arrangementEngine must match backend native-production (false)", issues)

    def test_rejects_render_mode_boolean_inconsistency(self) -> None:
        readiness = native_production_readiness()
        readiness["tracks"][1]["renderMode"] = "unavailable"
        readiness["tracks"][1]["canRenderAudibly"] = True
        readiness["tracks"][2]["usesPreviewFallback"] = True

        issues = validate_backend_readiness.validate(readiness)

        self.assertTrue(any("canRenderAudibly must be false" in issue for issue in issues))
        self.assertTrue(any("usesPreviewFallback must be false" in issue for issue in issues))
        self.assertTrue(any("summary.unavailableTracks" in issue for issue in issues))
        self.assertTrue(any("summary.vst3PluginTracks" in issue for issue in issues))

    def test_rejects_render_modes_not_supported_by_capabilities(self) -> None:
        sf2_only = native_production_readiness()
        sf2_only["backend"] = "sf2-sampler"
        sf2_only["capabilities"] = {
            "builtinPreview": True,
            "vst3PluginHosting": False,
            "sf2Sampling": True,
            "arrangementEngine": False,
        }
        sf2_only["tracks"][1]["renderMode"] = "vst3_plugin"

        juce_vst3 = native_production_readiness()
        juce_vst3["backend"] = "juce-vst3"
        juce_vst3["capabilities"] = {
            "builtinPreview": True,
            "vst3PluginHosting": True,
            "sf2Sampling": False,
            "arrangementEngine": False,
        }
        juce_vst3["tracks"][2]["renderMode"] = "soundfont"

        sf2_issues = validate_backend_readiness.validate(sf2_only)
        juce_issues = validate_backend_readiness.validate(juce_vst3)

        self.assertIn("tracks[1].renderMode vst3_plugin requires capabilities.vst3PluginHosting", sf2_issues)
        self.assertIn("tracks[2].renderMode soundfont requires capabilities.sf2Sampling", juce_issues)

    def test_rejects_unknown_backend_and_missing_track_identity(self) -> None:
        readiness = native_production_readiness()
        readiness["backend"] = "browser-audio"
        readiness["tracks"][0]["trackId"] = ""
        readiness["tracks"][0]["instrumentSlotId"] = ""

        issues = validate_backend_readiness.validate(readiness)

        self.assertIn("backend is invalid", issues)
        self.assertIn("tracks[0].trackId must be a non-empty string", issues)
        self.assertIn("tracks[0].instrumentSlotId must be a non-empty string", issues)


if __name__ == "__main__":
    unittest.main()
