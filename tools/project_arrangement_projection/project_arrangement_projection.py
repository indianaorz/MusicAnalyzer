#!/usr/bin/env python3
"""Project a validated MusicGraph project graph into a sequencer arrangement view."""

from __future__ import annotations

import argparse
import copy
import hashlib
import importlib.util
import json
from pathlib import Path
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[2]
VALIDATOR_PATH = REPO_ROOT / "tools" / "validate_project_graph" / "validate_project_graph.py"


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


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


def stable_digest(value: dict[str, Any]) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha1(encoded).hexdigest()


def item_by_id(items: object) -> dict[str, dict[str, Any]]:
    return {
        str(item.get("id")): item
        for item in as_list(items)
        if isinstance(item, dict) and isinstance(item.get("id"), str)
    }


def ordered_section_ids(project: dict[str, Any]) -> list[tuple[str, int, list[int]]]:
    root = as_dict(as_dict(project.get("songStructure")).get("rootNode"))
    root_id = root.get("id")
    ordered: list[tuple[str, int, list[int]]] = []
    for edge in as_list(project.get("relationships")):
        if not isinstance(edge, dict):
            continue
        if (
            edge.get("type") == "contains"
            and edge.get("sourceKind") == "complete_song"
            and edge.get("sourceId") == root_id
            and edge.get("targetKind") == "section"
            and isinstance(edge.get("targetId"), str)
        ):
            order_index = edge.get("orderIndex")
            order_path = edge.get("orderPath")
            ordered.append((
                edge["targetId"],
                order_index if isinstance(order_index, int) else 0,
                order_path if isinstance(order_path, list) else [],
            ))
    ordered.sort(key=lambda item: (item[2], item[1], item[0]))
    return ordered


def lane_key_for_track(track: dict[str, Any]) -> tuple[str, str]:
    return (str(track.get("role", "")), str(track.get("instrumentSlotId", "")))


def lane_id_for_key(role: str, instrument_slot_id: str) -> str:
    token = "-".join(part for part in (role, instrument_slot_id.replace(":", "-")) if part)
    return "arr-lane:" + (token or "unassigned")


def notes_for_clip(
    clip: dict[str, Any],
    section_loop_start: float,
    section_loop_end: float,
    arrangement_start: float,
) -> list[dict[str, Any]]:
    notes: list[dict[str, Any]] = []
    for note in as_list(clip.get("notes")):
        if not isinstance(note, dict):
            continue
        start = float(note.get("startBeat", 0.0))
        duration = float(note.get("durationBeats", 0.0))
        end = start + duration
        local_start = start - section_loop_start if start >= section_loop_start and end <= section_loop_end else start
        local_end = local_start + duration
        arrangement_note_start = arrangement_start + local_start
        notes.append(
            {
                "id": f"arr-note:{note.get('id', '')}",
                "sourceGraphNoteId": note.get("id", ""),
                "pitch": note.get("pitch", 0),
                "velocity": note.get("velocity", 0),
                "sourceStartBeat": start,
                "sourceEndBeat": end,
                "localStartBeat": local_start,
                "localEndBeat": local_end,
                "arrangementStartBeat": arrangement_note_start,
                "arrangementEndBeat": arrangement_note_start + duration,
                "startBeat": arrangement_note_start,
                "durationBeats": duration,
                "endBeat": arrangement_note_start + duration,
                "source": note.get("source", ""),
                "provenanceIds": as_list(note.get("provenanceIds")),
                "rawPerformanceEventIds": as_list(note.get("rawPerformanceEventIds")),
            }
        )
    notes.sort(key=lambda item: (
        item["startBeat"],
        item["pitch"],
        str(item["sourceGraphNoteId"]),
    ))
    return notes


def midi_events_for_clip(
    lane_id: str,
    section_id: str,
    track_id: str,
    clip_id: str,
    notes: list[dict[str, Any]],
) -> list[dict[str, Any]]:
    events: list[dict[str, Any]] = []
    for note in notes:
        note_id = str(note.get("sourceGraphNoteId", ""))
        base_event = {
            "laneId": lane_id,
            "sectionId": section_id,
            "sourceGraphTrackId": track_id,
            "sourceGraphClipId": clip_id,
            "sourceGraphNoteId": note_id,
            "pitch": note.get("pitch", 0),
        }
        events.append(
            {
                **base_event,
                "id": f"arr-midi:{note_id}:on",
                "type": "note_on",
                "arrangementBeat": note.get("arrangementStartBeat", 0.0),
                "velocity": note.get("velocity", 0),
            }
        )
        events.append(
            {
                **base_event,
                "id": f"arr-midi:{note_id}:off",
                "type": "note_off",
                "arrangementBeat": note.get("arrangementEndBeat", 0.0),
                "velocity": 0,
            }
        )
    events.sort(key=lambda item: (
        number_value(item.get("arrangementBeat")),
        0 if item.get("type") == "note_off" else 1,
        int(item.get("pitch", 0) or 0),
        str(item.get("sourceGraphNoteId", "")),
    ))
    return events


def timing_event_sort_key(event: dict[str, Any]) -> tuple[float, int, str]:
    type_order = {"tempo": 0, "time_signature": 1, "key": 2}
    return (
        number_value(event.get("arrangementBeat")),
        type_order.get(str(event.get("type", "")), 99),
        str(event.get("id", "")),
    )


