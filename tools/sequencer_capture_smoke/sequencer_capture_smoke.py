#!/usr/bin/env python3
"""Validate the sequencer-to-domain capture handoff without loading a DAW engine."""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import math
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


def next_grid_beat(raw_beat: float, grid_size: float, loop_start: float, loop_end: float) -> float:
    committed = math.ceil((raw_beat - loop_start - 1e-9) / grid_size) * grid_size + loop_start
    length = loop_end - loop_start
    while committed >= loop_end - 1e-9:
        committed -= length
    while committed < loop_start - 1e-9:
        committed += length
    if abs(committed - loop_end) < 1e-9:
        return loop_start
    return round(committed, 10)


def split_quantized_note(raw_on: float, raw_off: float, grid_size: float, loop_start: float, loop_end: float) -> list[dict[str, float]]:
    if raw_off < raw_on:
        raise ValueError("raw note-off must not precede raw note-on")
    if grid_size <= 0:
        raise ValueError("grid size must be positive")
    if loop_end <= loop_start:
        raise ValueError("loop end must be after loop start")
    committed_start = next_grid_beat(raw_on, grid_size, loop_start, loop_end)
    duration_steps = max(1, round((raw_off - raw_on) / grid_size))
    remaining = duration_steps * grid_size
    cursor = committed_start
    parts: list[dict[str, float]] = []
    while cursor >= loop_end - 1e-9:
        cursor -= loop_end - loop_start
    while remaining > 1e-9:
        available = loop_end - cursor
        if available <= 1e-9:
            cursor = loop_start
            available = loop_end - loop_start
        duration = min(remaining, available)
        parts.append({
            "startBeat": round(cursor, 10),
            "durationBeats": round(duration, 10),
            "endBeat": round(cursor + duration, 10),
        })
        remaining -= duration
        cursor += duration
        if cursor >= loop_end - 1e-9 and remaining > 1e-9:
            cursor = loop_start
    return parts


def choose_capture_target(projection: dict[str, Any]) -> tuple[dict[str, Any], dict[str, Any], dict[str, Any]]:
    markers = [marker for marker in as_list(projection.get("markers")) if isinstance(marker, dict)]
    lanes = [lane for lane in as_list(projection.get("lanes")) if isinstance(lane, dict)]
    for marker in markers:
        section_id = marker.get("sourceGraphSectionId")
        for lane in lanes:
            for clip in as_list(lane.get("clips")):
                if isinstance(clip, dict) and clip.get("sectionId") == section_id:
                    return marker, lane, clip
    raise ValueError("projection has no section/lane/clip capture target")


