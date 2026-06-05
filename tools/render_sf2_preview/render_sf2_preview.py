#!/usr/bin/env python3
"""Render a tiny SoundFont2 preset preview to WAV.

This is an offline sample-rendering boundary. It reads SF2 sample data and the
minimal preset/instrument generator path needed to audition a preset, but it
does not run on the realtime audio path and is not a full sampler.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
import math
from pathlib import Path
import struct
import wave


SCHEMA_VERSION = "musicgraph-sf2-preview-render/v1"


@dataclass(frozen=True)
class PresetHeader:
    name: str
    preset: int
    bank: int
    bag_index: int


@dataclass(frozen=True)
class InstrumentHeader:
    name: str
    bag_index: int


@dataclass(frozen=True)
class Bag:
    gen_index: int
    mod_index: int


@dataclass(frozen=True)
class Generator:
    oper: int
    amount: int


@dataclass(frozen=True)
class SampleHeader:
    name: str
    start: int
    end: int
    start_loop: int
    end_loop: int
    sample_rate: int
    original_pitch: int
    pitch_correction: int
    sample_link: int
    sample_type: int


@dataclass(frozen=True)
class SampleSelection:
    preset_name: str
    instrument_name: str
    sample_name: str
    sample_rate: int
    root_key: int
    samples: list[int]


@dataclass(frozen=True)
class SoundFont:
    presets: list[PresetHeader]
    preset_bags: list[Bag]
    preset_generators: list[Generator]
    instruments: list[InstrumentHeader]
    instrument_bags: list[Bag]
    instrument_generators: list[Generator]
    sample_headers: list[SampleHeader]
    sample_data: list[int]


def read_u32_le(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def iter_riff_chunks(data: bytes, start: int, end: int):
    offset = start
    while offset + 8 <= end:
        chunk_id = data[offset:offset + 4]
        chunk_size = read_u32_le(data, offset + 4)
        payload_start = offset + 8
        payload_end = payload_start + chunk_size
        if payload_end > end:
            raise ValueError("RIFF chunk extends past file end")
        yield chunk_id, payload_start, payload_end
        offset = payload_end + (chunk_size % 2)


def decode_name(raw: bytes) -> str:
    return raw.split(b"\x00", 1)[0].decode("latin-1", errors="replace").strip()


def signed_amount(amount: int) -> int:
    return struct.unpack("<h", struct.pack("<H", amount & 0xFFFF))[0]


def amount_range(amount: int) -> tuple[int, int]:
    return amount & 0xFF, (amount >> 8) & 0xFF


def parse_phdr(payload: bytes) -> list[PresetHeader]:
    if len(payload) % 38 != 0:
        raise ValueError("phdr chunk size is not a multiple of 38")
    records: list[PresetHeader] = []
    for offset in range(0, len(payload), 38):
        name_raw, preset, bank, bag_index, _library, _genre, _morphology = struct.unpack_from("<20sHHHIII", payload, offset)
        name = decode_name(name_raw)
        if name != "EOP":
            records.append(PresetHeader(name, preset, bank, bag_index))
        else:
            records.append(PresetHeader(name, preset, bank, bag_index))
    return records


def parse_inst(payload: bytes) -> list[InstrumentHeader]:
    if len(payload) % 22 != 0:
        raise ValueError("inst chunk size is not a multiple of 22")
    records: list[InstrumentHeader] = []
    for offset in range(0, len(payload), 22):
        name_raw, bag_index = struct.unpack_from("<20sH", payload, offset)
        records.append(InstrumentHeader(decode_name(name_raw), bag_index))
    return records


def parse_bag(payload: bytes, chunk_name: str) -> list[Bag]:
    if len(payload) % 4 != 0:
        raise ValueError(f"{chunk_name} chunk size is not a multiple of 4")
    return [
        Bag(*struct.unpack_from("<HH", payload, offset))
        for offset in range(0, len(payload), 4)
    ]


def parse_generators(payload: bytes, chunk_name: str) -> list[Generator]:
    if len(payload) % 4 != 0:
        raise ValueError(f"{chunk_name} chunk size is not a multiple of 4")
    return [
        Generator(*struct.unpack_from("<HH", payload, offset))
        for offset in range(0, len(payload), 4)
    ]


def parse_shdr(payload: bytes) -> list[SampleHeader]:
    if len(payload) % 46 != 0:
        raise ValueError("shdr chunk size is not a multiple of 46")
    records: list[SampleHeader] = []
    for offset in range(0, len(payload), 46):
        (
            name_raw,
            start,
            end,
            start_loop,
            end_loop,
            sample_rate,
            original_pitch,
            pitch_correction,
            sample_link,
            sample_type,
        ) = struct.unpack_from("<20sIIIIIBbHH", payload, offset)
        records.append(
            SampleHeader(
                decode_name(name_raw),
                start,
                end,
                start_loop,
                end_loop,
                sample_rate,
                original_pitch,
                pitch_correction,
                sample_link,
                sample_type,
            )
        )
    return records


def parse_smpl(payload: bytes) -> list[int]:
    if len(payload) % 2 != 0:
        raise ValueError("smpl chunk size must be even")
    return list(struct.unpack(f"<{len(payload) // 2}h", payload))


def parse_sf2(path: Path) -> SoundFont:
    data = path.read_bytes()
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"sfbk":
        raise ValueError("not a RIFF sfbk SoundFont")

    pdta_chunks: dict[bytes, bytes] = {}
    sample_data: list[int] = []

    for chunk_id, payload_start, payload_end in iter_riff_chunks(data, 12, len(data)):
        if chunk_id != b"LIST" or payload_end - payload_start < 4:
            continue
        list_type = data[payload_start:payload_start + 4]
        if list_type == b"pdta":
            for sub_id, sub_start, sub_end in iter_riff_chunks(data, payload_start + 4, payload_end):
                pdta_chunks[sub_id] = data[sub_start:sub_end]
        elif list_type == b"sdta":
            for sub_id, sub_start, sub_end in iter_riff_chunks(data, payload_start + 4, payload_end):
                if sub_id == b"smpl":
                    sample_data = parse_smpl(data[sub_start:sub_end])

    required = [b"phdr", b"pbag", b"pgen", b"inst", b"ibag", b"igen", b"shdr"]
    missing = [name.decode("ascii") for name in required if name not in pdta_chunks]
    if missing:
        raise ValueError("SoundFont missing required pdta chunks: " + ", ".join(missing))
    if not sample_data:
        raise ValueError("SoundFont sample data chunk smpl not found or empty")

    return SoundFont(
        presets=parse_phdr(pdta_chunks[b"phdr"]),
        preset_bags=parse_bag(pdta_chunks[b"pbag"], "pbag"),
        preset_generators=parse_generators(pdta_chunks[b"pgen"], "pgen"),
        instruments=parse_inst(pdta_chunks[b"inst"]),
        instrument_bags=parse_bag(pdta_chunks[b"ibag"], "ibag"),
        instrument_generators=parse_generators(pdta_chunks[b"igen"], "igen"),
        sample_headers=parse_shdr(pdta_chunks[b"shdr"]),
        sample_data=sample_data,
    )


def generator_range(generators: list[Generator], bags: list[Bag], bag_index: int) -> list[Generator]:
    if bag_index + 1 >= len(bags):
        return []
    start = bags[bag_index].gen_index
    end = bags[bag_index + 1].gen_index
    return generators[start:end]


def generator_amount(generators: list[Generator], oper: int) -> int | None:
    for generator in generators:
        if generator.oper == oper:
            return generator.amount
    return None


def select_sample(sf2: SoundFont, bank: int, preset: int, midi_note: int) -> SampleSelection:
    matching_preset_index = next(
        (
            index for index, candidate in enumerate(sf2.presets[:-1])
            if candidate.bank == bank and candidate.preset == preset
        ),
        None,
    )
    if matching_preset_index is None:
        raise ValueError(f"preset bank={bank} preset={preset} not found")

    preset_header = sf2.presets[matching_preset_index]
    next_preset = sf2.presets[matching_preset_index + 1]
    for preset_bag_index in range(preset_header.bag_index, next_preset.bag_index):
        preset_generators = generator_range(sf2.preset_generators, sf2.preset_bags, preset_bag_index)
        instrument_id = generator_amount(preset_generators, 41)
        if instrument_id is None:
            continue
        if instrument_id >= len(sf2.instruments) - 1:
            raise ValueError(f"preset references missing instrument id {instrument_id}")

        instrument = sf2.instruments[instrument_id]
        next_instrument = sf2.instruments[instrument_id + 1]
        for instrument_bag_index in range(instrument.bag_index, next_instrument.bag_index):
            instrument_generators = generator_range(sf2.instrument_generators, sf2.instrument_bags, instrument_bag_index)
            key_range_amount = generator_amount(instrument_generators, 43)
            if key_range_amount is not None:
                low_key, high_key = amount_range(key_range_amount)
                if not (low_key <= midi_note <= high_key):
                    continue

            sample_id = generator_amount(instrument_generators, 53)
            if sample_id is None:
                continue
            if sample_id >= len(sf2.sample_headers) - 1:
                raise ValueError(f"instrument references missing sample id {sample_id}")

            sample = sf2.sample_headers[sample_id]
            if sample.end <= sample.start or sample.end > len(sf2.sample_data):
                raise ValueError(f"sample {sample.name} has invalid sample range")
            root_key_amount = generator_amount(instrument_generators, 58)
            root_key = signed_amount(root_key_amount) if root_key_amount is not None else sample.original_pitch
            if root_key <= 0 or root_key > 127:
                root_key = midi_note
            return SampleSelection(
                preset_name=preset_header.name,
                instrument_name=instrument.name,
                sample_name=sample.name,
                sample_rate=sample.sample_rate,
                root_key=root_key,
                samples=sf2.sample_data[sample.start:sample.end],
            )

    raise ValueError(f"preset bank={bank} preset={preset} has no sample zone for MIDI note {midi_note}")


def render_selection(selection: SampleSelection, midi_note: int, velocity: int, duration_seconds: float, output_sample_rate: int) -> list[int]:
    output_frames = max(1, int(round(duration_seconds * output_sample_rate)))
    pitch_ratio = 2.0 ** ((midi_note - selection.root_key) / 12.0)
    source_step = (selection.sample_rate / output_sample_rate) * pitch_ratio
    gain = max(1, min(127, velocity)) / 127.0
    fade_frames = min(output_frames // 2, max(1, int(output_sample_rate * 0.005)))

    output: list[int] = []
    source_position = 0.0
    for frame in range(output_frames):
        index = int(source_position)
        if index + 1 >= len(selection.samples):
            break
        fraction = source_position - index
        interpolated = selection.samples[index] * (1.0 - fraction) + selection.samples[index + 1] * fraction
        envelope = 1.0
        if frame < fade_frames:
            envelope = frame / fade_frames
        elif output_frames - frame < fade_frames:
            envelope = (output_frames - frame) / fade_frames
        value = int(max(-32768, min(32767, round(interpolated * gain * envelope))))
        output.append(value)
        source_position += source_step

    if not output:
        raise ValueError("sample zone produced no output frames")
    return output


def write_wav(path: Path, samples: list[int], sample_rate: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(sample_rate)
        wav.writeframes(b"".join(struct.pack("<h", sample) for sample in samples))


def render_preview(sf2_path: Path, output_path: Path, bank: int, preset: int, midi_note: int, velocity: int, duration_seconds: float, sample_rate: int) -> dict[str, object]:
    if midi_note < 0 or midi_note > 127:
        raise ValueError("--midi-note must be 0..127")
    if velocity < 1 or velocity > 127:
        raise ValueError("--velocity must be 1..127")
    if duration_seconds <= 0 or not math.isfinite(duration_seconds):
        raise ValueError("--duration must be positive")
    if sample_rate < 8000 or sample_rate > 384000:
        raise ValueError("--sample-rate must be between 8000 and 384000")

    sf2 = parse_sf2(sf2_path)
    selection = select_sample(sf2, bank, preset, midi_note)
    rendered = render_selection(selection, midi_note, velocity, duration_seconds, sample_rate)
    write_wav(output_path, rendered, sample_rate)
    peak = max(abs(sample) for sample in rendered)
    return {
        "schemaVersion": SCHEMA_VERSION,
        "sf2Path": str(sf2_path),
        "outputPath": str(output_path),
        "bank": bank,
        "preset": preset,
        "presetName": selection.preset_name,
        "instrumentName": selection.instrument_name,
        "sampleName": selection.sample_name,
        "midiNote": midi_note,
        "sampleRate": sample_rate,
        "frames": len(rendered),
        "peak": peak,
    }


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sf2", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--bank", type=int, default=0)
    parser.add_argument("--preset", type=int, default=0)
    parser.add_argument("--midi-note", type=int, default=60)
    parser.add_argument("--velocity", type=int, default=96)
    parser.add_argument("--duration", type=float, default=0.25)
    parser.add_argument("--sample-rate", type=int, default=44100)
    return parser


def main() -> int:
    args = build_parser().parse_args()
    try:
        summary = render_preview(
            args.sf2,
            args.output,
            args.bank,
            args.preset,
            args.midi_note,
            args.velocity,
            args.duration,
            args.sample_rate,
        )
    except (OSError, ValueError) as error:
        print(f"error: {error}", file=__import__("sys").stderr)
        return 1
    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
