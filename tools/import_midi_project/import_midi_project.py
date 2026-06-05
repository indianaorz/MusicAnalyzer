#!/usr/bin/env python3
"""Import a Standard MIDI File into a minimal MusicGraph project graph."""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[2]
VALIDATE_PROJECT_GRAPH_PATH = REPO_ROOT / "tools" / "validate_project_graph" / "validate_project_graph.py"


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


validate_project_graph = load_module("validate_project_graph", VALIDATE_PROJECT_GRAPH_PATH)


def slug(value: object) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9]+", "-", str(value or "")).strip("-").lower()
    return cleaned or "unnamed"


def stable_digest_bytes(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def as_list(value: object) -> list:
    return value if isinstance(value, list) else []


def as_dict(value: object) -> dict:
    return value if isinstance(value, dict) else {}


def load_json(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def write_json(path: Path, value: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")


class ByteReader:
    def __init__(self, data: bytes):
        self.data = data
        self.offset = 0

    def remaining(self) -> int:
        return len(self.data) - self.offset

    def read(self, count: int) -> bytes:
        if count < 0 or self.offset + count > len(self.data):
            raise ValueError("unexpected end of MIDI data")
        result = self.data[self.offset:self.offset + count]
        self.offset += count
        return result

    def read_u16(self) -> int:
        return int.from_bytes(self.read(2), "big")

    def read_u32(self) -> int:
        return int.from_bytes(self.read(4), "big")

    def read_varlen(self) -> int:
        value = 0
        for _ in range(4):
            byte = self.read(1)[0]
            value = (value << 7) | (byte & 0x7F)
            if byte < 0x80:
                return value
        raise ValueError("MIDI variable-length quantity is too long")


def decode_text(payload: bytes) -> str:
    return payload.decode("utf-8", errors="replace").strip("\x00").strip()


def ticks_to_beats(ticks: int, ticks_per_beat: int) -> float:
    return round(ticks / ticks_per_beat, 6)


def parse_track(track_data: bytes, track_index: int, ticks_per_beat: int) -> tuple[list[dict[str, Any]], list[dict[str, Any]], list[dict[str, Any]], list[str], str]:
    reader = ByteReader(track_data)
    absolute_tick = 0
    running_status: int | None = None
    track_name = f"Track {track_index + 1}"
    notes: list[dict[str, Any]] = []
    tempos: list[dict[str, Any]] = []
    time_signatures: list[dict[str, Any]] = []
    warnings: list[str] = []
    active: dict[tuple[int, int], list[dict[str, Any]]] = {}

    while reader.remaining() > 0:
        absolute_tick += reader.read_varlen()
        status_or_data = reader.read(1)[0]
        if status_or_data == 0xFF:
            meta_type = reader.read(1)[0]
            length = reader.read_varlen()
            payload = reader.read(length)
            if meta_type == 0x2F:
                break
            if meta_type == 0x03 and payload:
                track_name = decode_text(payload) or track_name
            elif meta_type == 0x51 and length == 3:
                mpqn = int.from_bytes(payload, "big")
                if mpqn > 0:
                    tempos.append({
                        "beat": ticks_to_beats(absolute_tick, ticks_per_beat),
                        "bpm": round(60000000 / mpqn, 6),
                    })
            elif meta_type == 0x58 and length >= 2:
                denominator = 2 ** payload[1]
                time_signatures.append({
                    "beat": ticks_to_beats(absolute_tick, ticks_per_beat),
                    "numerator": payload[0],
                    "denominator": denominator,
                })
            continue

        if status_or_data in (0xF0, 0xF7):
            length = reader.read_varlen()
            reader.read(length)
            running_status = None
            continue

        if status_or_data & 0x80:
            status = status_or_data
            running_status = status
            first_data: int | None = None
        else:
            if running_status is None:
                raise ValueError("MIDI running status used before a status byte")
            status = running_status
            first_data = status_or_data

        message_type = status & 0xF0
        channel = status & 0x0F
        if message_type in (0xC0, 0xD0):
            data_bytes = [first_data if first_data is not None else reader.read(1)[0]]
        else:
            data_bytes = [first_data if first_data is not None else reader.read(1)[0], reader.read(1)[0]]

        if message_type not in (0x80, 0x90):
            continue

        pitch = data_bytes[0]
        velocity = data_bytes[1]
        key = (channel, pitch)
        if message_type == 0x90 and velocity > 0:
            active.setdefault(key, []).append({
                "startTick": absolute_tick,
                "velocity": velocity,
            })
            continue

        starts = active.get(key, [])
        if not starts:
            warnings.append(f"unmatched note-off track={track_index} channel={channel + 1} pitch={pitch} tick={absolute_tick}")
            continue
        start = starts.pop(0)
        if not starts:
            active.pop(key, None)
        if absolute_tick <= start["startTick"]:
            warnings.append(f"zero-length note skipped track={track_index} channel={channel + 1} pitch={pitch} tick={absolute_tick}")
            continue
        notes.append({
            "trackIndex": track_index,
            "trackName": track_name,
            "channel": channel + 1,
            "pitch": pitch,
            "velocity": start["velocity"],
            "startTick": start["startTick"],
            "endTick": absolute_tick,
            "startBeat": ticks_to_beats(start["startTick"], ticks_per_beat),
            "durationBeats": ticks_to_beats(absolute_tick - start["startTick"], ticks_per_beat),
        })

    for (channel, pitch), starts in sorted(active.items()):
        for start in starts:
            warnings.append(f"unmatched note-on track={track_index} channel={channel + 1} pitch={pitch} tick={start['startTick']}")

    notes.sort(key=lambda note: (note["startTick"], note["endTick"], note["pitch"], note["channel"]))
    return notes, tempos, time_signatures, warnings, track_name


def parse_midi(data: bytes) -> dict[str, Any]:
    reader = ByteReader(data)
    if reader.read(4) != b"MThd":
        raise ValueError("MIDI file must start with MThd")
    header_length = reader.read_u32()
    if header_length < 6:
        raise ValueError("MIDI header length must be at least 6")
    header = ByteReader(reader.read(header_length))
    midi_format = header.read_u16()
    track_count = header.read_u16()
    division = header.read_u16()
    if division & 0x8000:
        raise ValueError("SMPTE-time MIDI division is not supported")
    if division <= 0:
        raise ValueError("MIDI ticks-per-beat division must be positive")

    tracks: list[dict[str, Any]] = []
    notes: list[dict[str, Any]] = []
    tempos: list[dict[str, Any]] = []
    time_signatures: list[dict[str, Any]] = []
    warnings: list[str] = []
    for track_index in range(track_count):
        if reader.read(4) != b"MTrk":
            raise ValueError(f"track {track_index} must start with MTrk")
        track_length = reader.read_u32()
        track_notes, track_tempos, track_time_signatures, track_warnings, track_name = parse_track(
            reader.read(track_length),
            track_index,
            division,
        )
        tracks.append({
            "trackIndex": track_index,
            "name": track_name,
            "noteCount": len(track_notes),
        })
        notes.extend(track_notes)
        tempos.extend(track_tempos)
        time_signatures.extend(track_time_signatures)
        warnings.extend(track_warnings)

    notes.sort(key=lambda note: (note["trackIndex"], note["channel"], note["startTick"], note["pitch"]))
    tempos = normalize_tempo_map(tempos)
    time_signatures = normalize_time_signature_map(time_signatures)
    return {
        "format": midi_format,
        "trackCount": track_count,
        "ticksPerBeat": division,
        "tracks": tracks,
        "notes": notes,
        "tempoMap": tempos,
        "timeSignatureMap": time_signatures,
        "warnings": warnings,
    }


def normalized_map(entries: list[dict[str, Any]], defaults: dict[str, Any]) -> list[dict[str, Any]]:
    normalized = sorted(entries, key=lambda item: float(item.get("beat", 0.0)))
    if not normalized or float(normalized[0].get("beat", 0.0)) > 0.0:
        normalized.insert(0, dict(defaults))

    by_beat: dict[float, dict[str, Any]] = {}
    for entry in normalized:
        by_beat[float(entry.get("beat", 0.0))] = entry
    return [by_beat[beat] for beat in sorted(by_beat)]


def normalize_tempo_map(entries: list[dict[str, Any]]) -> list[dict[str, Any]]:
    return normalized_map(entries, {"beat": 0.0, "bpm": 120.0})


def normalize_time_signature_map(entries: list[dict[str, Any]]) -> list[dict[str, Any]]:
    return normalized_map(entries, {"beat": 0.0, "numerator": 4, "denominator": 4})


def edge(edge_id: str, edge_type: str, source_kind: str, source_id: str, target_kind: str, target_id: str,
         order_index: int | None = None, order_path: list[int] | None = None,
         evidence: str = "midi_import") -> dict[str, Any]:
    return {
        "id": edge_id,
        "type": edge_type,
        "sourceKind": source_kind,
        "sourceId": source_id,
        "targetKind": target_kind,
        "targetId": target_id,
        "orderIndex": order_index,
        "orderPath": order_path,
        "evidence": evidence,
    }


def build_project_from_midi(data: bytes, source_path: Path) -> dict[str, Any]:
    parsed = parse_midi(data)
    source_slug = slug(source_path.stem)
    source_id = f"catalog:midi:{source_slug}"
    root_id = f"song-root:midi:{source_slug}"
    section_id = f"section:midi:{source_slug}:imported"
    skeleton_id = f"skeleton:midi:{source_slug}:imported"
    notes = [note for note in parsed["notes"] if note["durationBeats"] > 0]
    max_end_beat = max((note["startBeat"] + note["durationBeats"] for note in notes), default=4.0)
    section_end = float(max(4, math.ceil(max_end_beat)))
    grouped: dict[tuple[int, int], list[dict[str, Any]]] = {}
    for note in notes:
        grouped.setdefault((note["trackIndex"], note["channel"]), []).append(note)

    relationships: list[dict[str, Any]] = [
        edge(
            f"edge:contains:midi:{source_slug}:root:section",
            "contains",
            "complete_song",
            root_id,
            "section",
            section_id,
            0,
            [0],
        ),
        edge(
            f"edge:contains:midi:{source_slug}:section:skeleton",
            "contains",
            "section",
            section_id,
            "subsection_skeleton",
            skeleton_id,
            0,
            [0, 0],
        ),
    ]
    role_tracks: list[dict[str, Any]] = []
    clips: list[dict[str, Any]] = []
    raw_events: list[dict[str, Any]] = []

    for track_order, ((track_index, channel), group_notes) in enumerate(sorted(grouped.items())):
        track_name = str(group_notes[0].get("trackName") or f"Track {track_index + 1}")
        track_slug = f"t{track_index + 1}-ch{channel}"
        track_id = f"track:midi:{source_slug}:{track_slug}"
        clip_id = f"clip:midi:{source_slug}:{track_slug}"
        role = slug(track_name)
        role_tracks.append({
            "id": track_id,
            "sectionId": section_id,
            "role": role,
            "sourceMidiTrackIndex": track_index,
            "sourceMidiTrackName": track_name,
            "sourceMidiChannel": channel,
            "instrumentSlotId": "instrument:builtin:sine",
        })
        relationships.append(edge(
            f"edge:contains:midi:{source_slug}:skeleton:{track_slug}",
            "contains",
            "subsection_skeleton",
            skeleton_id,
            "instrument_role",
            track_id,
            track_order,
            [0, 0, track_order],
        ))
        relationships.append(edge(
            f"edge:contains:midi:{source_slug}:track:{track_slug}:clip",
            "contains",
            "instrument_role",
            track_id,
            "clip",
            clip_id,
            0,
            [0, 0, track_order, 0],
        ))

        clip_notes: list[dict[str, Any]] = []
        for note_order, note in enumerate(group_notes):
            note_id = f"note:midi:{source_slug}:{track_slug}:{note_order + 1}"
            raw_on_id = f"raw:midi:{source_slug}:{track_slug}:{note_order + 1}:on"
            raw_off_id = f"raw:midi:{source_slug}:{track_slug}:{note_order + 1}:off"
            clip_notes.append({
                "id": note_id,
                "pitch": note["pitch"],
                "velocity": note["velocity"],
                "startBeat": note["startBeat"],
                "durationBeats": note["durationBeats"],
                "channel": channel,
                "source": "imported_midi",
                "rawPerformanceEventIds": [raw_on_id, raw_off_id],
                "sourceMidi": {
                    "trackIndex": track_index,
                    "trackName": track_name,
                    "channel": channel,
                    "startTick": note["startTick"],
                    "endTick": note["endTick"],
                },
            })
            raw_events.extend([
                {
                    "id": raw_on_id,
                    "type": "note_on",
                    "beat": note["startBeat"],
                    "pitch": note["pitch"],
                    "velocity": note["velocity"],
                    "source": "imported_midi",
                },
                {
                    "id": raw_off_id,
                    "type": "note_off",
                    "beat": round(note["startBeat"] + note["durationBeats"], 6),
                    "pitch": note["pitch"],
                    "velocity": 0,
                    "source": "imported_midi",
                },
            ])
            relationships.append(edge(
                f"edge:contains:midi:{source_slug}:clip:{track_slug}:note:{note_order + 1}",
                "contains",
                "clip",
                clip_id,
                "note",
                note_id,
                note_order,
                [0, 0, track_order, 0, note_order],
            ))

        clips.append({
            "id": clip_id,
            "sectionId": section_id,
            "trackId": track_id,
            "source": "imported_midi",
            "sourceMidiTrackIndex": track_index,
            "sourceMidiChannel": channel,
            "notes": clip_notes,
        })

    return {
        "schemaVersion": "musicgraph-project/v1",
        "projectId": f"project:midi:{source_slug}",
        "title": source_path.stem,
        "tempoMap": parsed["tempoMap"],
        "timeSignatureMap": parsed["timeSignatureMap"],
        "keyMap": [{"beat": 0.0, "root": "C", "mode": "major"}],
        "songStructure": {
            "rootNode": {
                "id": root_id,
                "kind": "complete_song",
                "childEdgeIds": [f"edge:contains:midi:{source_slug}:root:section"],
            }
        },
        "catalogSources": [
            {
                "id": source_id,
                "path": str(source_path),
                "schemaVersion": "standard-midi-file",
                "digest": stable_digest_bytes(data),
            }
        ],
        "sections": [
            {
                "id": section_id,
                "name": "Imported MIDI",
                "purpose": "imported_midi",
                "loop": {"startBeat": 0.0, "endBeat": section_end},
                "sourceCatalogId": source_id,
            }
        ],
        "subsectionSkeletons": [
            {
                "id": skeleton_id,
                "sectionId": section_id,
                "function": "imported_midi",
            }
        ],
        "instrumentRoleTracks": role_tracks,
        "clips": clips,
        "canonicalPatterns": [],
        "patternInstances": [],
        "patternCollections": [],
        "sectionFamilies": [],
        "variationFamilies": [],
        "callResponseGroups": [],
        "rawPerformanceEvents": raw_events,
        "relationships": relationships,
        "midiImport": {
            "schemaVersion": "musicgraph-midi-import/v1",
            "sourcePath": str(source_path),
            "sourceDigest": stable_digest_bytes(data),
            "format": parsed["format"],
            "sourceTrackCount": parsed["trackCount"],
            "ticksPerBeat": parsed["ticksPerBeat"],
            "warnings": parsed["warnings"],
            "counts": {
                "importedTracks": len(role_tracks),
                "importedClips": len(clips),
                "importedNotes": sum(len(clip["notes"]) for clip in clips),
                "rawPerformanceEvents": len(raw_events),
            },
        },
    }


def validate_imported_project(project: dict[str, Any], source_bytes: bytes | None = None) -> list[str]:
    issues = validate_project_graph.validate_project(project)
    midi_import = as_dict(project.get("midiImport"))
    if midi_import.get("schemaVersion") != "musicgraph-midi-import/v1":
        issues.append("midiImport.schemaVersion must be musicgraph-midi-import/v1")
    if source_bytes is not None and midi_import.get("sourceDigest") != stable_digest_bytes(source_bytes):
        issues.append("midiImport.sourceDigest must match source MIDI bytes")

    clips = [clip for clip in as_list(project.get("clips")) if isinstance(clip, dict)]
    notes = [
        note
        for clip in clips
        for note in as_list(clip.get("notes"))
        if isinstance(note, dict)
    ]
    raw_events = [event for event in as_list(project.get("rawPerformanceEvents")) if isinstance(event, dict)]
    counts = as_dict(midi_import.get("counts"))
    expected_counts = {
        "importedTracks": len(as_list(project.get("instrumentRoleTracks"))),
        "importedClips": len(clips),
        "importedNotes": len(notes),
        "rawPerformanceEvents": len(raw_events),
    }
    for key, expected in expected_counts.items():
        if counts.get(key) != expected:
            issues.append(f"midiImport.counts.{key} must match imported project graph")

    raw_event_ids = {event.get("id") for event in raw_events}
    for index, note in enumerate(notes):
        if note.get("source") != "imported_midi":
            issues.append(f"notes[{index}].source must be imported_midi")
        raw_ids = as_list(note.get("rawPerformanceEventIds"))
        if len(raw_ids) != 2:
            issues.append(f"notes[{index}].rawPerformanceEventIds must contain note-on and note-off ids")
        for raw_id in raw_ids:
            if raw_id not in raw_event_ids:
                issues.append(f"notes[{index}] references missing raw performance event: {raw_id}")
    return issues


def vlq(value: int) -> bytes:
    if value < 0:
        raise ValueError("VLQ value must be non-negative")
    bytes_out = [value & 0x7F]
    value >>= 7
    while value:
        bytes_out.append(0x80 | (value & 0x7F))
        value >>= 7
    return bytes(reversed(bytes_out))


def track_chunk(events: list[bytes]) -> bytes:
    payload = b"".join(events)
    return b"MTrk" + len(payload).to_bytes(4, "big") + payload


def demo_midi_bytes() -> bytes:
    header = b"MThd" + (6).to_bytes(4, "big") + (1).to_bytes(2, "big") + (2).to_bytes(2, "big") + (480).to_bytes(2, "big")
    conductor = track_chunk([
        vlq(0) + b"\xff\x03\x09Conductor",
        vlq(0) + b"\xff\x51\x03\x07\xa1\x20",
        vlq(0) + b"\xff\x58\x04\x04\x02\x18\x08",
        vlq(0) + b"\xff\x2f\x00",
    ])
    lead = track_chunk([
        vlq(0) + b"\xff\x03\x04Lead",
        vlq(0) + bytes([0x90, 60, 100]),
        vlq(480) + bytes([60, 0]),
        vlq(0) + bytes([0x90, 64, 96]),
        vlq(240) + bytes([0x80, 64, 64]),
        vlq(0) + b"\xff\x2f\x00",
    ])
    return header + conductor + lead


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("midi", nargs="?", help="Standard MIDI File to import")
    parser.add_argument("--output", default="")
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--project", default="", help="project graph to validate")
    parser.add_argument("--demo-smoke", action="store_true", help="import an embedded tiny SMF fixture")
    args = parser.parse_args()

    try:
        if args.validate:
            if not (args.project or args.output):
                raise ValueError("--validate requires --project or --output")
            project = load_json(Path(args.project or args.output))
            source_bytes = None
            source_path = as_dict(project.get("midiImport")).get("sourcePath")
            if isinstance(source_path, str) and source_path and Path(source_path).is_file():
                source_bytes = Path(source_path).read_bytes()
            issues = validate_imported_project(project, source_bytes)
        else:
            if args.demo_smoke:
                source_path = Path("demo-midi-import.mid")
                midi_bytes = demo_midi_bytes()
            else:
                if not args.midi:
                    raise ValueError("midi path is required unless --demo-smoke is provided")
                source_path = Path(args.midi)
                midi_bytes = source_path.read_bytes()
            project = build_project_from_midi(midi_bytes, source_path)
            issues = validate_imported_project(project, midi_bytes)
            if not issues and args.output:
                write_json(Path(args.output), project)
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: {error}")
        return 1

    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1
    if not args.validate and not args.output:
        print(json.dumps(project, indent=2, sort_keys=True))
    else:
        print("musicgraph MIDI import project is valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
