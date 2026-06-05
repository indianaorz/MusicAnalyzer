#!/usr/bin/env python3
"""Export current-section context plus old-corpus summary for proposal generation."""

from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path
from types import SimpleNamespace


REPO_ROOT = Path(__file__).resolve().parents[2]
QUERY_CATALOG_PATH = REPO_ROOT / "tools" / "query_catalog" / "query_catalog.py"
SUMMARIZE_PROJECT_PATH = REPO_ROOT / "tools" / "summarize_project_graph" / "summarize_project_graph.py"
DEFAULT_TICKS_PER_BEAT = 384


def load_query_catalog_module():
    spec = importlib.util.spec_from_file_location("query_catalog", QUERY_CATALOG_PATH)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {QUERY_CATALOG_PATH}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def load_summarize_project_module():
    spec = importlib.util.spec_from_file_location("summarize_project_graph", SUMMARIZE_PROJECT_PATH)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {SUMMARIZE_PROJECT_PATH}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def load_json(path: Path) -> dict:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def require_item(items: list[dict], item_id: str, kind: str) -> dict:
    for item in items:
        if isinstance(item, dict) and item.get("id") == item_id:
            return item
    raise ValueError(f"{kind} not found: {item_id}")


def catalog_summary(index: dict) -> dict:
    summary = index.get("summary")
    if isinstance(summary, dict):
        return summary

    cards = index.get("summaryCards", {})
    return {
        "songs": int(cards.get("songCount", 0)),
        "sections": int(cards.get("sectionCount", 0)),
        "patterns": int(cards.get("patternCount", 0)),
        "patternInstances": int(cards.get("patternInstanceCount", 0)),
        "relationships": int(cards.get("relationshipCount", 0)),
        "collections": int(cards.get("collectionCount", 0)),
    }


def catalog_songs(index: dict) -> list[dict]:
    songs = index.get("songs")
    if isinstance(songs, list):
        return [song for song in songs if isinstance(song, dict)]

    items = index.get("items")
    if isinstance(items, list):
        return [item for item in items if isinstance(item, dict)]
    return []


def role_matches_text(role: str, value: object) -> bool:
    if not isinstance(value, str):
        return False
    normalized_role = role.strip().lower()
    normalized_value = value.strip().lower()
    return bool(normalized_role) and normalized_role in normalized_value


def matching_catalog_sections(song: dict, role: str, section_purpose: str, limit: int = 3) -> list[dict]:
    sections = song.get("sectionPlans", [])
    if not isinstance(sections, list):
        return []

    matches: list[tuple[int, int, dict]] = []
    for section in sections:
        if not isinstance(section, dict):
            continue
        manifest = section.get("assetManifest", {})
        labels = manifest.get("assetNormalizedLabels", []) if isinstance(manifest, dict) else []
        role_asset_labels = [
            label for label in labels
            if role_matches_text(role, label)
        ] if isinstance(labels, list) else []
        purpose_match = section.get("sectionPurpose") == section_purpose
        if not purpose_match and not role_asset_labels:
            continue
        match = {
            "sectionPatternId": section.get("id", ""),
            "sectionName": section.get("name", ""),
            "sectionPurpose": section.get("sectionPurpose", ""),
            "loopPolicy": section.get("loopPolicy", ""),
            "sectionFamilyId": section.get("sectionFamilyId", ""),
            "sectionFamilyMode": section.get("sectionFamilyMode", ""),
            "sectionSkeletonId": section.get("sectionSkeletonId", ""),
            "roleAssetLabels": role_asset_labels,
        }
        matches.append((1 if purpose_match else 0, len(role_asset_labels), match))
    matches.sort(key=lambda item: (item[0], item[1]), reverse=True)
    return [match for _, _, match in matches[:limit]]