def build_capture_report(
    projection: dict[str, Any],
    grid_size: float = 0.25,
    project: dict[str, Any] | None = None,
    allow_no_target: bool = False,
) -> dict[str, Any]:
    projection_issues = project_arrangement_projection.validate_projection(projection, project)
    if projection_issues:
        raise ValueError("arrangement projection is invalid: " + projection_issues[0])

    source_projection = {
        "schemaVersion": projection.get("schemaVersion", ""),
        "projectId": projection.get("projectId", ""),
        "digest": stable_digest(projection),
        "sourceGraphDigest": as_dict(projection.get("sourceGraph")).get("digest", ""),
    }
    try:
        marker, lane, clip = choose_capture_target(projection)
    except ValueError:
        if not allow_no_target:
            raise
        return {
            "schemaVersion": "musicgraph-sequencer-capture-smoke/v1",
            "adapterKind": "dependency-free-sequencer-capture",
            "captureAvailable": False,
            "reason": "projection has no section/lane/clip capture target",
            "sourceProjection": source_projection,
            "target": {},
            "capturedSequencerEvents": [],
            "domainCommandDrafts": [],
            "counts": {
                "capturedSequencerEvents": 0,
                "rawPerformanceEvents": 0,
                "domainCommandDrafts": 0,
                "committedSegments": 0,
            },
        }
    section_start = number_value(marker.get("arrangementStartBeat"))
    section_end = number_value(marker.get("arrangementEndBeat"))
    raw_on = max(section_start, section_end - 0.30)
    raw_off = section_end + 0.35
    pitch = 40
    velocity = 96
    raw_on_id = "raw:note-on:1"
    raw_off_id = "raw:note-off:2"
    committed_segments = split_quantized_note(raw_on, raw_off, grid_size, section_start, section_end)
    return {
        "schemaVersion": "musicgraph-sequencer-capture-smoke/v1",
        "adapterKind": "dependency-free-sequencer-capture",
        "captureAvailable": True,
        "sourceProjection": source_projection,
        "target": {
            "sectionId": marker.get("sourceGraphSectionId", ""),
            "sourceLaneId": lane.get("id", ""),
            "sourceGraphTrackId": clip.get("sourceGraphTrackId", ""),
            "sourceGraphClipId": clip.get("sourceGraphClipId", ""),
            "gridSize": grid_size,
            "loop": {
                "arrangementStartBeat": section_start,
                "arrangementEndBeat": section_end,
            },
        },
        "capturedSequencerEvents": [
            {
                "id": "seq-capture:event:1",
                "type": "note_on",
                "absoluteBeat": raw_on,
                "pitch": pitch,
                "velocity": velocity,
            },
            {
                "id": "seq-capture:event:2",
                "type": "note_off",
                "absoluteBeat": raw_off,
                "pitch": pitch,
                "velocity": 0,
            },
        ],
        "domainCommandDrafts": [
            {
                "id": "command:1",
                "type": "capture_raw_performance_event",
                "rawPerformanceEventId": raw_on_id,
                "eventType": "note_on",
                "beat": raw_on,
                "pitch": pitch,
                "velocity": velocity,
            },
            {
                "id": "command:2",
                "type": "capture_raw_performance_event",
                "rawPerformanceEventId": raw_off_id,
                "eventType": "note_off",
                "beat": raw_off,
                "pitch": pitch,
                "velocity": 0,
            },
            {
                "id": "command:3",
                "type": "record_loop_transport_midi_note",
                "sectionId": marker.get("sourceGraphSectionId", ""),
                "trackId": clip.get("sourceGraphTrackId", ""),
                "clipId": clip.get("sourceGraphClipId", ""),
                "pitch": pitch,
                "velocity": velocity,
                "rawNoteOnEventId": raw_on_id,
                "rawNoteOffEventId": raw_off_id,
                "rawNoteOnAbsoluteBeat": raw_on,
                "rawNoteOffAbsoluteBeat": raw_off,
                "gridSize": grid_size,
                "committedSegments": committed_segments,
            },
        ],
        "counts": {
            "capturedSequencerEvents": 2,
            "rawPerformanceEvents": 2,
            "domainCommandDrafts": 3,
            "committedSegments": len(committed_segments),
        },
    }