def build_timing_events(timing: dict[str, list]) -> list[dict[str, Any]]:
    events: list[dict[str, Any]] = []
    for index, tempo in enumerate(as_list(timing.get("tempoMap"))):
        if not isinstance(tempo, dict):
            continue
        beat = number_value(tempo.get("beat"))
        events.append(
            {
                "id": f"arr-timing:tempo:{index}",
                "type": "tempo",
                "arrangementBeat": beat,
                "bpm": number_value(tempo.get("bpm")),
            }
        )
    for index, signature in enumerate(as_list(timing.get("timeSignatureMap"))):
        if not isinstance(signature, dict):
            continue
        beat = number_value(signature.get("beat"))
        events.append(
            {
                "id": f"arr-timing:time-signature:{index}",
                "type": "time_signature",
                "arrangementBeat": beat,
                "numerator": int(number_value(signature.get("numerator"))),
                "denominator": int(number_value(signature.get("denominator"))),
            }
        )
    for index, key in enumerate(as_list(timing.get("keyMap"))):
        if not isinstance(key, dict):
            continue
        beat = number_value(key.get("beat"))
        events.append(
            {
                "id": f"arr-timing:key:{index}",
                "type": "key",
                "arrangementBeat": beat,
                "root": key.get("root", ""),
                "mode": key.get("mode", ""),
            }
        )
    events.sort(key=timing_event_sort_key)
    return events


def build_arrangement_markers(sections: list[dict[str, Any]]) -> list[dict[str, Any]]:
    markers: list[dict[str, Any]] = []
    for section in sections:
        source_section_id = str(section.get("sourceGraphSectionId", ""))
        markers.append(
            {
                "id": f"arr-marker:{source_section_id}",
                "type": "section",
                "sourceGraphSectionId": source_section_id,
                "name": section.get("name", ""),
                "purpose": section.get("purpose", ""),
                "loopPolicy": section.get("loopPolicy", "loop"),
                "orderIndex": section.get("orderIndex", 0),
                "orderPath": as_list(section.get("orderPath")),
                "arrangementStartBeat": section.get("arrangementStartBeat", 0.0),
                "arrangementEndBeat": section.get("arrangementEndBeat", 0.0),
                "durationBeats": section.get("durationBeats", 0.0),
            }
        )
    markers.sort(key=lambda item: (
        number_value(item.get("arrangementStartBeat")),
        as_list(item.get("orderPath")),
        str(item.get("sourceGraphSectionId", "")),
    ))
    return markers


