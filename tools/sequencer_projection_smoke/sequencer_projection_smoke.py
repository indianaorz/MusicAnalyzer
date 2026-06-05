#!/usr/bin/env python3
"""Validate that an arrangement projection can drive a sequencer edit adapter."""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[2]
PROJECTION_TOOL_PATH = REPO_ROOT / "tools" / "project_arrangement_projection" / "project_arrangement_projection.py"


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


project_arrangement_projection = load_module("project_arrangement_projection", PROJECTION_TOOL_PATH)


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


def stable_digest(value: dict[str, Any]) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha1(encoded).hexdigest()


def number_value(value: object, default: float = 0.0) -> float:
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return float(value)
    return default


def build_smoke_report(projection: dict[str, Any]) -> dict[str, Any]:
    projection_issues = project_arrangement_projection.validate_projection(projection)
    if projection_issues:
        raise ValueError("arrangement projection is invalid: " + projection_issues[0])

    arrangement = as_dict(projection.get("arrangement"))
    markers = [marker for marker in as_list(projection.get("markers")) if isinstance(marker, dict)]
    timing_events = [event for event in as_list(projection.get("timingEvents")) if isinstance(event, dict)]
    lanes = [lane for lane in as_list(projection.get("lanes")) if isinstance(lane, dict)]

    track_creates: list[dict[str, Any]] = []
    clip_creates: list[dict[str, Any]] = []
    midi_event_creates: list[dict[str, Any]] = []
    for lane_index, lane in enumerate(lanes):
        sequencer_track_id = f"seq-track:{lane_index + 1}"
        track_creates.append(
            {
                "id": sequencer_track_id,
                "sourceLaneId": lane.get("id", ""),
                "role": lane.get("role", ""),
                "instrumentSlotId": lane.get("instrumentSlotId", ""),
                "sourceGraphTrackIds": as_list(lane.get("sourceGraphTrackIds")),
                "clipCount": int(number_value(lane.get("clipCount"))),
                "midiEventCount": int(number_value(lane.get("midiEventCount"))),
            }
        )
        for clip_index, clip in enumerate(as_list(lane.get("clips"))):
            if not isinstance(clip, dict):
                continue
            sequencer_clip_id = f"{sequencer_track_id}:clip:{clip_index + 1}"
            clip_creates.append(
                {
                    "id": sequencer_clip_id,
                    "sequencerTrackId": sequencer_track_id,
                    "sourceLaneId": lane.get("id", ""),
                    "sourceGraphClipId": clip.get("sourceGraphClipId", ""),
                    "sourceGraphTrackId": clip.get("sourceGraphTrackId", ""),
                    "sectionId": clip.get("sectionId", ""),
                    "startBeat": clip.get("arrangementStartBeat", 0.0),
                    "endBeat": clip.get("arrangementEndBeat", 0.0),
                    "noteCount": int(number_value(clip.get("noteCount"))),
                }
            )
        for event_index, event in enumerate(as_list(lane.get("midiEvents"))):
            if not isinstance(event, dict):
                continue
            midi_event_creates.append(
                {
                    "id": f"{sequencer_track_id}:midi:{event_index + 1}",
                    "sequencerTrackId": sequencer_track_id,
                    "sourceLaneId": lane.get("id", ""),
                    "sourceGraphTrackId": event.get("sourceGraphTrackId", ""),
                    "sourceGraphClipId": event.get("sourceGraphClipId", ""),
                    "sourceGraphNoteId": event.get("sourceGraphNoteId", ""),
                    "type": event.get("type", ""),
                    "beat": event.get("arrangementBeat", 0.0),
                    "pitch": event.get("pitch", 0),
                    "velocity": event.get("velocity", 0),
                }
            )

    clip_creates.sort(key=lambda item: (number_value(item.get("startBeat")), str(item.get("sourceGraphClipId", ""))))
    midi_event_creates.sort(key=lambda item: (
        number_value(item.get("beat")),
        0 if item.get("type") == "note_off" else 1,
        int(number_value(item.get("pitch"))),
        str(item.get("sourceGraphNoteId", "")),
    ))
    return {
        "schemaVersion": "musicgraph-sequencer-projection-smoke/v1",
        "adapterKind": "dependency-free-sequencer-projection",
        "sourceProjection": {
            "schemaVersion": projection.get("schemaVersion", ""),
            "projectId": projection.get("projectId", ""),
            "digest": stable_digest(projection),
            "sourceGraphDigest": as_dict(projection.get("sourceGraph")).get("digest", ""),
        },
        "edit": {
            "projectId": projection.get("projectId", ""),
            "title": projection.get("title", ""),
            "startBeat": arrangement.get("startBeat", 0.0),
            "endBeat": arrangement.get("endBeat", 0.0),
            "durationBeats": arrangement.get("durationBeats", 0.0),
        },
        "counts": {
            "tracksCreated": len(track_creates),
            "clipsCreated": len(clip_creates),
            "markersCreated": len(markers),
            "timingEventsCreated": len(timing_events),
            "midiEventsCreated": len(midi_event_creates),
            "sourceGraphTracksReferenced": len({
                track_id
                for lane in lanes
                for track_id in as_list(lane.get("sourceGraphTrackIds"))
            }),
        },
        "markerCreates": [
            {
                "id": f"seq-marker:{index + 1}",
                "sourceMarkerId": marker.get("id", ""),
                "sourceGraphSectionId": marker.get("sourceGraphSectionId", ""),
                "name": marker.get("name", ""),
                "purpose": marker.get("purpose", ""),
                "startBeat": marker.get("arrangementStartBeat", 0.0),
                "endBeat": marker.get("arrangementEndBeat", 0.0),
            }
            for index, marker in enumerate(markers)
        ],
        "timingEventCreates": [
            {
                "id": f"seq-timing:{index + 1}",
                "sourceTimingEventId": event.get("id", ""),
                "type": event.get("type", ""),
                "beat": event.get("arrangementBeat", 0.0),
            }
            for index, event in enumerate(timing_events)
        ],
        "trackCreates": track_creates,
        "clipCreates": clip_creates,
        "midiEventCreates": midi_event_creates,
    }


