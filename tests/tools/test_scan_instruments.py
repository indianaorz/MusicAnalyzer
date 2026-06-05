#!/usr/bin/env python3

from __future__ import annotations

import importlib.util
from pathlib import Path
import struct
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


scan_instruments = load_module(
    "scan_instruments",
    REPO_ROOT / "tools" / "scan_instruments" / "scan_instruments.py",
)


def riff_chunk(chunk_id: bytes, payload: bytes) -> bytes:
    padding = b"\x00" if len(payload) % 2 else b""
    return chunk_id + struct.pack("<I", len(payload)) + payload + padding


def phdr_record(name: str, preset: int, bank: int, bag_index: int) -> bytes:
    encoded = name.encode("latin-1")[:19]
    name_bytes = encoded + (b"\x00" * (20 - len(encoded)))
    return struct.pack("<20sHHHIII", name_bytes, preset, bank, bag_index, 0, 0, 0)


def minimal_sf2_bytes() -> bytes:
    phdr = b"".join(
        [
            phdr_record("Bright Piano", 1, 0, 0),
            phdr_record("Bass", 33, 0, 1),
            phdr_record("EOP", 0, 0, 2),
        ]
    )
    pdta = riff_chunk(b"phdr", phdr)
    body = b"sfbk" + riff_chunk(b"LIST", b"pdta" + pdta)
    return b"RIFF" + struct.pack("<I", len(body)) + body


class ScanInstrumentsTests(unittest.TestCase):
    def test_scan_builds_valid_catalog_for_builtin_vst3_and_sf2(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            vst3_root = root / "vst3"
            sf2_root = root / "soundfonts"
            (vst3_root / "Vendor" / "Chip Synth.vst3").mkdir(parents=True)
            sf2_root.mkdir()
            (sf2_root / "SNES Bass.sf2").write_bytes(minimal_sf2_bytes())

            catalog = scan_instruments.build_catalog([vst3_root], [sf2_root])

            self.assertEqual(scan_instruments.validate_catalog(catalog), [])
            self.assertEqual(catalog["schemaVersion"], "musicgraph-instrument-catalog/v1")
            self.assertEqual(catalog["summary"]["builtin"], 2)
            self.assertEqual(catalog["summary"]["vst3"], 1)
            self.assertEqual(catalog["summary"]["sf2"], 1)
            ids = {instrument["id"] for instrument in catalog["instruments"]}
            self.assertIn("instrument:builtin:sine", ids)
            self.assertIn("instrument:vst3:chip-synth", ids)
            self.assertIn("instrument:sf2:snes-bass", ids)
            sf2 = next(instrument for instrument in catalog["instruments"] if instrument["id"] == "instrument:sf2:snes-bass")
            self.assertEqual(sf2["sf2PresetCount"], 2)
            self.assertEqual(sf2["sf2Presets"][0], {"name": "Bright Piano", "bank": 0, "preset": 1})
            self.assertEqual(sf2["sf2Presets"][1], {"name": "Bass", "bank": 0, "preset": 33})

    def test_validation_rejects_summary_drift_and_missing_plugin_path(self) -> None:
        catalog = {
            "schemaVersion": "musicgraph-instrument-catalog/v1",
            "summary": {"total": 1, "builtin": 0, "vst3": 0, "sf2": 0},
            "sourceRoots": {"vst3": [], "sf2": []},
            "instruments": [
                {
                    "id": "instrument:vst3:test",
                    "kind": "vst3",
                    "name": "Test",
                    "available": True,
                    "warnings": [],
                    "pluginFormat": "VST3",
                }
            ],
        }

        issues = scan_instruments.validate_catalog(catalog)
        self.assertTrue(any("path is required" in issue for issue in issues))
        self.assertTrue(any("summary.vst3" in issue for issue in issues))

    def test_scan_marks_unparseable_sf2_without_rejecting_inventory(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            sf2_root = Path(tmp)
            (sf2_root / "Broken.sf2").write_bytes(b"RIFF....sfbk")

            catalog = scan_instruments.build_catalog([], [sf2_root], include_defaults=False)

            self.assertEqual(scan_instruments.validate_catalog(catalog), [])
            self.assertEqual(catalog["summary"]["sf2"], 1)
            self.assertTrue(catalog["instruments"][0]["warnings"])

    def test_validation_rejects_bad_sf2_preset_metadata(self) -> None:
        catalog = {
            "schemaVersion": "musicgraph-instrument-catalog/v1",
            "summary": {"total": 1, "builtin": 0, "vst3": 0, "sf2": 1},
            "sourceRoots": {"vst3": [], "sf2": []},
            "instruments": [
                {
                    "id": "instrument:sf2:test",
                    "kind": "sf2",
                    "name": "Test",
                    "available": True,
                    "warnings": [],
                    "pluginFormat": "SoundFont2",
                    "path": "test.sf2",
                    "sf2PresetCount": 2,
                    "sf2Presets": [{"name": "Preset", "bank": 0, "preset": 1}],
                }
            ],
        }

        issues = scan_instruments.validate_catalog(catalog)
        self.assertTrue(any("sf2PresetCount must match" in issue for issue in issues))


if __name__ == "__main__":
    unittest.main()
