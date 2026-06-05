#!/usr/bin/env python3
"""Migrate and validate every song in a MusicGraph catalog."""

from __future__ import annotations

import argparse
from collections import Counter
import importlib.util
import json
from pathlib import Path
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[2]
MIGRATOR_PATH = REPO_ROOT / "tools" / "migrate_catalog_song" / "migrate_catalog_song.py"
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


def relationship_counts(project: dict[str, Any]) -> dict[str, int]:
    return dict(sorted(Counter(
        edge.get("type", "unknown")
        for edge in as_list(project.get("relationships"))
        if isinstance(edge, dict)
    ).items()))


def write_project(output_dir: Path, song_id: str, project: dict[str, Any]) -> str:
    output_dir.mkdir(parents=True, exist_ok=True)
    path = output_dir / f"{song_id}.project.json"
    with path.open("w", encoding="utf-8") as handle:
        json.dump(project, handle, indent=2, sort_keys=True)
        handle.write("\n")
    return str(path)


def write_manifest(path: Path, manifest: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, sort_keys=True)
        handle.write("\n")


def migrate_corpus(catalog_path: Path, output_dir: Path | None = None, source_settings_dir: Path | None = None) -> dict[str, Any]:
    migrator = load_module("migrate_catalog_song", MIGRATOR_PATH)
    validator = load_module("validate_project_graph", VALIDATOR_PATH)
    catalog = migrator.load_catalog(catalog_path)

    songs = [song for song in as_list(catalog.get("songs")) if isinstance(song, dict)]
    manifest_songs: list[dict[str, Any]] = []
    aggregate_relationships = Counter()
    aggregate_migrated_counts = Counter()
    total_skipped = 0
    total_materialized_notes = 0

    for song in songs:
        song_id = str(song.get("songId", ""))
        if not song_id:
            continue
        project = migrator.migrate_song(catalog, song_id, source_settings_dir)
        issues = validator.validate_project(project)
        migrated_counts = project.get("migration", {}).get("migratedCounts", {})
        skipped = project.get("migration", {}).get("skippedUncontainedPatternInstanceIds", [])
        counts = relationship_counts(project)
        aggregate_relationships.update(counts)
        aggregate_migrated_counts.update({
            key: int(value)
            for key, value in migrated_counts.items()
            if isinstance(value, int)
        })
        total_skipped += len(skipped) if isinstance(skipped, list) else 0
        total_materialized_notes += int(migrated_counts.get("materializedNotes", 0) or 0)
        output_path = write_project(output_dir, song_id, project) if output_dir is not None else None
        manifest_songs.append(
            {
                "songId": song_id,
                "label": song.get("label", ""),
                "valid": not issues,
                "issues": issues,
                "outputPath": output_path,
                "sourceCounts": project.get("migration", {}).get("sourceCounts", {}),
                "migratedCounts": migrated_counts,
                "relationshipCounts": counts,
                "skippedUncontainedPatternInstanceCount": len(skipped) if isinstance(skipped, list) else 0,
                "materializedNoteCount": int(migrated_counts.get("materializedNotes", 0) or 0),
            }
        )

    return {
        "schemaVersion": "musicgraph-corpus-migration/v1",
        "catalog": str(catalog_path),
        "songCount": len(manifest_songs),
        "validSongCount": sum(1 for song in manifest_songs if song["valid"]),
        "invalidSongCount": sum(1 for song in manifest_songs if not song["valid"]),
        "aggregateMigratedCounts": dict(sorted(aggregate_migrated_counts.items())),
        "aggregateRelationshipCounts": dict(sorted(aggregate_relationships.items())),
        "skippedUncontainedPatternInstanceCount": total_skipped,
        "materializedNoteCount": total_materialized_notes,
        "songs": manifest_songs,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("catalog", nargs="?", default="heuristic_exports/index.json")
    parser.add_argument("--output-dir", default="")
    parser.add_argument("--output-manifest", default="", help="Optional path for writing the migration manifest JSON")
    parser.add_argument("--source-settings-dir", default="", help="Optional user_settings directory for materializing source s_notes into clips")
    args = parser.parse_args()

    manifest = migrate_corpus(
        Path(args.catalog),
        Path(args.output_dir) if args.output_dir else None,
        Path(args.source_settings_dir) if args.source_settings_dir else None,
    )
    if args.output_manifest:
        write_manifest(Path(args.output_manifest), manifest)
    print(json.dumps(manifest, indent=2, sort_keys=True))
    return 0 if manifest["invalidSongCount"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