def relevance_hints(index: dict, role: str, section_purpose: str, limit: int) -> list[dict]:
    hints: list[dict] = []
    songs = catalog_songs(index)

    def score(song: dict) -> tuple[int, int, int]:
        purposes = song.get("sectionPurposes", {})
        purpose_count = purposes.get(section_purpose, 0) if isinstance(purposes, dict) else 0
        matching_sections = matching_catalog_sections(song, role, section_purpose)
        role_asset_hits = sum(len(section.get("roleAssetLabels", [])) for section in matching_sections)
        relationship_count = int(song.get("relationships", song.get("relationshipCount", 0)) or 0)
        return int(purpose_count), int(role_asset_hits), relationship_count

    ranked = sorted(songs, key=score, reverse=True)
    for item in ranked:
        song_id = item.get("songId")
        if not isinstance(song_id, str) or not song_id:
            continue
        purpose_hits, role_asset_hits, _ = score(item)
        reason = f"candidate source for {role} proposal from old heuristic corpus"
        if purpose_hits and role_asset_hits:
            reason = f"matches current section purpose {section_purpose} and contains {role} assets"
        elif purpose_hits:
            reason = f"matches current section purpose {section_purpose}; candidate source for {role} proposal"
        elif role_asset_hits:
            reason = f"contains {role} assets in comparable section plans"
        hints.append(
            {
                "songId": song_id,
                "label": item.get("label", ""),
                "sections": item.get("sections", 0),
                "patterns": item.get("patterns", item.get("patternCount", 0)),
                "relationships": item.get("relationships", item.get("relationshipCount", 0)),
                "sectionPurposeMatches": purpose_hits,
                "roleAssetMatches": role_asset_hits,
                "matchingSections": matching_catalog_sections(item, role, section_purpose),
                "relationshipsByType": item.get("relationshipsByType", {}),
                "families": item.get("families", {}),
                "reason": reason,
            }
        )
        if len(hints) >= limit:
            break
    return hints


def target_clip_notes(project: dict, section_id: str, track_id: str) -> list[dict]:
    notes: list[dict] = []
    for clip in project.get("clips", []):
        if not isinstance(clip, dict):
            continue
        if clip.get("sectionId") != section_id or clip.get("trackId") != track_id:
            continue
        for note in clip.get("notes", []):
            if isinstance(note, dict):
                notes.append(note)
        for take_lane in clip.get("takeLanes", []):
            if not isinstance(take_lane, dict) or not take_lane.get("active"):
                continue
            notes = [
                note for note in take_lane.get("notes", [])
                if isinstance(note, dict)
            ]
            break
        if notes:
            return notes
    return notes


def note_duration_tick(note: dict) -> int | None:
    duration = note.get("durationBeats")
    if not isinstance(duration, (int, float)) or isinstance(duration, bool) or duration <= 0:
        return None
    ticks = round(float(duration) * DEFAULT_TICKS_PER_BEAT)
    return ticks if ticks > 0 else None


def note_start_tick(note: dict) -> int | None:
    start = note.get("startBeat")
    if not isinstance(start, (int, float)) or isinstance(start, bool):
        return None
    return round(float(start) * DEFAULT_TICKS_PER_BEAT)


def current_track_musical_query(notes: list[dict]) -> dict:
    pitch_classes = sorted({
        int(note["pitch"]) % 12
        for note in notes
        if isinstance(note.get("pitch"), int)
    })
    duration_ticks = sorted({
        tick for tick in (note_duration_tick(note) for note in notes)
        if tick is not None
    })
    starts = sorted({
        tick for tick in (note_start_tick(note) for note in notes)
        if tick is not None
    })
    onset_intervals = sorted({
        next_start - start
        for start, next_start in zip(starts, starts[1:])
        if next_start > start
    })
    return {
        "pitchClasses": pitch_classes,
        "durationTicks": duration_ticks,
        "onsetIntervalTicks": onset_intervals,
        "source": "current_target_track_notes" if notes else "none",
        "ticksPerBeat": DEFAULT_TICKS_PER_BEAT,
        "noteCount": len(notes),
    }


def track_bool(track: dict, field: str, default: bool) -> bool:
    value = track.get(field, default)
    return value if isinstance(value, bool) else default


def normalized_track_context(track: dict) -> dict:
    return {
        "id": track.get("id", ""),
        "sectionId": track.get("sectionId", ""),
        "role": track.get("role", ""),
        "instrumentSlotId": track.get("instrumentSlotId", ""),
        "muted": track_bool(track, "muted", False),
        "soloed": track_bool(track, "soloed", False),
        "recordArmed": track_bool(track, "recordArmed", True),
    }