def validate_smoke_report(report: dict[str, Any], projection: dict[str, Any]) -> list[str]:
    issues: list[str] = []
    if report.get("schemaVersion") != "musicgraph-sequencer-projection-smoke/v1":
        issues.append("schemaVersion must be musicgraph-sequencer-projection-smoke/v1")
    projection_issues = project_arrangement_projection.validate_projection(projection)
    if projection_issues:
        issues.append("source projection is invalid: " + projection_issues[0])

    source_projection = as_dict(report.get("sourceProjection"))
    if source_projection.get("digest") != stable_digest(projection):
        issues.append("sourceProjection.digest must match arrangement projection")
    if source_projection.get("projectId") != projection.get("projectId"):
        issues.append("sourceProjection.projectId must match arrangement projection")
    if source_projection.get("sourceGraphDigest") != as_dict(projection.get("sourceGraph")).get("digest"):
        issues.append("sourceProjection.sourceGraphDigest must match arrangement projection")

    lanes = [lane for lane in as_list(projection.get("lanes")) if isinstance(lane, dict)]
    markers = [marker for marker in as_list(projection.get("markers")) if isinstance(marker, dict)]
    timing_events = [event for event in as_list(projection.get("timingEvents")) if isinstance(event, dict)]
    projection_clips = [
        clip
        for lane in lanes
        for clip in as_list(lane.get("clips"))
        if isinstance(clip, dict)
    ]
    projection_midi_events = [
        event
        for lane in lanes
        for event in as_list(lane.get("midiEvents"))
        if isinstance(event, dict)
    ]

    counts = as_dict(report.get("counts"))
    expected_counts = {
        "tracksCreated": len(lanes),
        "clipsCreated": len(projection_clips),
        "markersCreated": len(markers),
        "timingEventsCreated": len(timing_events),
        "midiEventsCreated": len(projection_midi_events),
        "sourceGraphTracksReferenced": len({
            track_id
            for lane in lanes
            for track_id in as_list(lane.get("sourceGraphTrackIds"))
        }),
    }
    for key, expected in expected_counts.items():
        if counts.get(key) != expected:
            issues.append(f"counts.{key} must equal projection-derived count ({expected})")

    if len(as_list(report.get("trackCreates"))) != len(lanes):
        issues.append("trackCreates length must equal projection lane count")
    if len(as_list(report.get("clipCreates"))) != len(projection_clips):
        issues.append("clipCreates length must equal projection lane clip count")
    if len(as_list(report.get("midiEventCreates"))) != len(projection_midi_events):
        issues.append("midiEventCreates length must equal projection lane MIDI event count")
    if len(as_list(report.get("markerCreates"))) != len(markers):
        issues.append("markerCreates length must equal projection marker count")
    if len(as_list(report.get("timingEventCreates"))) != len(timing_events):
        issues.append("timingEventCreates length must equal projection timing event count")

    projection_lane_ids = {str(lane.get("id", "")) for lane in lanes}
    projection_clip_ids = {str(clip.get("sourceGraphClipId", "")) for clip in projection_clips}
    projection_note_ids = {str(event.get("sourceGraphNoteId", "")) for event in projection_midi_events}
    for track_create in as_list(report.get("trackCreates")):
        if isinstance(track_create, dict) and track_create.get("sourceLaneId") not in projection_lane_ids:
            issues.append(f"trackCreate references missing source lane: {track_create.get('id')}")
    for clip_create in as_list(report.get("clipCreates")):
        if not isinstance(clip_create, dict):
            continue
        if clip_create.get("sourceLaneId") not in projection_lane_ids:
            issues.append(f"clipCreate references missing source lane: {clip_create.get('id')}")
        if clip_create.get("sourceGraphClipId") not in projection_clip_ids:
            issues.append(f"clipCreate references missing source graph clip: {clip_create.get('id')}")
        if number_value(clip_create.get("endBeat")) <= number_value(clip_create.get("startBeat")):
            issues.append(f"clipCreate endBeat must be after startBeat: {clip_create.get('id')}")
    for event_create in as_list(report.get("midiEventCreates")):
        if not isinstance(event_create, dict):
            continue
        if event_create.get("sourceLaneId") not in projection_lane_ids:
            issues.append(f"midiEventCreate references missing source lane: {event_create.get('id')}")
        if event_create.get("sourceGraphClipId") not in projection_clip_ids:
            issues.append(f"midiEventCreate references missing source graph clip: {event_create.get('id')}")
        if event_create.get("sourceGraphNoteId") not in projection_note_ids:
            issues.append(f"midiEventCreate references missing source graph note: {event_create.get('id')}")
        if event_create.get("type") not in {"note_on", "note_off"}:
            issues.append(f"midiEventCreate type must be note_on or note_off: {event_create.get('id')}")

    return issues