def build_projection(project: dict[str, Any]) -> dict[str, Any]:
    validator = load_module("validate_project_graph", VALIDATOR_PATH)
    issues = validator.validate_project(project)
    if issues:
        raise ValueError("source project graph is invalid: " + issues[0])

    sections = item_by_id(project.get("sections"))
    tracks_by_section: dict[str, list[dict[str, Any]]] = {}
    for track in as_list(project.get("instrumentRoleTracks")):
        if not isinstance(track, dict):
            continue
        tracks_by_section.setdefault(str(track.get("sectionId", "")), []).append(track)

    clips_by_track: dict[str, list[dict[str, Any]]] = {}
    for clip in as_list(project.get("clips")):
        if not isinstance(clip, dict):
            continue
        clips_by_track.setdefault(str(clip.get("trackId", "")), []).append(clip)

    arrangement_sections: list[dict[str, Any]] = []
    lanes_by_key: dict[tuple[str, str], dict[str, Any]] = {}
    note_count = 0
    clip_count = 0
    track_count = 0
    arrangement_cursor = 0.0
    for section_id, order_index, order_path in ordered_section_ids(project):
        section = sections.get(section_id, {})
        loop = as_dict(section.get("loop"))
        loop_start = float(loop.get("startBeat", 0.0) or 0.0)
        loop_end = float(loop.get("endBeat", 0.0) or 0.0)
        loop_duration = max(0.0, loop_end - loop_start)
        arrangement_start = arrangement_cursor
        arrangement_end = arrangement_start + loop_duration
        section_tracks: list[dict[str, Any]] = []
        for track in sorted(tracks_by_section.get(section_id, []), key=lambda item: (str(item.get("role", "")), str(item.get("id", "")))):
            track_count += 1
            track_clips: list[dict[str, Any]] = []
            for clip in sorted(clips_by_track.get(str(track.get("id", "")), []), key=lambda item: str(item.get("id", ""))):
                notes = notes_for_clip(clip, loop_start, loop_end, arrangement_start)
                note_count += len(notes)
                clip_count += 1
                arrangement_clip = {
                    "id": f"arr-clip:{clip.get('id', '')}",
                    "sourceGraphClipId": clip.get("id", ""),
                    "sourceGraphTrackId": track.get("id", ""),
                    "sectionId": section_id,
                    "trackId": track.get("id", ""),
                    "arrangementStartBeat": arrangement_start,
                    "arrangementEndBeat": arrangement_end,
                    "noteEvents": notes,
                    "noteCount": len(notes),
                }
                track_clips.append(
                    arrangement_clip
                )
                role, instrument_slot_id = lane_key_for_track(track)
                lane_id = lane_id_for_key(role, instrument_slot_id)
                lane = lanes_by_key.setdefault(
                    (role, instrument_slot_id),
                    {
                        "id": lane_id,
                        "role": role,
                        "instrumentSlotId": instrument_slot_id,
                        "sourceGraphTrackIds": [],
                        "clips": [],
                        "midiEvents": [],
                        "clipCount": 0,
                        "noteCount": 0,
                        "midiEventCount": 0,
                    },
                )
                if track.get("id", "") not in lane["sourceGraphTrackIds"]:
                    lane["sourceGraphTrackIds"].append(track.get("id", ""))
                lane["clips"].append(
                    {
                        "id": arrangement_clip["id"],
                        "sourceGraphClipId": arrangement_clip["sourceGraphClipId"],
                        "sourceGraphTrackId": arrangement_clip["sourceGraphTrackId"],
                        "sectionId": arrangement_clip["sectionId"],
                        "arrangementStartBeat": arrangement_clip["arrangementStartBeat"],
                        "arrangementEndBeat": arrangement_clip["arrangementEndBeat"],
                        "noteCount": arrangement_clip["noteCount"],
                    }
                )
                lane["clipCount"] += 1
                lane["noteCount"] += len(notes)
                midi_events = midi_events_for_clip(
                    lane_id,
                    section_id,
                    str(track.get("id", "")),
                    str(clip.get("id", "")),
                    notes,
                )
                lane["midiEvents"].extend(midi_events)
                lane["midiEventCount"] += len(midi_events)
            section_tracks.append(
                {
                    "id": f"arr-track:{track.get('id', '')}",
                    "sourceGraphTrackId": track.get("id", ""),
                    "sectionId": section_id,
                    "role": track.get("role", ""),
                    "instrumentSlotId": track.get("instrumentSlotId", ""),
                    "arrangementStartBeat": arrangement_start,
                    "arrangementEndBeat": arrangement_end,
                    "clips": track_clips,
                    "clipCount": len(track_clips),
                    "noteCount": sum(clip["noteCount"] for clip in track_clips),
                }
            )
        arrangement_sections.append(
            {
                "id": f"arr-section:{section_id}",
                "sourceGraphSectionId": section_id,
                "name": section.get("name", ""),
                "purpose": section.get("purpose", ""),
                "loopPolicy": section.get("loopPolicy", "loop"),
                "orderIndex": order_index,
                "orderPath": order_path,
                "arrangementStartBeat": arrangement_start,
                "arrangementEndBeat": arrangement_end,
                "durationBeats": loop_duration,
                "loop": {
                    "startBeat": loop_start,
                    "endBeat": loop_end,
                },
                "tracks": section_tracks,
                "trackCount": len(section_tracks),
                "clipCount": sum(track["clipCount"] for track in section_tracks),
                "noteCount": sum(track["noteCount"] for track in section_tracks),
            }
        )
        arrangement_cursor = arrangement_end

    root = as_dict(as_dict(project.get("songStructure")).get("rootNode"))
    lanes = list(lanes_by_key.values())
    for lane in lanes:
        lane["sourceGraphTrackIds"].sort()
        lane["clips"].sort(key=lambda item: (
            item["arrangementStartBeat"],
            str(item["sectionId"]),
            str(item["sourceGraphClipId"]),
        ))
        lane["midiEvents"].sort(key=lambda item: (
            number_value(item.get("arrangementBeat")),
            0 if item.get("type") == "note_off" else 1,
            int(item.get("pitch", 0) or 0),
            str(item.get("sourceGraphNoteId", "")),
        ))
    lanes.sort(key=lambda item: (str(item.get("role", "")), str(item.get("instrumentSlotId", "")), str(item.get("id", ""))))
    timing = {
        "tempoMap": copy.deepcopy(as_list(project.get("tempoMap")) or [{"beat": 0, "bpm": 120}]),
        "timeSignatureMap": copy.deepcopy(as_list(project.get("timeSignatureMap")) or [{"beat": 0, "numerator": 4, "denominator": 4}]),
        "keyMap": copy.deepcopy(as_list(project.get("keyMap")) or [{"beat": 0, "root": "C", "mode": "major"}]),
    }
    timing_events = build_timing_events(timing)
    markers = build_arrangement_markers(arrangement_sections)
    return {
        "schemaVersion": "musicgraph-arrangement-projection/v1",
        "projectId": project.get("projectId", ""),
        "title": project.get("title", ""),
        "sourceGraph": {
            "schemaVersion": project.get("schemaVersion", ""),
            "rootId": root.get("id", ""),
            "canonicalSourceOfTruth": True,
            "digest": stable_digest(project),
        },
        "timing": timing,
        "arrangement": {
            "startBeat": 0.0,
            "endBeat": arrangement_cursor,
            "durationBeats": arrangement_cursor,
        },
        "counts": {
            "sections": len(arrangement_sections),
            "lanes": len(lanes),
            "tracks": track_count,
            "clips": clip_count,
            "noteEvents": note_count,
            "midiEvents": note_count * 2,
            "markers": len(markers),
            "timingEvents": len(timing_events),
        },
        "markers": markers,
        "timingEvents": timing_events,
        "sections": arrangement_sections,
        "lanes": lanes,
    }