def catalog_query_evidence(
    index: dict,
    role: str,
    section_purpose: str,
    style: str,
    limit: int,
    pitch_classes: list[int] | None = None,
    duration_ticks: list[int] | None = None,
    onset_interval_ticks: list[int] | None = None) -> dict:
    query_catalog = load_query_catalog_module()
    args = SimpleNamespace(
        style=style,
        section_purpose=section_purpose,
        instrument_role=role,
        subsection_function="",
        loop_policy="",
        relationship_type="",
        section_family="",
        skeleton="",
        pitch_class=pitch_classes or [],
        duration_tick=duration_ticks or [],
        onset_interval_tick=onset_interval_ticks or [],
        limit=limit,
    )
    return query_catalog.query_catalog(index, args)


def collect_note_evidence(migrated_projects: list[dict], role: str, section_purpose: str, limit: int, notes_per_clip: int = 8) -> list[dict]:
    evidence: list[dict] = []
    normalized_role = role.strip().lower()
    for migrated in migrated_projects:
        if not isinstance(migrated, dict):
            continue
        sections = {
            section.get("id"): section
            for section in migrated.get("sections", [])
            if isinstance(section, dict)
        }
        tracks = {
            track.get("id"): track
            for track in migrated.get("instrumentRoleTracks", [])
            if isinstance(track, dict)
        }
        for clip in migrated.get("clips", []):
            if not isinstance(clip, dict) or not isinstance(clip.get("notes"), list) or not clip["notes"]:
                continue
            section = sections.get(clip.get("sectionId"), {})
            track = tracks.get(clip.get("trackId"), {})
            section_match = bool(section_purpose) and section.get("purpose") == section_purpose
            track_role = str(track.get("role", ""))
            role_match = bool(normalized_role) and normalized_role in track_role.lower()
            if not section_match and not role_match:
                continue
            notes = [
                {
                    "pitch": note.get("pitch"),
                    "velocity": note.get("velocity", 96),
                    "startBeat": note.get("startBeat", 0.0),
                    "durationBeats": note.get("durationBeats", 0.25),
                    "sourcePatternId": note.get("sourcePatternId", clip.get("sourcePatternId", "")),
                    "sourceStartTick": note.get("sourceStartTick"),
                }
                for note in clip["notes"][:notes_per_clip]
                if isinstance(note, dict) and isinstance(note.get("pitch"), int)
            ]
            if not notes:
                continue
            evidence.append(
                {
                    "projectId": migrated.get("projectId", ""),
                    "sourceSongId": migrated.get("migration", {}).get("sourceSongId", ""),
                    "sourceLabel": migrated.get("migration", {}).get("sourceLabel", ""),
                    "sectionId": clip.get("sectionId", ""),
                    "sectionName": section.get("name", ""),
                    "sectionPurpose": section.get("purpose", ""),
                    "trackId": clip.get("trackId", ""),
                    "trackRole": track_role,
                    "clipId": clip.get("id", ""),
                    "sourcePatternId": clip.get("sourcePatternId", ""),
                    "notes": notes,
                    "reason": "materialized source notes from migrated catalog project",
                }
            )
            if len(evidence) >= limit:
                return evidence
    return evidence


