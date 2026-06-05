#!/usr/bin/env python3
"""Read the old heuristic export index and print a read-only MusicGraph catalog."""

from __future__ import annotations

import argparse
from collections import Counter
import json
from math import gcd
from pathlib import Path
from typing import Any


FACET_KEYS = {
    "relationshipTypeCounts": "relationshipTypes",
    "collectionTypeCounts": "collectionTypes",
    "materialRoleCounts": "materialRoles",
    "primitiveTypeCounts": "primitiveTypes",
    "sectionPurposeCounts": "sectionPurposes",
    "subsectionFunctionCounts": "subsectionFunctions",
    "loopPolicyCounts": "loopPolicies",
    "containerKindCounts": "containerKinds",
    "sectionFamilyModeCounts": "sectionFamilyModes",
}


def as_int_count_map(value: object) -> dict[str, int]:
    if not isinstance(value, dict):
        return {}
    result: dict[str, int] = {}
    for key, count in value.items():
        if isinstance(key, str):
            result[key] = int(count)
    return result


def as_list(value: object) -> list:
    return value if isinstance(value, list) else []


def as_dict(value: object) -> dict:
    return value if isinstance(value, dict) else {}


def clean_dict(value: dict[str, Any]) -> dict[str, Any]:
    return {key: item for key, item in value.items() if item is not None}


def pattern_notes(pattern: dict) -> list[dict]:
    notes = pattern.get("s_notes")
    if isinstance(notes, list):
        return [note for note in notes if isinstance(note, dict)]
    raw = pattern.get("raw")
    if isinstance(raw, dict):
        notes = raw.get("s_notes")
        if isinstance(notes, list):
            return [note for note in notes if isinstance(note, dict)]
    return []


def harmonic_fingerprint(pattern: dict) -> dict[str, Any] | None:
    notes = pattern_notes(pattern)
    if not notes:
        return None

    pitch_classes = [0 for _ in range(12)]
    duration_weighted = [0 for _ in range(12)]
    pitches: list[int] = []
    for note in notes:
        pitch = note.get("pitch")
        if not isinstance(pitch, int):
            continue
        pitch_class = pitch % 12
        duration = note.get("duration_ticks")
        duration_ticks = int(duration) if isinstance(duration, int) and duration > 0 else 1
        pitches.append(pitch)
        pitch_classes[pitch_class] += 1
        duration_weighted[pitch_class] += duration_ticks

    if not pitches:
        return None

    strongest = max(range(12), key=lambda pc: (duration_weighted[pc], pitch_classes[pc], -pc))
    return {
        "noteCount": len(pitches),
        "pitchRange": {"low": min(pitches), "high": max(pitches)},
        "bassPitchClass": min(pitches) % 12,
        "strongestPitchClass": strongest,
        "uniquePitchClasses": [pc for pc, count in enumerate(pitch_classes) if count > 0],
        "pitchClassCounts": pitch_classes,
        "durationWeightedPitchClassCounts": duration_weighted,
    }


def rhythmic_fingerprint(pattern: dict) -> dict[str, Any] | None:
    notes = pattern_notes(pattern)
    timed_notes: list[tuple[int, int]] = []
    for note in notes:
        start_tick = note.get("start_tick")
        duration_ticks = note.get("duration_ticks")
        if not isinstance(start_tick, int) or not isinstance(duration_ticks, int) or duration_ticks <= 0:
            continue
        timed_notes.append((start_tick, duration_ticks))

    if not timed_notes:
        return None

    timed_notes.sort()
    starts = [start for start, _duration in timed_notes]
    durations = [duration for _start, duration in timed_notes]
    intervals = [
        next_start - start
        for start, next_start in zip(starts, starts[1:])
        if next_start > start
    ]
    grid_values = durations + intervals
    smallest_grid = 0
    for value in grid_values:
        smallest_grid = value if smallest_grid == 0 else gcd(smallest_grid, value)

    return {
        "noteCount": len(timed_notes),
        "spanTicks": max(start + duration for start, duration in timed_notes) - min(starts),
        "totalDurationTicks": sum(durations),
        "smallestGridTicks": smallest_grid,
        "uniqueDurationTicks": sorted(set(durations)),
        "durationTickCounts": {str(duration): count for duration, count in sorted(Counter(durations).items())},
        "onsetIntervalTicks": sorted(set(intervals)),
    }