def validate_capture_report(
    report: dict[str, Any],
    projection: dict[str, Any],
    project: dict[str, Any] | None = None,
) -> list[str]:
    issues: list[str] = []
    if report.get("schemaVersion") != "musicgraph-sequencer-capture-smoke/v1":
        issues.append("schemaVersion must be musicgraph-sequencer-capture-smoke/v1")
    projection_issues = project_arrangement_projection.validate_projection(projection, project)
    if projection_issues:
        issues.append("source projection is invalid: " + projection_issues[0])

    source_projection = as_dict(report.get("sourceProjection"))
    if source_projection.get("digest") != stable_digest(projection):
        issues.append("sourceProjection.digest must match arrangement projection")
    if source_projection.get("projectId") != projection.get("projectId"):
        issues.append("sourceProjection.projectId must match arrangement projection")
    if source_projection.get("sourceGraphDigest") != as_dict(projection.get("sourceGraph")).get("digest"):
        issues.append("sourceProjection.sourceGraphDigest must match arrangement projection")
    if project is not None:
        if source_projection.get("sourceGraphDigest") != project_arrangement_projection.stable_digest(project):
            issues.append("sourceProjection.sourceGraphDigest must match source project graph")
        if projection.get("projectId") != project.get("projectId"):
            issues.append("projection projectId must match source project graph")

    target = as_dict(report.get("target"))
    capture_available = report.get("captureAvailable", True)
    markers = [marker for marker in as_list(projection.get("markers")) if isinstance(marker, dict)]
    lanes = [lane for lane in as_list(projection.get("lanes")) if isinstance(lane, dict)]
    marker_by_section = {marker.get("sourceGraphSectionId"): marker for marker in markers}
    lane_by_id = {lane.get("id"): lane for lane in lanes}
    marker = marker_by_section.get(target.get("sectionId"))
    lane = lane_by_id.get(target.get("sourceLaneId"))
    if not isinstance(capture_available, bool):
        issues.append("captureAvailable must be boolean")
    if capture_available:
        if marker is None:
            issues.append(f"target section must exist in projection markers: {target.get('sectionId')}")
        if lane is None:
            issues.append(f"target sourceLaneId must exist in projection lanes: {target.get('sourceLaneId')}")
    else:
        try:
            choose_capture_target(projection)
            issues.append("captureAvailable may be false only when projection has no capture target")
        except ValueError:
            pass
        if target:
            issues.append("target must be empty when captureAvailable is false")
        if report.get("reason") != "projection has no section/lane/clip capture target":
            issues.append("reason must explain missing capture target when captureAvailable is false")
    if capture_available and lane is not None:
        lane_clip_ids = {
            clip.get("sourceGraphClipId")
            for clip in as_list(lane.get("clips"))
            if isinstance(clip, dict)
        }
        lane_track_ids = {
            clip.get("sourceGraphTrackId")
            for clip in as_list(lane.get("clips"))
            if isinstance(clip, dict)
        }
        if target.get("sourceGraphClipId") not in lane_clip_ids:
            issues.append("target sourceGraphClipId must belong to target lane")
        if target.get("sourceGraphTrackId") not in lane_track_ids:
            issues.append("target sourceGraphTrackId must belong to target lane")
    if capture_available and project is not None:
        project_sections = {str(section.get("id")) for section in as_list(project.get("sections")) if isinstance(section, dict)}
        project_tracks = {str(track.get("id")) for track in as_list(project.get("instrumentRoleTracks")) if isinstance(track, dict)}
        project_clips = {str(clip.get("id")) for clip in as_list(project.get("clips")) if isinstance(clip, dict)}
        if target.get("sectionId") not in project_sections:
            issues.append("target sectionId must exist in source project graph")
        if target.get("sourceGraphTrackId") not in project_tracks:
            issues.append("target sourceGraphTrackId must exist in source project graph")
        if target.get("sourceGraphClipId") not in project_clips:
            issues.append("target sourceGraphClipId must exist in source project graph")

    events = [event for event in as_list(report.get("capturedSequencerEvents")) if isinstance(event, dict)]
    commands = [command for command in as_list(report.get("domainCommandDrafts")) if isinstance(command, dict)]
    counts = as_dict(report.get("counts"))
    if counts.get("capturedSequencerEvents") != len(events):
        issues.append("counts.capturedSequencerEvents must equal capturedSequencerEvents length")
    if counts.get("domainCommandDrafts") != len(commands):
        issues.append("counts.domainCommandDrafts must equal domainCommandDrafts length")
    raw_commands = [command for command in commands if command.get("type") == "capture_raw_performance_event"]
    record_commands = [command for command in commands if command.get("type") == "record_loop_transport_midi_note"]
    if counts.get("rawPerformanceEvents") != len(raw_commands):
        issues.append("counts.rawPerformanceEvents must equal raw capture command count")
    if not capture_available and (events or commands):
        issues.append("captureUnavailable report must not contain events or commands")
    if not capture_available and any(counts.get(key) != 0 for key in ("capturedSequencerEvents", "rawPerformanceEvents", "domainCommandDrafts", "committedSegments")):
        issues.append("captureUnavailable report counts must be zero")
    if capture_available and len(events) != 2:
        issues.append("capturedSequencerEvents must contain note_on and note_off")
    if capture_available and len(raw_commands) != 2:
        issues.append("domainCommandDrafts must contain two raw capture commands")
    if capture_available and len(record_commands) != 1:
        issues.append("domainCommandDrafts must contain one loop transport record command")

    if capture_available and events:
        if events[0].get("type") != "note_on":
            issues.append("first captured sequencer event must be note_on")
        if events[-1].get("type") != "note_off":
            issues.append("last captured sequencer event must be note_off")
    if len(events) == 2 and number_value(events[1].get("absoluteBeat")) < number_value(events[0].get("absoluteBeat")):
        issues.append("note_off absoluteBeat must not precede note_on")

    raw_by_id = {command.get("rawPerformanceEventId"): command for command in raw_commands}
    if capture_available and record_commands:
        record = record_commands[0]
        if record.get("sectionId") != target.get("sectionId"):
            issues.append("record command sectionId must match target")
        if record.get("trackId") != target.get("sourceGraphTrackId"):
            issues.append("record command trackId must match target source graph track")
        if record.get("clipId") != target.get("sourceGraphClipId"):
            issues.append("record command clipId must match target source graph clip")
        if record.get("rawNoteOnEventId") not in raw_by_id:
            issues.append("record command rawNoteOnEventId must reference raw capture command")
        if record.get("rawNoteOffEventId") not in raw_by_id:
            issues.append("record command rawNoteOffEventId must reference raw capture command")
        loop = as_dict(target.get("loop"))
        expected_segments = split_quantized_note(
            number_value(record.get("rawNoteOnAbsoluteBeat")),
            number_value(record.get("rawNoteOffAbsoluteBeat")),
            number_value(record.get("gridSize")),
            number_value(loop.get("arrangementStartBeat")),
            number_value(loop.get("arrangementEndBeat")),
        )
        if as_list(record.get("committedSegments")) != expected_segments:
            issues.append("record command committedSegments must match quantized loop split")
        if counts.get("committedSegments") != len(as_list(record.get("committedSegments"))):
            issues.append("counts.committedSegments must equal record command committed segment count")
        if len(as_list(record.get("committedSegments"))) < 1:
            issues.append("record command must produce at least one committed segment")

    return issues