def count_project_notes(project: dict[str, Any]) -> int:
    return sum(len(as_list(clip.get("notes"))) for clip in as_list(project.get("clips")) if isinstance(clip, dict))


def number_value(value: object, default: float = 0.0) -> float:
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return float(value)
    return default


def validate_projection(projection: dict[str, Any], project: dict[str, Any] | None = None) -> list[str]:
    issues: list[str] = []
    if projection.get("schemaVersion") != "musicgraph-arrangement-projection/v1":
        issues.append("schemaVersion must be musicgraph-arrangement-projection/v1")
    if not as_dict(projection.get("sourceGraph")).get("canonicalSourceOfTruth"):
        issues.append("sourceGraph.canonicalSourceOfTruth must be true")

    sections = [section for section in as_list(projection.get("sections")) if isinstance(section, dict)]
    lanes = [lane for lane in as_list(projection.get("lanes")) if isinstance(lane, dict)]
    markers = [marker for marker in as_list(projection.get("markers")) if isinstance(marker, dict)]
    timing_events = [event for event in as_list(projection.get("timingEvents")) if isinstance(event, dict)]
    tracks = [
        track
        for section in sections
        for track in as_list(section.get("tracks"))
        if isinstance(track, dict)
    ]
    clips = [
        clip
        for track in tracks
        for clip in as_list(track.get("clips"))
        if isinstance(clip, dict)
    ]
    notes = [
        note
        for clip in clips
        for note in as_list(clip.get("noteEvents"))
        if isinstance(note, dict)
    ]

    counts = as_dict(projection.get("counts"))
    expected_counts = {
        "sections": len(sections),
        "lanes": len(lanes),
        "tracks": len(tracks),
        "clips": len(clips),
        "noteEvents": len(notes),
        "midiEvents": len(notes) * 2,
        "markers": len(markers),
        "timingEvents": len(timing_events),
    }
    for key, expected in expected_counts.items():
        if counts.get(key) != expected:
            issues.append(f"counts.{key} must equal projected {key} ({expected})")

    section_orders = [section.get("orderPath") for section in sections]
    if section_orders != sorted(section_orders):
        issues.append("sections must be sorted by source graph orderPath")

    sections_by_id = {str(section.get("sourceGraphSectionId", "")): section for section in sections}
    marker_order = [
        (
            number_value(marker.get("arrangementStartBeat")),
            as_list(marker.get("orderPath")),
            str(marker.get("sourceGraphSectionId", "")),
        )
        for marker in markers
    ]
    if marker_order != sorted(marker_order):
        issues.append("markers must be sorted by arrangement start")
    if len(markers) != len(sections):
        issues.append("markers length must equal projected section count")
    marker_section_ids: set[str] = set()
    for marker in markers:
        if marker.get("type") != "section":
            issues.append(f"marker type must be section: {marker.get('id')}")
        section_id = str(marker.get("sourceGraphSectionId", ""))
        if section_id in marker_section_ids:
            issues.append(f"duplicate marker sourceGraphSectionId: {section_id}")
        marker_section_ids.add(section_id)
        section = sections_by_id.get(section_id)
        if section is None:
            issues.append(f"marker references missing projected section: {section_id}")
            continue
        for key in ("arrangementStartBeat", "arrangementEndBeat", "durationBeats"):
            if abs(number_value(marker.get(key)) - number_value(section.get(key))) > 1e-6:
                issues.append(f"marker {key} must match projected section: {section_id}")
        if marker.get("purpose") != section.get("purpose"):
            issues.append(f"marker purpose must match projected section: {section_id}")
        if marker.get("loopPolicy") != section.get("loopPolicy"):
            issues.append(f"marker loopPolicy must match projected section: {section_id}")

    if timing_events != sorted(timing_events, key=timing_event_sort_key):
        issues.append("timingEvents must be sorted by arrangement beat")
    expected_timing_events = build_timing_events(as_dict(projection.get("timing")))
    if timing_events != expected_timing_events:
        issues.append("timingEvents must match projection timing maps")
    for event in timing_events:
        event_type = event.get("type")
        if event_type not in {"tempo", "time_signature", "key"}:
            issues.append(f"timing event type is invalid: {event.get('id')}")
        if number_value(event.get("arrangementBeat"), -1.0) < 0.0:
            issues.append(f"timing event arrangementBeat must be non-negative: {event.get('id')}")
        if event_type == "tempo" and number_value(event.get("bpm")) <= 0.0:
            issues.append(f"tempo timing event bpm must be positive: {event.get('id')}")
        if event_type == "time_signature":
            if int(number_value(event.get("numerator"))) <= 0:
                issues.append(f"time-signature timing event numerator must be positive: {event.get('id')}")
            if int(number_value(event.get("denominator"))) <= 0:
                issues.append(f"time-signature timing event denominator must be positive: {event.get('id')}")
        if event_type == "key":
            if not isinstance(event.get("root"), str) or not event.get("root"):
                issues.append(f"key timing event root is required: {event.get('id')}")
            if not isinstance(event.get("mode"), str) or not event.get("mode"):
                issues.append(f"key timing event mode is required: {event.get('id')}")

    lane_clip_count = 0
    lane_note_count = 0
    lane_midi_event_count = 0
    lane_clip_ids: set[str] = set()
    notes_by_id = {str(note.get("sourceGraphNoteId", "")): note for note in notes}
    projected_note_ids = set(notes_by_id)
    projected_clip_ids = {str(clip.get("sourceGraphClipId", "")) for clip in clips}
    projected_track_ids = {str(track.get("sourceGraphTrackId", "")) for track in tracks}
    for lane in lanes:
        lane_clips = [clip for clip in as_list(lane.get("clips")) if isinstance(clip, dict)]
        lane_events = [event for event in as_list(lane.get("midiEvents")) if isinstance(event, dict)]
        lane_clip_count += len(lane_clips)
        lane_note_count += sum(int(clip.get("noteCount", 0) or 0) for clip in lane_clips)
        lane_midi_event_count += len(lane_events)
        if lane.get("clipCount") != len(lane_clips):
            issues.append(f"lane clipCount must equal clips length: {lane.get('id')}")
        if lane.get("noteCount") != sum(int(clip.get("noteCount", 0) or 0) for clip in lane_clips):
            issues.append(f"lane noteCount must equal clip note totals: {lane.get('id')}")
        if lane.get("midiEventCount") != len(lane_events):
            issues.append(f"lane midiEventCount must equal midiEvents length: {lane.get('id')}")
        if len(lane_events) != int(lane.get("noteCount", 0) or 0) * 2:
            issues.append(f"lane midiEvents must contain note_on/note_off pairs for each note: {lane.get('id')}")
        for lane_clip in lane_clips:
            clip_id = str(lane_clip.get("sourceGraphClipId", ""))
            if clip_id in lane_clip_ids:
                issues.append(f"lane clips must be unique by source graph clip: {clip_id}")
            lane_clip_ids.add(clip_id)
        event_order = [
            (
                number_value(event.get("arrangementBeat")),
                0 if event.get("type") == "note_off" else 1,
                int(event.get("pitch", 0) or 0),
                str(event.get("sourceGraphNoteId", "")),
            )
            for event in lane_events
        ]
        if event_order != sorted(event_order):
            issues.append(f"lane midiEvents must be sorted by arrangement beat: {lane.get('id')}")
        lane_id = str(lane.get("id", ""))
        events_by_note: dict[str, list[dict[str, Any]]] = {}
        for event in lane_events:
            event_type = event.get("type")
            note_id = str(event.get("sourceGraphNoteId", ""))
            if event.get("laneId") != lane_id:
                issues.append(f"midi event laneId must match containing lane: {event.get('id')}")
            if event_type not in {"note_on", "note_off"}:
                issues.append(f"midi event type must be note_on or note_off: {event.get('id')}")
            if str(event.get("sourceGraphTrackId", "")) not in projected_track_ids:
                issues.append(f"midi event references missing projected track: {event.get('id')}")
            if str(event.get("sourceGraphClipId", "")) not in projected_clip_ids:
                issues.append(f"midi event references missing projected clip: {event.get('id')}")
            if note_id not in projected_note_ids:
                issues.append(f"midi event references missing projected note: {event.get('id')}")
            event_velocity = int(number_value(event.get("velocity"), -1))
            if event_type == "note_on" and event_velocity <= 0:
                issues.append(f"note_on midi event velocity must be positive: {event.get('id')}")
            if event_type == "note_off" and event_velocity != 0:
                issues.append(f"note_off midi event velocity must be zero: {event.get('id')}")
            source_note = notes_by_id.get(note_id)
            if source_note is not None:
                expected_beat = source_note.get("arrangementStartBeat") if event_type == "note_on" else source_note.get("arrangementEndBeat")
                if abs(number_value(event.get("arrangementBeat")) - number_value(expected_beat)) > 1e-6:
                    issues.append(f"midi event arrangementBeat must match source note boundary: {event.get('id')}")
            events_by_note.setdefault(note_id, []).append(event)
        for note_id, note_events in events_by_note.items():
            type_counts = {event.get("type"): 0 for event in note_events}
            for event in note_events:
                type_counts[event.get("type")] = type_counts.get(event.get("type"), 0) + 1
            if type_counts.get("note_on", 0) != 1 or type_counts.get("note_off", 0) != 1:
                issues.append(f"midi events must contain exactly one note_on and note_off for note: {note_id}")
    if lane_clip_count != len(clips):
        issues.append("lane clip total must equal projected clip count")
    if lane_note_count != len(notes):
        issues.append("lane note total must equal projected note count")
    if lane_midi_event_count != len(notes) * 2:
        issues.append("lane midi event total must equal twice projected note count")

    expected_section_start = 0.0
    for section in sections:
        loop = as_dict(section.get("loop"))
        loop_start = number_value(loop.get("startBeat"))
        loop_end = number_value(loop.get("endBeat"))
        section_start = number_value(section.get("arrangementStartBeat"))
        section_end = number_value(section.get("arrangementEndBeat"))
        section_duration = number_value(section.get("durationBeats"))
        if abs(section_start - expected_section_start) > 1e-6:
            issues.append(f"section arrangementStartBeat must be contiguous: {section.get('sourceGraphSectionId')}")
        if abs(section_end - (section_start + section_duration)) > 1e-6:
            issues.append(f"section arrangementEndBeat must equal start plus duration: {section.get('sourceGraphSectionId')}")
        if abs(section_duration - (loop_end - loop_start)) > 1e-6:
            issues.append(f"section durationBeats must match loop length: {section.get('sourceGraphSectionId')}")
        expected_section_start = section_end
        if loop_end <= loop_start:
            issues.append(f"section has invalid loop range: {section.get('sourceGraphSectionId')}")
        for track in as_list(section.get("tracks")):
            if not isinstance(track, dict):
                continue
            if track.get("sectionId") != section.get("sourceGraphSectionId"):
                issues.append(f"track sectionId does not match section: {track.get('sourceGraphTrackId')}")
            if abs(number_value(track.get("arrangementStartBeat")) - section_start) > 1e-6:
                issues.append(f"track arrangementStartBeat must match section: {track.get('sourceGraphTrackId')}")
            if abs(number_value(track.get("arrangementEndBeat")) - section_end) > 1e-6:
                issues.append(f"track arrangementEndBeat must match section: {track.get('sourceGraphTrackId')}")
            for clip in as_list(track.get("clips")):
                if not isinstance(clip, dict):
                    continue
                if clip.get("trackId") != track.get("sourceGraphTrackId"):
                    issues.append(f"clip trackId does not match track: {clip.get('sourceGraphClipId')}")
                if abs(number_value(clip.get("arrangementStartBeat")) - section_start) > 1e-6:
                    issues.append(f"clip arrangementStartBeat must match section: {clip.get('sourceGraphClipId')}")
                if abs(number_value(clip.get("arrangementEndBeat")) - section_end) > 1e-6:
                    issues.append(f"clip arrangementEndBeat must match section: {clip.get('sourceGraphClipId')}")
                for note in as_list(clip.get("noteEvents")):
                    if not isinstance(note, dict):
                        continue
                    if int(note.get("pitch", -1)) < 0 or int(note.get("pitch", -1)) > 127:
                        issues.append(f"note pitch is outside MIDI range: {note.get('sourceGraphNoteId')}")
                    if int(note.get("velocity", 0)) < 1 or int(note.get("velocity", 0)) > 127:
                        issues.append(f"note velocity is outside MIDI range: {note.get('sourceGraphNoteId')}")
                    duration = number_value(note.get("durationBeats"))
                    local_start = number_value(note.get("localStartBeat"))
                    arrangement_start = number_value(note.get("arrangementStartBeat"))
                    arrangement_end = number_value(note.get("arrangementEndBeat"))
                    if duration <= 0:
                        issues.append(f"note duration must be positive: {note.get('sourceGraphNoteId')}")
                    if abs(number_value(note.get("localEndBeat")) - (local_start + duration)) > 1e-6:
                        issues.append(f"note localEndBeat must equal local start plus duration: {note.get('sourceGraphNoteId')}")
                    if abs(arrangement_start - (section_start + local_start)) > 1e-6:
                        issues.append(f"note arrangementStartBeat must equal section start plus local start: {note.get('sourceGraphNoteId')}")
                    if abs(arrangement_end - (arrangement_start + duration)) > 1e-6:
                        issues.append(f"note arrangementEndBeat must equal arrangement start plus duration: {note.get('sourceGraphNoteId')}")
                    if arrangement_start < section_start - 1e-6 or arrangement_end > section_end + 1e-6:
                        issues.append(f"note arrangement range must stay inside section: {note.get('sourceGraphNoteId')}")

    arrangement = as_dict(projection.get("arrangement"))
    if abs(number_value(arrangement.get("startBeat")) - 0.0) > 1e-6:
        issues.append("arrangement.startBeat must be 0")
    if abs(number_value(arrangement.get("endBeat")) - expected_section_start) > 1e-6:
        issues.append("arrangement.endBeat must equal final section end")
    if abs(number_value(arrangement.get("durationBeats")) - expected_section_start) > 1e-6:
        issues.append("arrangement.durationBeats must equal final section end")

    if project is not None:
        if projection.get("projectId") != project.get("projectId"):
            issues.append("projectId must match source project graph")
        if as_dict(projection.get("sourceGraph")).get("digest") != stable_digest(project):
            issues.append("sourceGraph.digest must match source project graph")
        if counts.get("sections") != len(as_list(project.get("sections"))):
            issues.append("counts.sections must match source project graph")
        if counts.get("tracks") != len(as_list(project.get("instrumentRoleTracks"))):
            issues.append("counts.tracks must match source project graph")
        if counts.get("clips") != len(as_list(project.get("clips"))):
            issues.append("counts.clips must match source project graph")
        if counts.get("noteEvents") != count_project_notes(project):
            issues.append("counts.noteEvents must match source project graph")
        if counts.get("midiEvents") != count_project_notes(project) * 2:
            issues.append("counts.midiEvents must match source project graph note event pairs")

        expected_timing = {
            "tempoMap": as_list(project.get("tempoMap")) or [{"beat": 0, "bpm": 120}],
            "timeSignatureMap": as_list(project.get("timeSignatureMap")) or [{"beat": 0, "numerator": 4, "denominator": 4}],
            "keyMap": as_list(project.get("keyMap")) or [{"beat": 0, "root": "C", "mode": "major"}],
        }
        if as_dict(projection.get("timing")) != expected_timing:
            issues.append("timing maps must match source project graph")

        project_sections = {str(section.get("id")) for section in as_list(project.get("sections")) if isinstance(section, dict)}
        project_tracks = {str(track.get("id")) for track in as_list(project.get("instrumentRoleTracks")) if isinstance(track, dict)}
        project_clips = {str(clip.get("id")) for clip in as_list(project.get("clips")) if isinstance(clip, dict)}
        project_notes = {
            str(note.get("id"))
            for clip in as_list(project.get("clips"))
            if isinstance(clip, dict)
            for note in as_list(clip.get("notes"))
            if isinstance(note, dict)
        }
        for section in sections:
            if section.get("sourceGraphSectionId") not in project_sections:
                issues.append(f"section references missing source graph section: {section.get('sourceGraphSectionId')}")
        for track in tracks:
            if track.get("sourceGraphTrackId") not in project_tracks:
                issues.append(f"track references missing source graph track: {track.get('sourceGraphTrackId')}")
        for clip in clips:
            if clip.get("sourceGraphClipId") not in project_clips:
                issues.append(f"clip references missing source graph clip: {clip.get('sourceGraphClipId')}")
        for lane in lanes:
            for track_id in as_list(lane.get("sourceGraphTrackIds")):
                if track_id not in project_tracks:
                    issues.append(f"lane references missing source graph track: {track_id}")
            for lane_clip in as_list(lane.get("clips")):
                if isinstance(lane_clip, dict) and lane_clip.get("sourceGraphClipId") not in project_clips:
                    issues.append(f"lane references missing source graph clip: {lane_clip.get('sourceGraphClipId')}")
        for note in notes:
            if note.get("sourceGraphNoteId") not in project_notes:
                issues.append(f"note references missing source graph note: {note.get('sourceGraphNoteId')}")

    return issues