def selected_pattern_fields(pattern: dict) -> dict:
    return clean_dict(
        {
            "id": pattern.get("id", ""),
            "name": pattern.get("name", ""),
            "normalizedName": pattern.get("normalizedName", ""),
            "primitiveType": pattern.get("primitiveType"),
            "containerKind": pattern.get("containerKind"),
            "sectionPurpose": pattern.get("sectionPurpose"),
            "subsectionFunction": pattern.get("subsectionFunction"),
            "loopPolicy": pattern.get("loopPolicy"),
            "sectionFamilyId": pattern.get("sectionFamilyId"),
            "sectionFamilyMode": pattern.get("sectionFamilyMode"),
            "sectionSkeletonId": pattern.get("sectionSkeletonId"),
            "subsectionSkeletonId": pattern.get("subsectionSkeletonId"),
            "variationFamilyId": pattern.get("variationFamilyId"),
            "callResponseGroupId": pattern.get("callResponseGroupId"),
            "reductionLineage": pattern.get("reductionLineage", []),
            "orderedChildPatternIds": pattern.get("orderedChildPatternIds", []),
            "range": pattern.get("range"),
            "instruments": pattern.get("instruments", []),
            "sourceOrder": pattern.get("sourceOrder"),
            "sourceRef": pattern.get("sourceRef"),
            "harmonicFingerprint": harmonic_fingerprint(pattern),
            "rhythmicFingerprint": rhythmic_fingerprint(pattern),
        }
    )


def selected_pattern_instance_fields(instance: dict) -> dict:
    return clean_dict(
        {
            "id": instance.get("id", ""),
            "songId": instance.get("songId", ""),
            "sourcePatternId": instance.get("sourcePatternId", ""),
            "canonicalPatternId": instance.get("canonicalPatternId", ""),
            "parentInstanceId": instance.get("parentInstanceId"),
            "childInstanceIds": as_list(instance.get("childInstanceIds")),
            "orderIndex": instance.get("orderIndex"),
            "orderPath": as_list(instance.get("orderPath")),
            "depth": instance.get("depth"),
            "instanceType": instance.get("instanceType"),
            "materialRole": instance.get("materialRole"),
            "primitiveType": instance.get("primitiveType"),
            "sectionId": instance.get("sectionId"),
            "sectionFamilyId": instance.get("sectionFamilyId"),
            "sectionFamilyMode": instance.get("sectionFamilyMode"),
            "sectionPurpose": instance.get("sectionPurpose"),
            "sectionSkeletonId": instance.get("sectionSkeletonId"),
            "subsectionRootId": instance.get("subsectionRootId"),
            "subsectionSkeletonId": instance.get("subsectionSkeletonId"),
            "subsectionFunction": instance.get("subsectionFunction"),
            "loopPolicy": instance.get("loopPolicy"),
            "containerKind": instance.get("containerKind"),
            "variationFamilyId": instance.get("variationFamilyId"),
            "callResponseGroupId": instance.get("callResponseGroupId"),
            "reductionLineage": as_list(instance.get("reductionLineage")),
            "range": instance.get("range"),
            "mode": instance.get("mode"),
            "instrumentCount": instance.get("instrumentCount"),
            "instruments": as_list(instance.get("instruments")),
            "sourceRef": instance.get("sourceRef"),
        }
    )


def catalog_edge_type(old_type: str) -> str:
    return {
        "parent_child": "contains",
        "repetition": "repetition_of",
        "variation": "variation_of",
        "rhythmic_variation": "rhythmic_variation_of",
        "section_family": "belongs_to_family",
        "call_response": "belongs_to_family",
    }.get(old_type, old_type or "unknown")


def selected_relationship_fields(relationship: dict, index: int) -> dict:
    old_type = str(relationship.get("type", "unknown"))
    return clean_dict(
        {
            "id": f"catalog-edge:{index + 1}",
            "sourceKind": "catalog_pattern",
            "sourceId": relationship.get("from", ""),
            "targetKind": "catalog_pattern",
            "targetId": relationship.get("to", ""),
            "edgeType": catalog_edge_type(old_type),
            "oldType": old_type,
            "scope": relationship.get("scope", ""),
            "label": relationship.get("label"),
            "groupId": relationship.get("groupId"),
            "mode": relationship.get("mode"),
        }
    )