def resolve_manifest_path(manifest_path: Path, output_path: object) -> Path | None:
    if not isinstance(output_path, str) or not output_path:
        return None
    path = Path(output_path)
    if not path.is_absolute():
        path = manifest_path.parent / path
    return path


def build_corpus_capture_manifest(
    projection_manifest: dict[str, Any],
    projection_manifest_path: Path,
    output_dir: Path | None = None,
) -> dict[str, Any]:
    songs = [song for song in as_list(projection_manifest.get("songs")) if isinstance(song, dict)]
    manifest_songs: list[dict[str, Any]] = []
    aggregate_counts = {
        "capturedSequencerEvents": 0,
        "rawPerformanceEvents": 0,
        "domainCommandDrafts": 0,
        "committedSegments": 0,
    }

    for song in songs:
        song_id = str(song.get("songId", ""))
        issues: list[str] = []
        projection_path = resolve_manifest_path(projection_manifest_path, song.get("outputPath"))
        project_path = resolve_manifest_path(projection_manifest_path, song.get("sourceProjectPath"))
        report: dict[str, Any] | None = None
        output_path: Path | None = None
        if projection_path is None:
            issues.append("outputPath is required")
        if project_path is None:
            issues.append("sourceProjectPath is required")
        if projection_path is not None and project_path is not None:
            try:
                projection = load_json(projection_path)
                project = load_json(project_path)
                report = build_capture_report(projection, project=project, allow_no_target=True)
                issues.extend(validate_capture_report(report, projection, project))
            except (OSError, ValueError, json.JSONDecodeError) as error:
                issues.append(str(error))

        if report is not None and output_dir is not None:
            output_path = output_dir / f"{song_id}.sequencer-capture-smoke.json"
            write_json(output_path, report)

        counts = as_dict(report.get("counts")) if report is not None else {}
        if not issues:
            for key in aggregate_counts:
                aggregate_counts[key] += int(counts.get(key, 0) or 0)

        manifest_songs.append(
            {
                "songId": song_id,
                "projectId": as_dict(report.get("sourceProjection")).get("projectId", "") if report is not None else "",
                "valid": not issues,
                "issues": issues,
                "sourceProjectionPath": str(projection_path) if projection_path is not None else "",
                "sourceProjectPath": str(project_path) if project_path is not None else "",
                "outputPath": str(output_path) if output_path is not None else None,
                "sourceProjectionDigest": as_dict(report.get("sourceProjection")).get("digest", "") if report is not None else "",
                "sourceGraphDigest": as_dict(report.get("sourceProjection")).get("sourceGraphDigest", "") if report is not None else "",
                "counts": {
                    "capturedSequencerEvents": int(counts.get("capturedSequencerEvents", 0) or 0),
                    "rawPerformanceEvents": int(counts.get("rawPerformanceEvents", 0) or 0),
                    "domainCommandDrafts": int(counts.get("domainCommandDrafts", 0) or 0),
                    "committedSegments": int(counts.get("committedSegments", 0) or 0),
                },
            }
        )

    return {
        "schemaVersion": "musicgraph-sequencer-capture-smoke-corpus/v1",
        "sourceProjectionManifest": str(projection_manifest_path),
        "songCount": len(manifest_songs),
        "validReportCount": sum(1 for song in manifest_songs if song["valid"]),
        "invalidReportCount": sum(1 for song in manifest_songs if not song["valid"]),
        "aggregateCounts": aggregate_counts,
        "songs": manifest_songs,
    }