def resolve_manifest_path(manifest_path: Path, output_path: object) -> Path | None:
    if not isinstance(output_path, str) or not output_path:
        return None
    path = Path(output_path)
    if not path.is_absolute():
        path = manifest_path.parent / path
    return path


def write_json(path: Path, value: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def build_corpus_projection_manifest(
    migration_manifest: dict[str, Any],
    migration_manifest_path: Path,
    output_dir: Path | None = None,
) -> dict[str, Any]:
    songs = [song for song in as_list(migration_manifest.get("songs")) if isinstance(song, dict)]
    manifest_songs: list[dict[str, Any]] = []
    aggregate_counts = {
        "sections": 0,
        "lanes": 0,
        "tracks": 0,
        "clips": 0,
        "noteEvents": 0,
        "midiEvents": 0,
        "markers": 0,
        "timingEvents": 0,
    }

    for song in songs:
        song_id = str(song.get("songId", ""))
        issues: list[str] = []
        projection: dict[str, Any] | None = None
        project_path = resolve_manifest_path(migration_manifest_path, song.get("outputPath"))
        output_path: Path | None = None
        if project_path is None:
            issues.append("outputPath is required")
        else:
            try:
                project = load_json(project_path)
                projection = build_projection(project)
                issues.extend(validate_projection(projection, project))
            except (OSError, ValueError, json.JSONDecodeError) as error:
                issues.append(str(error))

        if projection is not None and output_dir is not None:
            output_path = output_dir / f"{song_id}.arrangement-projection.json"
            write_json(output_path, projection)

        counts = as_dict(projection.get("counts")) if projection is not None else {}
        if not issues:
            for key in aggregate_counts:
                aggregate_counts[key] += int(counts.get(key, 0) or 0)

        manifest_songs.append(
            {
                "songId": song_id,
                "projectId": projection.get("projectId", "") if projection is not None else "",
                "valid": not issues,
                "issues": issues,
                "sourceProjectPath": str(project_path) if project_path is not None else "",
                "outputPath": str(output_path) if output_path is not None else None,
                "sourceGraphDigest": as_dict(projection.get("sourceGraph")).get("digest", "") if projection is not None else "",
                "counts": {
                    "sections": int(counts.get("sections", 0) or 0),
                    "lanes": int(counts.get("lanes", 0) or 0),
                    "tracks": int(counts.get("tracks", 0) or 0),
                    "clips": int(counts.get("clips", 0) or 0),
                    "noteEvents": int(counts.get("noteEvents", 0) or 0),
                    "midiEvents": int(counts.get("midiEvents", 0) or 0),
                    "markers": int(counts.get("markers", 0) or 0),
                    "timingEvents": int(counts.get("timingEvents", 0) or 0),
                },
            }
        )

    return {
        "schemaVersion": "musicgraph-arrangement-projection-corpus/v1",
        "sourceMigrationManifest": str(migration_manifest_path),
        "songCount": len(manifest_songs),
        "validProjectionCount": sum(1 for song in manifest_songs if song["valid"]),
        "invalidProjectionCount": sum(1 for song in manifest_songs if not song["valid"]),
        "aggregateCounts": aggregate_counts,
        "songs": manifest_songs,
    }


def validate_corpus_projection_manifest(
    projection_manifest: dict[str, Any],
    projection_manifest_path: Path | None = None,
    verify_output_projections: bool = False,
) -> list[str]:
    issues: list[str] = []
    if projection_manifest.get("schemaVersion") != "musicgraph-arrangement-projection-corpus/v1":
        issues.append("schemaVersion must be musicgraph-arrangement-projection-corpus/v1")

    songs = [song for song in as_list(projection_manifest.get("songs")) if isinstance(song, dict)]
    if projection_manifest.get("songCount") != len(songs):
        issues.append("songCount must equal songs length")
    if projection_manifest.get("validProjectionCount") != sum(1 for song in songs if song.get("valid") is True):
        issues.append("validProjectionCount must equal valid song entries")
    if projection_manifest.get("invalidProjectionCount") != sum(1 for song in songs if song.get("valid") is not True):
        issues.append("invalidProjectionCount must equal invalid song entries")

    aggregate_counts = {"sections": 0, "lanes": 0, "tracks": 0, "clips": 0, "noteEvents": 0, "midiEvents": 0, "markers": 0, "timingEvents": 0}
    seen_song_ids: set[str] = set()
    for index, song in enumerate(songs):
        prefix = f"songs[{index}]"
        song_id = song.get("songId")
        if not isinstance(song_id, str) or not song_id:
            issues.append(f"{prefix}.songId is required")
        elif song_id in seen_song_ids:
            issues.append(f"duplicate songId: {song_id}")
        else:
            seen_song_ids.add(song_id)

        valid = song.get("valid")
        song_issues = as_list(song.get("issues"))
        if not isinstance(valid, bool):
            issues.append(f"{prefix}.valid must be boolean")
        elif valid == bool(song_issues):
            issues.append(f"{prefix}.valid must be false when issues are present")

        counts = as_dict(song.get("counts"))
        for key in aggregate_counts:
            value = counts.get(key)
            if isinstance(value, int) and not isinstance(value, bool):
                aggregate_counts[key] += value
            else:
                issues.append(f"{prefix}.counts.{key} must be an integer")

        if verify_output_projections:
            if projection_manifest_path is None:
                issues.append("projection manifest path is required to verify output projections")
                continue
            projection_path = resolve_manifest_path(projection_manifest_path, song.get("outputPath"))
            project_path = resolve_manifest_path(projection_manifest_path, song.get("sourceProjectPath"))
            if projection_path is None:
                issues.append(f"{prefix}.outputPath is required when verifying output projections")
                continue
            if project_path is None:
                issues.append(f"{prefix}.sourceProjectPath is required when verifying output projections")
                continue
            try:
                projection = load_json(projection_path)
                project = load_json(project_path)
            except (OSError, ValueError, json.JSONDecodeError) as error:
                issues.append(f"{prefix}.outputPath could not be verified: {error}")
                continue
            projection_issues = validate_projection(projection, project)
            if projection_issues:
                issues.append(f"{prefix}.outputPath projection is invalid: {projection_issues[0]}")

    actual_aggregate = as_dict(projection_manifest.get("aggregateCounts"))
    for key, expected in aggregate_counts.items():
        if actual_aggregate.get(key) != expected:
            issues.append(f"aggregateCounts.{key} must equal sum of per-song counts")

    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("project", nargs="?")
    parser.add_argument("--output", default="")
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--projection", default="")
    parser.add_argument("--corpus-manifest", default="")
    parser.add_argument("--output-dir", default="")
    parser.add_argument("--output-manifest", default="")
    parser.add_argument("--validate-corpus", action="store_true")
    parser.add_argument("--verify-output-projections", action="store_true")
    args = parser.parse_args()

    try:
        if args.corpus_manifest:
            corpus_manifest_path = Path(args.corpus_manifest)
            if args.validate_corpus:
                manifest = load_json(corpus_manifest_path)
                issues = validate_corpus_projection_manifest(
                    manifest,
                    corpus_manifest_path,
                    args.verify_output_projections,
                )
                if issues:
                    for issue in issues:
                        print(f"error: {issue}")
                    return 1
                print("musicgraph arrangement projection corpus manifest valid")
                return 0

            migration_manifest = load_json(corpus_manifest_path)
            manifest = build_corpus_projection_manifest(
                migration_manifest,
                corpus_manifest_path,
                Path(args.output_dir) if args.output_dir else None,
            )
            if args.output_manifest:
                write_json(Path(args.output_manifest), manifest)
            issues = validate_corpus_projection_manifest(manifest)
            if issues:
                for issue in issues:
                    print(f"error: {issue}")
                return 1
            if not args.output_manifest:
                print(json.dumps(manifest, indent=2, sort_keys=True))
            else:
                print("musicgraph arrangement projection corpus manifest valid")
            return 0

        if not args.project:
            raise ValueError("project path is required unless --corpus-manifest is provided")
        project = load_json(Path(args.project))
        if args.validate:
            if not (args.projection or args.output):
                raise ValueError("--validate requires --projection or --output")
            projection_path = Path(args.projection or args.output)
            projection = load_json(projection_path)
        else:
            projection = build_projection(project)
            if args.output:
                Path(args.output).parent.mkdir(parents=True, exist_ok=True)
                Path(args.output).write_text(json.dumps(projection, indent=2, sort_keys=True) + "\n", encoding="utf-8")

        issues = validate_projection(projection, project)
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: {error}")
        return 1

    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1
    if not args.output and not args.validate:
        print(json.dumps(projection, indent=2, sort_keys=True))
    else:
        print("musicgraph arrangement projection is valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