def source_settings_refs(song_data: dict, user_settings_dir: Path, warnings: list[str]) -> list[dict]:
    settings_paths: set[str] = set()
    for pattern in as_list(song_data.get("patterns")):
        if not isinstance(pattern, dict):
            continue
        source_ref = pattern.get("sourceRef")
        if not isinstance(source_ref, dict):
            continue
        settings_path = source_ref.get("settingsPath")
        if isinstance(settings_path, str) and settings_path:
            settings_paths.add(settings_path)

    refs: list[dict] = []
    for settings_path in sorted(settings_paths):
        full_path = user_settings_dir / settings_path
        ref: dict[str, Any] = {
            "settingsPath": settings_path,
            "exists": full_path.exists(),
        }
        if full_path.exists():
            try:
                with full_path.open("r", encoding="utf-8") as handle:
                    settings_data = json.load(handle)
            except (OSError, json.JSONDecodeError) as exc:
                warnings.append(f"could not read user_settings/{settings_path}: {exc}")
            else:
                patterns = settings_data.get("patterns", [])
                ref.update(
                    clean_dict(
                        {
                            "title": settings_data.get("title", ""),
                            "root": settings_data.get("root"),
                            "scale": settings_data.get("scale"),
                            "copyMode": settings_data.get("copyMode"),
                            "snapMode": settings_data.get("snapMode"),
                            "patternCount": len(patterns) if isinstance(patterns, list) else 0,
                        }
                    )
                )
        else:
            warnings.append(f"missing user_settings/{settings_path}")
        refs.append(ref)
    return refs


def build_sections(song_data: dict, section_ids: list[str], patterns_by_id: dict[str, dict]) -> list[dict]:
    manifests_by_section = {
        manifest.get("sectionPatternId"): manifest
        for manifest in as_list(song_data.get("sectionAssetManifests"))
        if isinstance(manifest, dict)
    }

    sections: list[dict] = []
    for order_index, section_id in enumerate(section_ids):
        pattern = patterns_by_id.get(section_id)
        if not isinstance(pattern, dict):
            continue
        section = selected_pattern_fields(pattern)
        section["orderIndex"] = order_index
        manifest = manifests_by_section.get(section_id)
        if isinstance(manifest, dict):
            section["assetManifest"] = {
                "assetCount": int(manifest.get("assetCount", 0)),
                "assetPatternIds": as_list(manifest.get("assetPatternIds")),
                "assetLabels": as_list(manifest.get("assetLabels")),
                "assetNormalizedLabels": as_list(manifest.get("assetNormalizedLabels")),
                "loopAssetCount": int(manifest.get("loopAssetCount", 0)),
                "fillAssetCount": int(manifest.get("fillAssetCount", 0)),
                "callResponseAssetCount": int(manifest.get("callResponseAssetCount", 0)),
                "motifAssetCount": int(manifest.get("motifAssetCount", 0)),
            }
        sections.append(section)
    return sections


def collect_role_assets(sections: list[dict]) -> dict[str, list[dict]]:
    assets_by_label: dict[str, list[dict]] = {}
    for section in sections:
        manifest = as_dict(section.get("assetManifest"))
        ids = as_list(manifest.get("assetPatternIds"))
        labels = as_list(manifest.get("assetLabels"))
        normalized_labels = as_list(manifest.get("assetNormalizedLabels"))
        for index, pattern_id in enumerate(ids):
            label = labels[index] if index < len(labels) else ""
            normalized = normalized_labels[index] if index < len(normalized_labels) else str(label).lower()
            key = str(normalized)
            assets_by_label.setdefault(key, []).append(
                {
                    "sectionPatternId": section.get("id", ""),
                    "sectionName": section.get("name", ""),
                    "sectionPurpose": section.get("sectionPurpose", ""),
                    "assetPatternId": pattern_id,
                    "assetLabel": label,
                    "assetNormalizedLabel": normalized,
                }
            )
    return dict(sorted(assets_by_label.items()))


def summarize_relationships(song_data: dict) -> dict[str, int]:
    return dict(sorted(Counter(
        rel.get("type", "unknown")
        for rel in as_list(song_data.get("relationships"))
        if isinstance(rel, dict)
    ).items()))


def summarize_families(song_data: dict) -> dict:
    section_families = as_list(song_data.get("sectionFamilies"))
    variation_families = as_list(song_data.get("variationFamilies"))
    call_response_groups = as_list(song_data.get("callResponseGroups"))
    collections = as_list(song_data.get("collectionCandidates"))
    return {
        "sectionFamilies": [
            clean_dict(
                {
                    "id": item.get("id", ""),
                    "sectionPatternIds": as_list(item.get("sectionPatternIds")),
                    "sectionNames": as_list(item.get("sectionNames")),
                    "sectionFamilyMode": item.get("sectionFamilyMode"),
                    "sectionPurpose": item.get("sectionPurpose"),
                    "sectionSkeletonIds": as_list(item.get("sectionSkeletonIds")),
                }
            )
            for item in section_families
            if isinstance(item, dict)
        ],
        "variationFamilies": variation_families,
        "callResponseGroups": call_response_groups,
        "collections": [
            clean_dict(
                {
                    "id": item.get("id", ""),
                    "name": item.get("name", ""),
                    "sourcePatternId": item.get("sourcePatternId"),
                    "parentPatternId": item.get("parentPatternId"),
                    "memberPatternIds": as_list(item.get("memberPatternIds")),
                    "collectionType": item.get("collectionType"),
                }
            )
            for item in collections
            if isinstance(item, dict)
        ],
    }