def validate_corpus_capture_manifest(
    capture_manifest: dict[str, Any],
    capture_manifest_path: Path | None = None,
    verify_output_reports: bool = False,
) -> list[str]:
    issues: list[str] = []
    if capture_manifest.get("schemaVersion") != "musicgraph-sequencer-capture-smoke-corpus/v1":
        issues.append("schemaVersion must be musicgraph-sequencer-capture-smoke-corpus/v1")

    songs = [song for song in as_list(capture_manifest.get("songs")) if isinstance(song, dict)]
    if capture_manifest.get("songCount") != len(songs):
        issues.append("songCount must equal songs length")
    if capture_manifest.get("validReportCount") != sum(1 for song in songs if song.get("valid") is True):
        issues.append("validReportCount must equal valid song entries")
    if capture_manifest.get("invalidReportCount") != sum(1 for song in songs if song.get("valid") is not True):
        issues.append("invalidReportCount must equal invalid song entries")

    aggregate_counts = {
        "capturedSequencerEvents": 0,
        "rawPerformanceEvents": 0,
        "domainCommandDrafts": 0,
        "committedSegments": 0,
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
            if capture_manifest_path is None:
                issues.append("capture manifest path is required to verify output reports")
                continue
            report_path = resolve_manifest_path(capture_manifest_path, song.get("outputPath"))
            projection_path = resolve_manifest_path(capture_manifest_path, song.get("sourceProjectionPath"))
            project_path = resolve_manifest_path(capture_manifest_path, song.get("sourceProjectPath"))
            if report_path is None:
                issues.append(f"{prefix}.outputPath is required when verifying output reports")
                continue
            if projection_path is None:
                issues.append(f"{prefix}.sourceProjectionPath is required when verifying output reports")
                continue
            if project_path is None:
                issues.append(f"{prefix}.sourceProjectPath is required when verifying output reports")
                continue
            try:
                report = load_json(report_path)
                projection = load_json(projection_path)
                project = load_json(project_path)
            except (OSError, ValueError, json.JSONDecodeError) as error:
                issues.append(f"{prefix}.outputPath could not be verified: {error}")
                continue
            report_issues = validate_capture_report(report, projection, project)
            if report_issues:
                issues.append(f"{prefix}.outputPath report is invalid: {report_issues[0]}")

    actual_aggregate = as_dict(capture_manifest.get("aggregateCounts"))
    for key, expected in aggregate_counts.items():
        if actual_aggregate.get(key) != expected:
            issues.append(f"aggregateCounts.{key} must equal sum of per-song counts")

    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("projection", nargs="?", help="musicgraph-arrangement-projection/v1 JSON")
    parser.add_argument("--project", default="", help="optional source musicgraph-project/v1 graph JSON")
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
                issues = validate_corpus_capture_manifest(
                    manifest,
                    corpus_manifest_path,
                    args.verify_output_reports,
                )
                if issues:
                    for issue in issues:
                        print(f"error: {issue}")
                    return 1
                print("musicgraph sequencer capture smoke corpus manifest is valid")
                return 0

            projection_manifest = load_json(corpus_manifest_path)
            manifest = build_corpus_capture_manifest(
                projection_manifest,
                corpus_manifest_path,
                Path(args.output_dir) if args.output_dir else None,
            )
            if args.output_manifest:
                write_json(Path(args.output_manifest), manifest)
            issues = validate_corpus_capture_manifest(manifest)
            if issues:
                for issue in issues:
                    print(f"error: {issue}")
                return 1
            if not args.output_manifest:
                print(json.dumps(manifest, indent=2, sort_keys=True))
            else:
                print("musicgraph sequencer capture smoke corpus manifest is valid")
            return 0

        if not args.projection:
            raise ValueError("projection path is required unless --corpus-manifest is provided")
        projection = load_json(Path(args.projection))
        project = load_json(Path(args.project)) if args.project else None
        if args.validate:
            if not (args.report or args.output):
                raise ValueError("--validate requires --report or --output")
            report = load_json(Path(args.report or args.output))
        else:
            report = build_capture_report(projection, project=project)
            if args.output:
                write_json(Path(args.output), report)
        issues = validate_capture_report(report, projection, project)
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
        print("musicgraph sequencer capture smoke report is valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