def resolve_manifest_path(manifest_path: Path, output_path: object) -> Path | None:
    if not isinstance(output_path, str) or not output_path:
        return None
    path = Path(output_path)
    if not path.is_absolute():
        path = manifest_path.parent / path
    return path


def build_corpus_smoke_manifest(
    projection_manifest: dict[str, Any],
    projection_manifest_path: Path,
    output_dir: Path | None = None,
) -> dict[str, Any]:
    songs = [song for song in as_list(projection_manifest.get("songs")) if isinstance(song, dict)]
    manifest_songs: list[dict[str, Any]] = []
    aggregate_counts = {
        "tracksCreated": 0,
        "clipsCreated": 0,
        "markersCreated": 0,
        "timingEventsCreated": 0,
        "midiEventsCreated": 0,
        "sourceGraphTracksReferenced": 0,
    }

    for song in songs:
        song_id = str(song.get("songId", ""))
        issues: list[str] = []
        projection_path = resolve_manifest_path(projection_manifest_path, song.get("outputPath"))
        report: dict[str, Any] | None = None
        output_path: Path | None = None
        if projection_path is None:
            issues.append("outputPath is required")
        else:
            try:
                projection = load_json(projection_path)
                report = build_smoke_report(projection)
                issues.extend(validate_smoke_report(report, projection))
            except (OSError, ValueError, json.JSONDecodeError) as error:
                issues.append(str(error))

        if report is not None and output_dir is not None:
            output_path = output_dir / f"{song_id}.sequencer-projection-smoke.json"
            write_json(output_path, report)

        counts = as_dict(report.get("counts")) if report is not None else {}
        if not issues:
            for key in aggregate_counts:
                aggregate_counts[key] += int(counts.get(key, 0) or 0)

        manifest_songs.append(
            {
                "songId": song_id,
                "projectId": as_dict(report.get("edit")).get("projectId", "") if report is not None else "",
                "valid": not issues,
                "issues": issues,
                "sourceProjectionPath": str(projection_path) if projection_path is not None else "",
                "outputPath": str(output_path) if output_path is not None else None,
                "sourceProjectionDigest": as_dict(report.get("sourceProjection")).get("digest", "") if report is not None else "",
                "sourceGraphDigest": as_dict(report.get("sourceProjection")).get("sourceGraphDigest", "") if report is not None else "",
                "counts": {
                    "tracksCreated": int(counts.get("tracksCreated", 0) or 0),
                    "clipsCreated": int(counts.get("clipsCreated", 0) or 0),
                    "markersCreated": int(counts.get("markersCreated", 0) or 0),
                    "timingEventsCreated": int(counts.get("timingEventsCreated", 0) or 0),
                    "midiEventsCreated": int(counts.get("midiEventsCreated", 0) or 0),
                    "sourceGraphTracksReferenced": int(counts.get("sourceGraphTracksReferenced", 0) or 0),
                },
            }
        )

    return {
        "schemaVersion": "musicgraph-sequencer-projection-smoke-corpus/v1",
        "sourceProjectionManifest": str(projection_manifest_path),
        "songCount": len(manifest_songs),
        "validReportCount": sum(1 for song in manifest_songs if song["valid"]),
        "invalidReportCount": sum(1 for song in manifest_songs if not song["valid"]),
        "aggregateCounts": aggregate_counts,
        "songs": manifest_songs,
    }