def load_catalog(index_path: Path) -> dict:
    with index_path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)

    cards = data.get("summaryCards", {})
    warnings = []
    required = {
        "songCount": "songs",
        "patternCount": "patterns",
        "patternInstanceCount": "patternInstances",
        "relationshipCount": "relationships",
        "collectionCount": "collections",
    }

    summary = {}
    for old_key, new_key in required.items():
        value = cards.get(old_key)
        if value is None:
            warnings.append(f"missing summaryCards.{old_key}")
            value = 0
        summary[new_key] = int(value)

    facets = {
        new_key: as_int_count_map(data.get(old_key))
        for old_key, new_key in FACET_KEYS.items()
    }

    section_count = 0
    songs = []
    for item in data.get("items", []):
        song_path = item.get("path")
        if not song_path:
            warnings.append("index item missing path for section count")
            continue
        full_song_path = index_path.parent / song_path
        try:
            with full_song_path.open("r", encoding="utf-8") as song_handle:
                song_data = json.load(song_handle)
        except OSError as exc:
            warnings.append(f"could not read {song_path}: {exc}")
            continue
        section_ids = song_data.get("songPlan", {}).get("sectionPatternIds")
        if not isinstance(section_ids, list):
            warnings.append(f"{song_path} missing songPlan.sectionPatternIds")
            continue
        section_count += len(section_ids)

        patterns_by_id = {
            pattern.get("id"): pattern
            for pattern in song_data.get("patterns", [])
            if isinstance(pattern, dict) and isinstance(pattern.get("id"), str)
        }
        sections = build_sections(song_data, section_ids, patterns_by_id)
        section_purposes = Counter()
        subsection_functions = Counter()
        loop_policies = Counter()
        for section in sections:
            for field, counter in (("sectionPurpose", section_purposes), ("loopPolicy", loop_policies)):
                value = section.get(field)
                if isinstance(value, str) and value:
                    counter[value] += 1
        for pattern in patterns_by_id.values():
            for field, counter in (("subsectionFunction", subsection_functions),):
                value = pattern.get(field)
                if isinstance(value, str) and value:
                    counter[value] += 1

        pattern_details = [
            selected_pattern_fields(pattern)
            for pattern in as_list(song_data.get("patterns"))
            if isinstance(pattern, dict)
        ]
        pattern_instance_details = [
            selected_pattern_instance_fields(instance)
            for instance in as_list(song_data.get("patternInstances"))
            if isinstance(instance, dict)
        ]
        relationship_edges = [
            selected_relationship_fields(relationship, index)
            for index, relationship in enumerate(as_list(song_data.get("relationships")))
            if isinstance(relationship, dict)
        ]

        songs.append(
            {
                "songId": item.get("songId", ""),
                "label": item.get("label", ""),
                "path": song_path,
                "sourcePath": item.get("sourcePath", ""),
                "sections": len(section_ids),
                "patterns": int(item.get("patternCount", 0)),
                "patternInstances": int(item.get("patternInstanceCount", 0)),
                "relationships": int(item.get("relationshipCount", 0)),
                "collections": int(item.get("collectionCount", 0)),
                "sectionPurposes": dict(sorted(section_purposes.items())),
                "subsectionFunctions": dict(sorted(subsection_functions.items())),
                "loopPolicies": dict(sorted(loop_policies.items())),
                "sectionPlans": sections,
                "roleAssets": collect_role_assets(sections),
                "relationshipsByType": summarize_relationships(song_data),
                "families": summarize_families(song_data),
                "patternDetails": pattern_details,
                "patternInstanceDetails": pattern_instance_details,
                "relationshipEdges": relationship_edges,
                "sourceSettingsRefs": source_settings_refs(song_data, index_path.parent.parent / "user_settings", warnings),
            }
        )
    summary["sections"] = section_count

    return {
        "schemaVersion": "musicgraph-catalog/v1",
        "source": str(index_path),
        "sourceSchemaVersion": data.get("schemaVersion"),
        "summary": summary,
        "facets": facets,
        "songs": songs,
        "labelVariantGroups": data.get("labelVariantGroups", []),
        "warnings": warnings,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "index",
        nargs="?",
        default="heuristic_exports/index.json",
        help="Path to old heuristic_exports/index.json",
    )
    args = parser.parse_args()

    result = load_catalog(Path(args.index))
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
