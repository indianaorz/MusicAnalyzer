#!/usr/bin/env python3
"""Validate a musicgraph-corpus-migration/v1 manifest artifact."""

from __future__ import annotations

import argparse
from collections import Counter
import importlib.util
import json
from pathlib import Path
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[2]
PROJECT_VALIDATOR_PATH = REPO_ROOT / "tools" / "validate_project_graph" / "validate_project_graph.py"


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def as_list(value: object) -> list:
    return value if isinstance(value, list) else []


def as_dict(value: object) -> dict[str, Any]:
    return value if isinstance(value, dict) else {}


def load_json(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def int_value(value: object, field: str, issues: list[str]) -> int:
    if isinstance(value, int) and not isinstance(value, bool):
        return value
    issues.append(f"{field} must be an integer")
    return 0


def validate_count_map(
    actual: object,
    expected: Counter,
    field: str,
    issues: list[str]) -> None:
    actual_map = as_dict(actual)
    if not isinstance(actual, dict):
        issues.append(f"{field} must be an object")
        return

    normalized_actual: dict[str, int] = {}
    for key, value in actual_map.items():
        if isinstance(value, int) and not isinstance(value, bool):
            normalized_actual[str(key)] = value
        else:
            issues.append(f"{field}.{key} must be an integer")

    expected_map = dict(sorted(expected.items()))
    if normalized_actual != expected_map:
        issues.append(f"{field} must equal sum of per-song counts")


def resolve_output_path(manifest_path: Path, output_path: object) -> Path | None:
    if not isinstance(output_path, str) or not output_path:
        return None
    path = Path(output_path)
    if not path.is_absolute():
        path = manifest_path.parent / path
    return path


def validate_manifest(
    manifest: dict[str, Any],
    manifest_path: Path | None = None,
    verify_output_projects: bool = False) -> list[str]:
    issues: list[str] = []
    if manifest.get("schemaVersion") != "musicgraph-corpus-migration/v1":
        issues.append("schemaVersion must be musicgraph-corpus-migration/v1")

    songs = [song for song in as_list(manifest.get("songs")) if isinstance(song, dict)]
    song_count = int_value(manifest.get("songCount"), "songCount", issues)
    valid_song_count = int_value(manifest.get("validSongCount"), "validSongCount", issues)
    invalid_song_count = int_value(manifest.get("invalidSongCount"), "invalidSongCount", issues)
    skipped_count = int_value(
        manifest.get("skippedUncontainedPatternInstanceCount"),
        "skippedUncontainedPatternInstanceCount",
        issues,
    )
    materialized_note_count = int_value(manifest.get("materializedNoteCount"), "materializedNoteCount", issues)

    if song_count != len(songs):
        issues.append("songCount must equal songs length")
    if valid_song_count != sum(1 for song in songs if song.get("valid") is True):
        issues.append("validSongCount must equal valid song entries")
    if invalid_song_count != sum(1 for song in songs if song.get("valid") is not True):
        issues.append("invalidSongCount must equal invalid song entries")
    if valid_song_count + invalid_song_count != song_count:
        issues.append("validSongCount plus invalidSongCount must equal songCount")

    aggregate_migrated = Counter()
    aggregate_relationships = Counter()
    aggregate_skipped = 0
    aggregate_materialized = 0
    seen_song_ids: set[str] = set()

    project_validator = None
    if verify_output_projects:
        project_validator = load_module("validate_project_graph", PROJECT_VALIDATOR_PATH)

    for index, song in enumerate(songs):
        prefix = f"songs[{index}]"
        song_id = song.get("songId")
        if not isinstance(song_id, str) or not song_id:
            issues.append(f"{prefix}.songId is required")
        elif song_id in seen_song_ids:
            issues.append(f"duplicate songId: {song_id}")
        else:
            seen_song_ids.add(song_id)

        song_issues = as_list(song.get("issues"))
        valid = song.get("valid")
        if not isinstance(valid, bool):
            issues.append(f"{prefix}.valid must be boolean")
        elif valid == bool(song_issues):
            issues.append(f"{prefix}.valid must be false when issues are present")

        migrated_counts = as_dict(song.get("migratedCounts"))
        for key, value in migrated_counts.items():
            if isinstance(value, int) and not isinstance(value, bool):
                aggregate_migrated[str(key)] += value
            else:
                issues.append(f"{prefix}.migratedCounts.{key} must be an integer")

        relationship_counts = as_dict(song.get("relationshipCounts"))
        for key, value in relationship_counts.items():
            if isinstance(value, int) and not isinstance(value, bool):
                aggregate_relationships[str(key)] += value
            else:
                issues.append(f"{prefix}.relationshipCounts.{key} must be an integer")

        song_skipped = int_value(
            song.get("skippedUncontainedPatternInstanceCount"),
            f"{prefix}.skippedUncontainedPatternInstanceCount",
            issues,
        )
        song_materialized = int_value(song.get("materializedNoteCount"), f"{prefix}.materializedNoteCount", issues)
        aggregate_skipped += song_skipped
        aggregate_materialized += song_materialized
        if migrated_counts.get("materializedNotes", 0) != song_materialized:
            issues.append(f"{prefix}.materializedNoteCount must match migratedCounts.materializedNotes")

        if verify_output_projects:
            project_path = resolve_output_path(manifest_path or Path.cwd(), song.get("outputPath"))
            if project_path is None:
                issues.append(f"{prefix}.outputPath is required when verifying output projects")
                continue
            try:
                project = load_json(project_path)
            except (OSError, ValueError, json.JSONDecodeError) as error:
                issues.append(f"{prefix}.outputPath could not be read: {error}")
                continue
            if isinstance(song_id, str) and project.get("projectId") != f"project:migrated:{song_id}":
                issues.append(f"{prefix}.outputPath projectId must match songId")
            project_issues = project_validator.validate_project(project)
            if project_issues:
                issues.append(f"{prefix}.outputPath project graph is invalid: {project_issues[0]}")

    validate_count_map(manifest.get("aggregateMigratedCounts"), aggregate_migrated, "aggregateMigratedCounts", issues)
    validate_count_map(manifest.get("aggregateRelationshipCounts"), aggregate_relationships, "aggregateRelationshipCounts", issues)
    if skipped_count != aggregate_skipped:
        issues.append("skippedUncontainedPatternInstanceCount must equal sum of per-song skipped counts")
    if materialized_note_count != aggregate_materialized:
        issues.append("materializedNoteCount must equal sum of per-song materialized note counts")

    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("manifest")
    parser.add_argument("--verify-output-projects", action="store_true")
    args = parser.parse_args()

    manifest_path = Path(args.manifest)
    try:
        manifest = load_json(manifest_path)
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: {error}")
        return 1

    issues = validate_manifest(manifest, manifest_path, args.verify_output_projects)
    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1
    print("corpus migration manifest valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