def build_context(
    project: dict,
    catalog_index: dict,
    prompt: str,
    section_id: str,
    track_id: str,
    limit: int,
    style: str = "",
    migrated_projects: list[dict] | None = None,
    pitch_classes: list[int] | None = None,
    duration_ticks: list[int] | None = None,
    onset_interval_ticks: list[int] | None = None) -> dict:
    sections = project.get("sections", [])
    tracks = project.get("instrumentRoleTracks", [])
    if not isinstance(sections, list) or not isinstance(tracks, list):
        raise ValueError("project must include sections and instrumentRoleTracks arrays")

    section = require_item(sections, section_id, "section")
    track = require_item(tracks, track_id, "track")
    normalized_tracks = [
        normalized_track_context(candidate)
        for candidate in tracks
        if isinstance(candidate, dict)
    ]
    normalized_target_track = normalized_track_context(track)
    role = track.get("role")
    if not isinstance(role, str) or not role:
        raise ValueError(f"track missing role: {track_id}")
    if track.get("sectionId") != section_id:
        raise ValueError(f"track {track_id} is not in section {section_id}")

    project_summary = load_summarize_project_module().summarize_project(project)
    musical_query = current_track_musical_query(target_clip_notes(project, section_id, track_id))
    query_pitch_classes = pitch_classes if pitch_classes is not None else musical_query["pitchClasses"]
    query_duration_ticks = duration_ticks if duration_ticks is not None else musical_query["durationTicks"]
    query_onset_intervals = onset_interval_ticks if onset_interval_ticks is not None else musical_query["onsetIntervalTicks"]

    return {
        "schemaVersion": "musicgraph-proposal-context/v1",
        "request": {
            "prompt": prompt,
            "sectionId": section_id,
            "trackId": track_id,
            "instrumentRole": role,
        },
        "currentSection": section,
        "targetTrack": normalized_target_track,
        "graph": {
            "rootNode": project.get("songStructure", {}).get("rootNode", {}),
            "subsectionSkeletons": project.get("subsectionSkeletons", []),
            "instrumentRoleTracks": normalized_tracks,
            "canonicalPatterns": project.get("canonicalPatterns", []),
            "patternInstances": project.get("patternInstances", []),
            "patternCollections": project.get("patternCollections", []),
            "sectionFamilies": project.get("sectionFamilies", []),
            "variationFamilies": project.get("variationFamilies", []),
            "callResponseGroups": project.get("callResponseGroups", []),
            "relationships": project.get("relationships", []),
            "primitiveInventory": project_summary.get("primitiveInventory", {}),
            "generationPipeline": project_summary.get("generationPipeline", []),
            "recursiveDecomposition": project_summary.get("recursiveDecomposition", {}),
        },
        "catalog": {
            "source": catalog_index.get("source", "heuristic_exports/index.json"),
            "summary": catalog_summary(catalog_index),
            "facets": catalog_index.get("facets", {}),
            "relevanceHints": relevance_hints(catalog_index, role, section.get("purpose", ""), limit),
            "musicalQuery": musical_query,
            "queryEvidence": catalog_query_evidence(
                catalog_index,
                role,
                section.get("purpose", ""),
                style,
                limit,
                query_pitch_classes,
                query_duration_ticks,
                query_onset_intervals),
            "noteEvidence": collect_note_evidence(migrated_projects or [], role, section.get("purpose", ""), limit),
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--project", default="examples/project-checkpoint.graph.json")
    parser.add_argument(
        "--catalog-index",
        default="heuristic_exports/index.json",
        help="Path to raw heuristic_exports/index.json or normalized musicgraph-catalog/v1 JSON",
    )
    parser.add_argument("--section-id", default="section:a")
    parser.add_argument("--track-id", default="track:bass")
    parser.add_argument("--prompt", default="write a bassline for the current section in the style of MMX")
    parser.add_argument("--style", default="", help="Optional style text to use when ranking catalog query evidence")
    parser.add_argument("--pitch-class", type=int, action="append", default=None)
    parser.add_argument("--duration-tick", type=int, action="append", default=None)
    parser.add_argument("--onset-interval-tick", type=int, action="append", default=None)
    parser.add_argument(
        "--migrated-project",
        action="append",
        default=[],
        help="Optional migrated musicgraph-project/v1 JSON to mine for materialized source-note evidence",
    )
    parser.add_argument("--limit", type=int, default=3)
    args = parser.parse_args()
    for pitch_class in args.pitch_class or []:
        if pitch_class < 0 or pitch_class > 11:
            raise ValueError("--pitch-class must be between 0 and 11")
    for duration_tick in args.duration_tick or []:
        if duration_tick <= 0:
            raise ValueError("--duration-tick must be positive")
    for onset_interval_tick in args.onset_interval_tick or []:
        if onset_interval_tick <= 0:
            raise ValueError("--onset-interval-tick must be positive")

    catalog_path = Path(args.catalog_index)
    catalog_index = load_json(catalog_path)
    if catalog_index.get("schemaVersion") != "musicgraph-catalog/v1":
        catalog_index = load_query_catalog_module().load_catalog(catalog_path)

    context = build_context(
        load_json(Path(args.project)),
        catalog_index,
        args.prompt,
        args.section_id,
        args.track_id,
        args.limit,
        args.style,
        [load_json(Path(path)) for path in args.migrated_project],
        args.pitch_class,
        args.duration_tick,
        args.onset_interval_tick,
    )
    print(json.dumps(context, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
