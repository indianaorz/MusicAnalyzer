#!/usr/bin/env python3

from __future__ import annotations

import importlib.util
import math
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import wave


REPO_ROOT = Path(__file__).resolve().parents[2]


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


render_sf2_preview = load_module(
    "render_sf2_preview",
    REPO_ROOT / "tools" / "render_sf2_preview" / "render_sf2_preview.py",
)


def riff_chunk(chunk_id: bytes, payload: bytes) -> bytes:
    padding = b"\x00" if len(payload) % 2 else b""
    return chunk_id + struct.pack("<I", len(payload)) + payload + padding


def sf2_name(value: str) -> bytes:
    encoded = value.encode("latin-1")[:19]
    return encoded + (b"\x00" * (20 - len(encoded)))


def phdr_record(name: str, preset: int, bank: int, bag_index: int) -> bytes:
    return struct.pack("<20sHHHIII", sf2_name(name), preset, bank, bag_index, 0, 0, 0)


def inst_record(name: str, bag_index: int) -> bytes:
    return struct.pack("<20sH", sf2_name(name), bag_index)


def bag_record(gen_index: int, mod_index: int = 0) -> bytes:
    return struct.pack("<HH", gen_index, mod_index)


def gen_record(oper: int, amount: int) -> bytes:
    return struct.pack("<HH", oper, amount)


def shdr_record(name: str, start: int, end: int, sample_rate: int, root_key: int, sample_type: int = 1) -> bytes:
    return struct.pack(
        "<20sIIIIIBbHH",
        sf2_name(name),
        start,
        end,
        start,
        end,
        sample_rate,
        root_key,
        0,
        0,
        sample_type,
    )


def playable_sf2_bytes() -> bytes:
    source_rate = 22050
    sample_count = source_rate // 5
    samples = [
        int(math.sin(2.0 * math.pi * 440.0 * index / source_rate) * 18000)
        for index in range(sample_count)
    ]
    smpl = struct.pack(f"<{len(samples)}h", *samples)

    phdr = b"".join(
        [
            phdr_record("Preview Preset", 0, 0, 0),
            phdr_record("EOP", 0, 0, 1),
        ]
    )
    pbag = b"".join([bag_record(0), bag_record(1)])
    pgen = gen_record(41, 0)
    inst = b"".join([inst_record("Preview Inst", 0), inst_record("EOI", 1)])
    ibag = b"".join([bag_record(0), bag_record(2)])
    igen = b"".join([gen_record(53, 0), gen_record(58, 69)])
    shdr = b"".join(
        [
            shdr_record("Preview Sample", 0, len(samples), source_rate, 69),
            shdr_record("EOS", len(samples), len(samples), source_rate, 0),
        ]
    )

    sdta = riff_chunk(b"LIST", b"sdta" + riff_chunk(b"smpl", smpl))
    pdta = riff_chunk(
        b"LIST",
        b"pdta"
        + riff_chunk(b"phdr", phdr)
        + riff_chunk(b"pbag", pbag)
        + riff_chunk(b"pgen", pgen)
        + riff_chunk(b"inst", inst)
        + riff_chunk(b"ibag", ibag)
        + riff_chunk(b"igen", igen)
        + riff_chunk(b"shdr", shdr),
    )
    body = b"sfbk" + sdta + pdta
    return b"RIFF" + struct.pack("<I", len(body)) + body


class RenderSf2PreviewTests(unittest.TestCase):
    def test_render_preview_writes_non_silent_wav(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sf2_path = root / "preview.sf2"
            output_path = root / "preview.wav"
            sf2_path.write_bytes(playable_sf2_bytes())

            summary = render_sf2_preview.render_preview(
                sf2_path,
                output_path,
                bank=0,
                preset=0,
                midi_note=69,
                velocity=96,
                duration_seconds=0.05,
                sample_rate=22050,
            )

            self.assertEqual(summary["schemaVersion"], "musicgraph-sf2-preview-render/v1")
            self.assertEqual(summary["presetName"], "Preview Preset")
            self.assertEqual(summary["instrumentName"], "Preview Inst")
            self.assertEqual(summary["sampleName"], "Preview Sample")
            self.assertGreater(summary["frames"], 0)
            self.assertGreater(summary["peak"], 0)

            with wave.open(str(output_path), "rb") as wav:
                self.assertEqual(wav.getnchannels(), 1)
                self.assertEqual(wav.getframerate(), 22050)
                self.assertGreater(wav.getnframes(), 0)
                frames = wav.readframes(wav.getnframes())
                values = [
                    int.from_bytes(frames[index:index + 2], "little", signed=True)
                    for index in range(0, min(len(frames), 4000), 2)
                ]
                self.assertGreater(max(abs(value) for value in values), 0)

    def test_missing_preset_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sf2_path = root / "preview.sf2"
            sf2_path.write_bytes(playable_sf2_bytes())
            with self.assertRaisesRegex(ValueError, "preset bank=0 preset=1 not found"):
                render_sf2_preview.render_preview(
                    sf2_path,
                    root / "missing.wav",
                    bank=0,
                    preset=1,
                    midi_note=69,
                    velocity=96,
                    duration_seconds=0.05,
                    sample_rate=22050,
                )

    def test_parse_rejects_inventory_only_sf2_without_sample_chunks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            sf2_path = Path(tmp) / "metadata-only.sf2"
            sf2_path.write_bytes(b"RIFF\x04\x00\x00\x00sfbk")
            with self.assertRaisesRegex(ValueError, "missing required pdta chunks"):
                render_sf2_preview.parse_sf2(sf2_path)


if __name__ == "__main__":
    unittest.main()