def validate_corpus_smoke_manifest(
    smoke_manifest: dict[str, Any],
    smoke_manifest_path: Path | None = None,
    verify_output_reports: bool = False,
) -> list[str]:
    issues: list[str] = []
    if smoke_manifest.get("schemaVersion") != "musicgraph-sequencer-projection-smoke-corpus/v1":
        issues.append("schemaVersion must be musicgraph-sequencer-projection-smoke-corpus/v1")

    songs = [song for song in as_list(smoke_manifest.get("songs")) if isinstance(song, dict)]
    if smoke_manifest.get("songCount") != len(songs):
        issues.append("songCount must equal songs length")
    if smoke_manifest.get("validReportCount") != sum(1 for song in songs if song.get("valid") is True):
        issues.append("validReportCount must equal valid song entries")
    if smoke_manifest.get("invalidReportCount") != sum(1 for song in songs if song.get("valid") is not True):
        issues.append("invalidReportCount must equal invalid song entries")

    aggregate_counts = {
        "tracksCreated": 0,
        "clipsCreated": 0,
        "markersCreated": 0,
        "timingEventsCreated": 0,
        "midiEventsCreated": 0,
        "sourceGraphTracksReferenced": 0,
    }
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

        if verify_output_reports:
            if smoke_manifest_path is None:
                issues.append("smoke manifest path is required to verify output reports")
                continue
            report_path = resolve_manifest_path(smoke_manifest_path, song.get("outputPath"))
            projection_path = resolve_manifest_path(smoke_manifest_path, song.get("sourceProjectionPath"))
            if report_path is None:
                issues.append(f"{prefix}.outputPath is required when verifying output reports")
                continue
            if projection_path is None:
                issues.append(f"{prefix}.sourceProjectionPath is required when verifying output reports")
                continue
            try:
                report = load_json(report_path)
                projection = load_json(projection_path)
            except (OSError, ValueError, json.JSONDecodeError) as error:
                issues.append(f"{prefix}.outputPath could not be verified: {error}")
                continue
            report_issues = validate_smoke_report(report, projection)
            if report_issues:
                issues.append(f"{prefix}.outputPath report is invalid: {report_issues[0]}")

    actual_aggregate = as_dict(smoke_manifest.get("aggregateCounts"))
    for key, expected in aggregate_counts.items():
        if actual_aggregate.get(key) != expected:
            issues.append(f"aggregateCounts.{key} must equal sum of per-song counts")

    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("projection", nargs="?", help="musicgraph-arrangement-projection/v1 JSON")
    parser.add_argument("--output", default="")
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--report", default="")
    parser.add_argument("--corpus-manifest", default="")
    parser.add_argument("--output-dir", default="")
    parser.add_argument("--output-manifest", default="")
    parser.add_argument("--validate-corpus", action="store_true")
    parser.add_argument("--verify-output-reports", action="store_true")
    args = parser.parse_args()

    try:
        if args.corpus_manifest:
            corpus_manifest_path = Path(args.corpus_manifest)
            if args.validate_corpus:
                manifest = load_json(corpus_manifest_path)
                issues = validate_corpus_smoke_manifest(
                    manifest,
                    corpus_manifest_path,
                    args.verify_output_reports,
                )
                if issues:
                    for issue in issues:
                        print(f"error: {issue}")
                    return 1
                print("musicgraph sequencer projection smoke corpus manifest is valid")
                return 0

            projection_manifest = load_json(corpus_manifest_path)
            manifest = build_corpus_smoke_manifest(
                projection_manifest,
                corpus_manifest_path,
                Path(args.output_dir) if args.output_dir else None,
            )
            if args.output_manifest:
                write_json(Path(args.output_manifest), manifest)
            issues = validate_corpus_smoke_manifest(manifest)
            if issues:
                for issue in issues:
                    print(f"error: {issue}")
                return 1
            if not args.output_manifest:
                print(json.dumps(manifest, indent=2, sort_keys=True))
            else:
                print("musicgraph sequencer projection smoke corpus manifest is valid")
            return 0

        if not args.projection:
            raise ValueError("projection path is required unless --corpus-manifest is provided")
        projection = load_json(Path(args.projection))
        if args.validate:
            if not (args.report or args.output):
                raise ValueError("--validate requires --report or --output")
            report = load_json(Path(args.report or args.output))
        else:
            report = build_smoke_report(projection)
            if args.output:
                write_json(Path(args.output), report)

        issues = validate_smoke_report(report, projection)
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: {error}")
        return 1

    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1
    if not args.output and not args.validate:
        print(json.dumps(report, indent=2, sort_keys=True))
    else:
        print("musicgraph sequencer projection smoke report is valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
