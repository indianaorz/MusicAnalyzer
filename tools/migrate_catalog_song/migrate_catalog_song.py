#!/usr/bin/env python3
"""Migrate one read-only catalog song into a MusicGraph project graph artifact."""

from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path
import re
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[2]
QUERY_CATALOG_PATH = REPO_ROOT / "tools" / "query_catalog" / "query_catalog.py"
DEFAULT_TICKS_PER_BEAT = 384.0


def load_query_catalog_module():
    spec = importlib.util.spec_from_file_location("query_catalog", QUERY_CATALOG_PATH)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {QUERY_CATALOG_PATH}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def slug(value: object) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9]+", "-", str(value or "")).strip("-").lower()
    return cleaned or "unnamed"


def as_list(value: object) -> list:
    return value if isinstance(value, list) else []


def as_dict(value: object) -> dict:
    return value if isinstance(value, dict) else {}


def load_catalog(path: Path) -> dict[str, Any]:
    return load_query_catalog_module().load_catalog(path)


def require_song(catalog: dict[str, Any], song_id: str) -> dict[str, Any]:
    for song in as_list(catalog.get("songs")):
        if isinstance(song, dict) and song.get("songId") == song_id:
            return song
    raise ValueError(f"song not found in catalog: {song_id}")


def source_range_to_loop(source_range: object) -> dict[str, float]:
    data = as_dict(source_range)
    start = float(data.get("start", 0) or 0)
    end = float(data.get("end", start + DEFAULT_TICKS_PER_BEAT) or start + DEFAULT_TICKS_PER_BEAT)
    duration = max(DEFAULT_TICKS_PER_BEAT, end - start)
    return {"startBeat": 0.0, "endBeat": round(duration / DEFAULT_TICKS_PER_BEAT, 6)}


def tick_to_beat(value: object, origin_tick: float = 0.0) -> float:
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return round((float(value) - origin_tick) / DEFAULT_TICKS_PER_BEAT, 6)
    return 0.0


def material_role(value: object) -> str:
    allowed = {
        "song_root",
        "new_material",
        "canonical_reuse",
        "repetition",
        "variation",
        "rhythmic_variation",
        "simplification",
        "linked_derivation",
    }
    role = str(value or "new_material")
    return role if role in allowed else "linked_derivation"


def canonical_id(song_id: str, pattern_id: object) -> str:
    return f"canonical:{song_id}:{pattern_id}"


def section_id(song_id: str, source_section_id: object) -> str:
    return f"section:{song_id}:{source_section_id}"


def skeleton_id(song_id: str, source_section_id: object, source_skeleton_id: object) -> str:
    return f"skeleton:{song_id}:{source_section_id}:{source_skeleton_id or 'default'}"


def track_id(song_id: str, source_section_id: object, asset_pattern_id: object, role: object) -> str:
    return f"track:{song_id}:{source_section_id}:{slug(role)}:{asset_pattern_id}"


def materialized_track_id(song_id: str, source_section_id: object, source_pattern_id: object) -> str:
    return f"track:{song_id}:{source_section_id}:materialized-notes:{source_pattern_id}"


def clip_id(track: str) -> str:
    return "clip:" + track.removeprefix("track:")


def edge(edge_id: str, edge_type: str, source_kind: str, source_id: str, target_kind: str, target_id: str,
         order_index: int | None = None, order_path: list[int] | None = None, evidence: str = "catalog_migration") -> dict[str, Any]:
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


def edge_with_metadata(edge_data: dict[str, Any], metadata: dict[str, Any]) -> dict[str, Any]:
    edge_data.update({key: value for key, value in metadata.items() if value is not None})
    return edge_data


def pattern_lookup(song: dict[str, Any]) -> dict[str, dict[str, Any]]:
    return {
        str(pattern.get("id")): pattern
        for pattern in as_list(song.get("patternDetails"))
        if isinstance(pattern, dict) and pattern.get("id")
    }


def instances_by_source(song: dict[str, Any]) -> dict[str, list[dict[str, Any]]]:
    result: dict[str, list[dict[str, Any]]] = {}
    for instance in as_list(song.get("patternInstanceDetails")):
        if not isinstance(instance, dict):
            continue
        source_id = instance.get("sourcePatternId")
        if source_id:
            result.setdefault(str(source_id), []).append(instance)
    return result


def source_note_lookup(song: dict[str, Any], source_settings_dir: Path | None) -> dict[str, list[dict[str, Any]]]:
    if source_settings_dir is None:
        return {}
    result: dict[str, list[dict[str, Any]]] = {}
    for ref in as_list(song.get("sourceSettingsRefs")):
        if not isinstance(ref, dict) or not ref.get("exists"):
            continue
        settings_path = ref.get("settingsPath")
        if not isinstance(settings_path, str) or not settings_path:
            continue
        full_path = source_settings_dir / settings_path
        try:
            with full_path.open("r", encoding="utf-8") as handle:
                settings = json.load(handle)
        except (OSError, json.JSONDecodeError):
            continue
        for pattern in as_list(settings.get("patterns")):
            if not isinstance(pattern, dict) or not isinstance(pattern.get("id"), str):
                continue
            notes = [
                note for note in as_list(pattern.get("s_notes"))
                if isinstance(note, dict) and isinstance(note.get("pitch"), int)
            ]
            if notes:
                result[pattern["id"]] = notes
    return result


def instance_for_asset(instances: dict[str, list[dict[str, Any]]], asset_pattern_id: object, section_pattern_id: object) -> dict[str, Any] | None:
    candidates = instances.get(str(asset_pattern_id), [])
    for candidate in candidates:
        if candidate.get("sectionId") == section_pattern_id:
            return candidate
    return candidates[0] if candidates else None


def migrated_pattern_instance(song_id: str, source_instance: dict[str, Any], order_path: list[int]) -> dict[str, Any]:
    return {
        "id": str(source_instance.get("id")),
        "canonicalPatternId": canonical_id(song_id, source_instance.get("canonicalPatternId")),
        "materialRole": material_role(source_instance.get("materialRole")),
        "orderPath": order_path,
        "sourceOrderPath": as_list(source_instance.get("orderPath")),
        "sourcePatternId": source_instance.get("sourcePatternId", ""),
        "sourceInstanceType": source_instance.get("instanceType", ""),
        "sourceSectionId": source_instance.get("sectionId", ""),
        "sourceRef": source_instance.get("sourceRef", {}),
    }


def build_family_records(song: dict[str, Any]) -> tuple[list[dict[str, Any]], list[dict[str, Any]], list[dict[str, Any]], list[dict[str, Any]]]:
    families = as_dict(song.get("families"))
    section_families = [
        {
            "id": item.get("id", ""),
            "name": ", ".join(str(name) for name in as_list(item.get("sectionNames"))) or item.get("id", ""),
            "purpose": item.get("sectionPurpose", ""),
            "mode": item.get("sectionFamilyMode", ""),
            "sourceSectionPatternIds": as_list(item.get("sectionPatternIds")),
            "sourceSectionSkeletonIds": as_list(item.get("sectionSkeletonIds")),
        }
        for item in as_list(families.get("sectionFamilies"))
        if isinstance(item, dict) and item.get("id")
    ]
    variation_families = [
        {
            "id": item.get("id", ""),
            "name": item.get("name", item.get("id", "")),
            "variationType": item.get("variationType", item.get("type", "")),
            "sourceMemberPatternIds": as_list(item.get("memberPatternIds")),
        }
        for item in as_list(families.get("variationFamilies"))
        if isinstance(item, dict) and item.get("id")
    ]
    call_response_groups = [
        {
            "id": item.get("id", ""),
            "name": item.get("name", item.get("id", "")),
            "sourceMemberPatternIds": as_list(item.get("memberPatternIds")),
        }
        for item in as_list(families.get("callResponseGroups"))
        if isinstance(item, dict) and item.get("id")
    ]
    pattern_collections = [
        {
            "id": item.get("id", ""),
            "name": item.get("name", item.get("id", "")),
            "collectionType": item.get("collectionType", ""),
            "sourcePatternId": item.get("sourcePatternId", ""),
            "sourceMemberPatternIds": as_list(item.get("memberPatternIds")),
        }
        for item in as_list(families.get("collections"))
        if isinstance(item, dict) and item.get("id")
    ]
    return section_families, variation_families, call_response_groups, pattern_collections


def add_catalog_lineage_edges(song_id_value: str, song: dict[str, Any], canonical_ids: set[str], relationships: list[dict[str, Any]]) -> None:
    lineage_types = {"repetition_of", "variation_of", "simplification_of", "rhythmic_variation_of"}
    for source_edge in as_list(song.get("relationshipEdges")):
        if not isinstance(source_edge, dict):
            continue
        edge_type = source_edge.get("edgeType")
        if edge_type not in lineage_types:
            continue
        source_id = canonical_id(song_id_value, source_edge.get("sourceId", ""))
        target_id = canonical_id(song_id_value, source_edge.get("targetId", ""))
        if source_id not in canonical_ids or target_id not in canonical_ids:
            continue
        relationships.append(edge_with_metadata(
            edge(
                f"edge:catalog-lineage:{song_id_value}:{slug(source_edge.get('id'))}",
                str(edge_type),
                "canonical_pattern",
                source_id,
                "canonical_pattern",
                target_id,
                evidence=f"catalog_relationship:{source_edge.get('oldType', edge_type)}",
            ),
            {
                "sourceCatalogEdgeId": source_edge.get("id", ""),
                "oldType": source_edge.get("oldType", ""),
                "scope": source_edge.get("scope", ""),
                "label": source_edge.get("label"),
                "groupId": source_edge.get("groupId"),
                "mode": source_edge.get("mode"),
            },
        ))


def add_family_membership_edges(song_id_value: str, section_ids: set[str], canonical_ids: set[str],
                                section_families: list[dict[str, Any]], variation_families: list[dict[str, Any]],
                                call_response_groups: list[dict[str, Any]], pattern_collections: list[dict[str, Any]],
                                relationships: list[dict[str, Any]]) -> None:
    emitted: set[tuple[str, str, str, str]] = set()

    def add_once(edge_data: dict[str, Any]) -> None:
        key = (
            str(edge_data["sourceKind"]),
            str(edge_data["sourceId"]),
            str(edge_data["targetKind"]),
            str(edge_data["targetId"]),
        )
        if key not in emitted:
            emitted.add(key)
            relationships.append(edge_data)

    for family in section_families:
        family_id = family.get("id", "")
        for source_pattern_id in as_list(family.get("sourceSectionPatternIds")):
            migrated_section_id = section_id(song_id_value, source_pattern_id)
            if migrated_section_id in section_ids:
                add_once(edge(
                    f"edge:section-family:{migrated_section_id}:{family_id}",
                    "belongs_to_family",
                    "section",
                    migrated_section_id,
                    "section_family",
                    str(family_id),
                ))

    for family in variation_families:
        family_id = family.get("id", "")
        for source_pattern_id in as_list(family.get("sourceMemberPatternIds")):
            migrated_pattern_id = canonical_id(song_id_value, source_pattern_id)
            if migrated_pattern_id in canonical_ids:
                add_once(edge(
                    f"edge:variation-family:{migrated_pattern_id}:{family_id}",
                    "belongs_to_family",
                    "canonical_pattern",
                    migrated_pattern_id,
                    "variation_family",
                    str(family_id),
                ))

    for group in call_response_groups:
        group_id = group.get("id", "")
        for source_pattern_id in as_list(group.get("sourceMemberPatternIds")):
            migrated_pattern_id = canonical_id(song_id_value, source_pattern_id)
            if migrated_pattern_id in canonical_ids:
                add_once(edge(
                    f"edge:call-response:{migrated_pattern_id}:{group_id}",
                    "belongs_to_family",
                    "canonical_pattern",
                    migrated_pattern_id,
                    "call_response_group",
                    str(group_id),
                ))

    for collection in pattern_collections:
        collection_id = collection.get("id", "")
        for source_pattern_id in as_list(collection.get("sourceMemberPatternIds")):
            migrated_pattern_id = canonical_id(song_id_value, source_pattern_id)
            if migrated_pattern_id in canonical_ids:
                add_once(edge(
                    f"edge:collection:{migrated_pattern_id}:{collection_id}",
                    "belongs_to_family",
                    "canonical_pattern",
                    migrated_pattern_id,
                    "pattern_collection",
                    str(collection_id),
                ))


def materialized_notes(song_id_value: str, clip_id_value: str, source_pattern_id: object, notes: list[dict[str, Any]], origin_tick: float = 0.0) -> list[dict[str, Any]]:
    result: list[dict[str, Any]] = []
    for index, note in enumerate(notes):
        duration = note.get("duration_ticks", DEFAULT_TICKS_PER_BEAT / 4)
        result.append(
            {
                "id": f"note:{song_id_value}:{source_pattern_id}:{index + 1}",
                "pitch": max(0, min(127, int(note.get("pitch", 60)))),
                "velocity": max(1, min(127, int(note.get("velocity", 96) or 96))),
                "startBeat": tick_to_beat(note.get("start_tick"), origin_tick),
                "durationBeats": max(round(float(duration if isinstance(duration, (int, float)) else DEFAULT_TICKS_PER_BEAT / 4) / DEFAULT_TICKS_PER_BEAT, 6), 0.000001),
                "source": "catalog_s_notes",
                "provenanceIds": [str(source_pattern_id), clip_id_value],
                "sourcePatternId": source_pattern_id,
                "sourceStartTick": note.get("start_tick"),
                "sourceDurationTicks": note.get("duration_ticks"),
                "sourceTrackIndex": note.get("originalTrackIndex"),
            }
        )
    return result


def migrate_song(catalog: dict[str, Any], song_id_value: str, source_settings_dir: Path | None = None) -> dict[str, Any]:
    song = require_song(catalog, song_id_value)
    song_id_value = str(song.get("songId"))
    root_id = f"song-root:{song_id_value}"
    catalog_source_id = f"catalog:{song_id_value}"
    patterns = pattern_lookup(song)
    source_instances = instances_by_source(song)
    notes_by_source_pattern = source_note_lookup(song, source_settings_dir)
    relationships: list[dict[str, Any]] = []
    sections: list[dict[str, Any]] = []
    subsection_skeletons: list[dict[str, Any]] = []
    tracks: list[dict[str, Any]] = []
    clips: list[dict[str, Any]] = []
    pattern_instances: list[dict[str, Any]] = []
    seen_skeletons: set[str] = set()
    seen_tracks: set[str] = set()
    seen_instances: set[str] = set()
    section_instance_paths: dict[str, list[int]] = {}
    skipped_uncontained_instance_ids: list[str] = []
    materialized_note_count = 0
    section_order_by_source: dict[str, int] = {}
    section_next_skeleton_order: dict[str, int] = {}
    materialized_skeleton_order: dict[str, int] = {}
    section_materialized_track_order: dict[str, int] = {}
    section_start_tick_by_source: dict[str, float] = {}

    root_child_edge_ids: list[str] = []
    for section_index, section in enumerate(as_list(song.get("sectionPlans"))):
        if not isinstance(section, dict):
            continue
        src_section_id = section.get("id", "")
        section_order_by_source[str(src_section_id)] = section_index
        section_start_tick_by_source[str(src_section_id)] = float(as_dict(section.get("range")).get("start", 0) or 0)
        new_section_id = section_id(song_id_value, src_section_id)
        root_edge_id = f"edge:contains:{root_id}:{new_section_id}"
        root_child_edge_ids.append(root_edge_id)
        sections.append(
            {
                "id": new_section_id,
                "name": section.get("name", ""),
                "purpose": section.get("sectionPurpose", ""),
                "loop": source_range_to_loop(section.get("range")),
                "sourcePatternId": src_section_id,
                "sourceRangeTicks": section.get("range", {}),
                "loopPolicy": section.get("loopPolicy", ""),
                "sectionFamilyId": section.get("sectionFamilyId", ""),
                "sectionFamilyMode": section.get("sectionFamilyMode", ""),
            }
        )
        relationships.append(edge(root_edge_id, "contains", "complete_song", root_id, "section", new_section_id, section_index, [section_index]))

        manifest = as_dict(section.get("assetManifest"))
        asset_ids = as_list(manifest.get("assetPatternIds"))
        labels = as_list(manifest.get("assetNormalizedLabels")) or as_list(manifest.get("assetLabels"))
        section_skeletons: dict[str, int] = {}
        for asset_index, asset_pattern_id in enumerate(asset_ids):
            source_pattern = patterns.get(str(asset_pattern_id), {})
            source_skeleton = source_pattern.get("subsectionSkeletonId") or section.get("sectionSkeletonId") or "default"
            new_skeleton_id = skeleton_id(song_id_value, src_section_id, source_skeleton)
            if new_skeleton_id not in seen_skeletons:
                seen_skeletons.add(new_skeleton_id)
                skeleton_order = len(section_skeletons)
                section_skeletons[new_skeleton_id] = skeleton_order
                subsection_skeletons.append(
                    {
                        "id": new_skeleton_id,
                        "sectionId": new_section_id,
                        "function": source_pattern.get("subsectionFunction") or "role_layer",
                        "sourceSectionSkeletonId": section.get("sectionSkeletonId", ""),
                        "sourceSubsectionSkeletonId": source_skeleton,
                    }
                )
                relationships.append(edge(
                    f"edge:contains:{new_section_id}:{new_skeleton_id}",
                    "contains",
                    "section",
                    new_section_id,
                    "subsection_skeleton",
                    new_skeleton_id,
                    skeleton_order,
                    [section_index, skeleton_order],
                ))
            elif new_skeleton_id not in section_skeletons:
                section_skeletons[new_skeleton_id] = len(section_skeletons)

            role = labels[asset_index] if asset_index < len(labels) else source_pattern.get("name", "role")
            new_track_id = track_id(song_id_value, src_section_id, asset_pattern_id, role)
            new_clip_id = clip_id(new_track_id)
            if new_track_id not in seen_tracks:
                seen_tracks.add(new_track_id)
                tracks.append(
                    {
                        "id": new_track_id,
                        "sectionId": new_section_id,
                        "role": str(role),
                        "instrumentSlotId": f"instrument:catalog:{song_id_value}:{slug(role)}",
                        "sourcePatternId": asset_pattern_id,
                    }
                )
                skeleton_order = section_skeletons[new_skeleton_id]
                track_order_path = [section_index, skeleton_order, asset_index]
                notes = materialized_notes(
                    song_id_value,
                    new_clip_id,
                    asset_pattern_id,
                    notes_by_source_pattern.get(str(asset_pattern_id), []),
                    section_start_tick_by_source.get(str(src_section_id), 0.0),
                )
                materialized_note_count += len(notes)
                clips.append({"id": new_clip_id, "sectionId": new_section_id, "trackId": new_track_id, "notes": notes, "sourcePatternId": asset_pattern_id})
                relationships.append(edge(
                    f"edge:contains:{new_skeleton_id}:{new_track_id}",
                    "contains",
                    "subsection_skeleton",
                    new_skeleton_id,
                    "instrument_role",
                    new_track_id,
                    asset_index,
                    track_order_path,
                ))
                relationships.append(edge(
                    f"edge:contains:{new_track_id}:{new_clip_id}",
                    "contains",
                    "instrument_role",
                    new_track_id,
                    "clip",
                    new_clip_id,
                    0,
                    track_order_path + [0],
                ))
                for note_index, note in enumerate(notes):
                    relationships.append(edge(
                        f"edge:contains:{new_clip_id}:{note['id']}",
                        "contains",
                        "clip",
                        new_clip_id,
                        "note",
                        note["id"],
                        note_index,
                        track_order_path + [0, note_index],
                    ))

            source_instance = instance_for_asset(source_instances, asset_pattern_id, src_section_id)
            if source_instance and source_instance.get("id") not in seen_instances:
                seen_instances.add(str(source_instance.get("id")))
                instance_id = str(source_instance.get("id"))
                instance_order_path = [section_index, section_skeletons[new_skeleton_id], asset_index, asset_index + 1]
                pattern_instances.append(migrated_pattern_instance(song_id_value, source_instance, instance_order_path))
                relationships.append(edge(
                    f"edge:contains:{new_track_id}:{instance_id}",
                    "contains",
                    "instrument_role",
                    new_track_id,
                    "pattern_instance",
                    instance_id,
                    asset_index + 1,
                    instance_order_path,
                ))

        section_instance_order = len(section_skeletons)
        section_instance_paths[str(src_section_id)] = [section_index, section_instance_order]
        section_next_skeleton_order[str(src_section_id)] = section_instance_order + 1

    for source_instance in as_list(song.get("patternInstanceDetails")):
        if not isinstance(source_instance, dict):
            continue
        instance_id = str(source_instance.get("id", ""))
        if not instance_id or instance_id in seen_instances or source_instance.get("materialRole") == "song_root":
            continue
        seen_instances.add(instance_id)
        if source_instance.get("primitiveType") == "section_container" and source_instance.get("sectionId"):
            migrated_section_id = section_id(song_id_value, source_instance.get("sectionId"))
            instance_order_path = section_instance_paths.get(str(source_instance.get("sectionId")), as_list(source_instance.get("orderPath")))
            pattern_instances.append(migrated_pattern_instance(song_id_value, source_instance, instance_order_path))
            relationships.append(edge(
                f"edge:contains:{migrated_section_id}:{instance_id}",
                "contains",
                "section",
                migrated_section_id,
                "pattern_instance",
                instance_id,
                instance_order_path[-1] if instance_order_path else 0,
                instance_order_path,
            ))
        else:
            source_pattern_id = str(source_instance.get("sourcePatternId", ""))
            source_section_id = str(source_instance.get("sectionId", ""))
            source_notes = notes_by_source_pattern.get(source_pattern_id, [])
            if source_notes and source_section_id in section_order_by_source:
                section_index = section_order_by_source[source_section_id]
                migrated_section_id = section_id(song_id_value, source_section_id)
                materialized_skeleton_id = skeleton_id(song_id_value, source_section_id, "materialized-notes")
                if materialized_skeleton_id not in seen_skeletons:
                    skeleton_order = section_next_skeleton_order.setdefault(source_section_id, 0)
                    materialized_skeleton_order[source_section_id] = skeleton_order
                    seen_skeletons.add(materialized_skeleton_id)
                    subsection_skeletons.append(
                        {
                            "id": materialized_skeleton_id,
                            "sectionId": migrated_section_id,
                            "function": "materialized_notes",
                            "sourceSectionSkeletonId": source_instance.get("sectionSkeletonId", ""),
                            "sourceSubsectionSkeletonId": source_instance.get("subsectionSkeletonId", ""),
                        }
                    )
                    relationships.append(edge(
                        f"edge:contains:{migrated_section_id}:{materialized_skeleton_id}",
                        "contains",
                        "section",
                        migrated_section_id,
                        "subsection_skeleton",
                        materialized_skeleton_id,
                        skeleton_order,
                        [section_index, skeleton_order],
                    ))
                    section_next_skeleton_order[source_section_id] = skeleton_order + 1
                else:
                    skeleton_order = materialized_skeleton_order[source_section_id]

                track_order = section_materialized_track_order.get(source_section_id, 0)
                section_materialized_track_order[source_section_id] = track_order + 1
                source_pattern = patterns.get(source_pattern_id, {})
                role = source_pattern.get("normalizedName") or source_pattern.get("name") or "materialized notes"
                new_track_id = materialized_track_id(song_id_value, source_section_id, source_pattern_id)
                new_clip_id = clip_id(new_track_id)
                track_order_path = [section_index, skeleton_order, track_order]
                tracks.append(
                    {
                        "id": new_track_id,
                        "sectionId": migrated_section_id,
                        "role": str(role),
                        "instrumentSlotId": f"instrument:catalog:{song_id_value}:{slug(role)}",
                        "sourcePatternId": source_pattern_id,
                        "materializedFromSourceNotes": True,
                    }
                )
                notes = materialized_notes(
                    song_id_value,
                    new_clip_id,
                    source_pattern_id,
                    source_notes,
                    section_start_tick_by_source.get(source_section_id, 0.0),
                )
                materialized_note_count += len(notes)
                clips.append({"id": new_clip_id, "sectionId": migrated_section_id, "trackId": new_track_id, "notes": notes, "sourcePatternId": source_pattern_id})
                relationships.append(edge(
                    f"edge:contains:{materialized_skeleton_id}:{new_track_id}",
                    "contains",
                    "subsection_skeleton",
                    materialized_skeleton_id,
                    "instrument_role",
                    new_track_id,
                    track_order,
                    track_order_path,
                ))
                relationships.append(edge(
                    f"edge:contains:{new_track_id}:{new_clip_id}",
                    "contains",
                    "instrument_role",
                    new_track_id,
                    "clip",
                    new_clip_id,
                    0,
                    track_order_path + [0],
                ))
                for note_index, note in enumerate(notes):
                    relationships.append(edge(
                        f"edge:contains:{new_clip_id}:{note['id']}",
                        "contains",
                        "clip",
                        new_clip_id,
                        "note",
                        note["id"],
                        note_index,
                        track_order_path + [0, note_index],
                    ))
                instance_order_path = track_order_path + [1]
                pattern_instances.append(migrated_pattern_instance(song_id_value, source_instance, instance_order_path))
                relationships.append(edge(
                    f"edge:contains:{new_track_id}:{instance_id}",
                    "contains",
                    "instrument_role",
                    new_track_id,
                    "pattern_instance",
                    instance_id,
                    1,
                    instance_order_path,
                ))
            else:
                skipped_uncontained_instance_ids.append(instance_id)

    canonical_patterns = [
        {
            "id": canonical_id(song_id_value, pattern.get("id")),
            "name": pattern.get("name", ""),
            "instrumentRole": pattern.get("normalizedName") or pattern.get("primitiveType") or "catalog_pattern",
            "sourceCatalogId": catalog_source_id,
            "sourcePatternId": pattern.get("id", ""),
            "primitiveType": pattern.get("primitiveType", ""),
            "sectionPurpose": pattern.get("sectionPurpose", ""),
            "subsectionFunction": pattern.get("subsectionFunction", ""),
            "harmonicFingerprint": pattern.get("harmonicFingerprint"),
        }
        for pattern in as_list(song.get("patternDetails"))
        if isinstance(pattern, dict) and pattern.get("id")
    ]
    canonical_ids = {pattern["id"] for pattern in canonical_patterns}

    for instance in pattern_instances:
        relationships.append(edge(
            f"edge:instantiates:{instance['id']}",
            "instantiates",
            "pattern_instance",
            instance["id"],
            "canonical_pattern",
            instance["canonicalPatternId"],
        ))

    for pattern in canonical_patterns:
        relationships.append(edge(
            f"edge:imported:{pattern['id']}",
            "imported_from",
            "canonical_pattern",
            pattern["id"],
            "catalog_source",
            catalog_source_id,
        ))

    section_families, variation_families, call_response_groups, pattern_collections = build_family_records(song)
    add_family_membership_edges(
        song_id_value,
        {section["id"] for section in sections},
        canonical_ids,
        section_families,
        variation_families,
        call_response_groups,
        pattern_collections,
        relationships,
    )
    add_catalog_lineage_edges(song_id_value, song, canonical_ids, relationships)

    return {
        "schemaVersion": "musicgraph-project/v1",
        "projectId": f"project:migrated:{song_id_value}",
        "title": f"Migrated {song.get('label', song_id_value)}",
        "tempoMap": [{"beat": 0.0, "bpm": 120.0}],
        "timeSignatureMap": [{"beat": 0.0, "numerator": 4, "denominator": 4}],
        "keyMap": [{"beat": 0.0, "root": "C", "mode": "major"}],
        "songStructure": {
            "rootNode": {
                "id": root_id,
                "kind": "complete_song",
                "childEdgeIds": root_child_edge_ids,
            }
        },
        "catalogSources": [
            {
                "id": catalog_source_id,
                "path": song.get("path", ""),
                "schemaVersion": catalog.get("sourceSchemaVersion", "heuristic-song-export"),
            }
        ],
        "sections": sections,
        "subsectionSkeletons": subsection_skeletons,
        "instrumentRoleTracks": tracks,
        "clips": clips,
        "canonicalPatterns": canonical_patterns,
        "patternInstances": pattern_instances,
        "patternCollections": pattern_collections,
        "sectionFamilies": section_families,
        "variationFamilies": variation_families,
        "callResponseGroups": call_response_groups,
        "relationships": relationships,
        "migration": {
            "sourceSongId": song_id_value,
            "sourceLabel": song.get("label", ""),
            "sourceCounts": {
                "sections": song.get("sections", 0),
                "patterns": song.get("patterns", 0),
                "patternInstances": song.get("patternInstances", 0),
                "relationships": song.get("relationships", 0),
                "collections": song.get("collections", 0),
            },
            "migratedCounts": {
                "sections": len(sections),
                "subsectionSkeletons": len(subsection_skeletons),
                "instrumentRoleTracks": len(tracks),
                "clips": len(clips),
                "canonicalPatterns": len(canonical_patterns),
                "patternInstances": len(pattern_instances),
                "relationships": len(relationships),
                "materializedNotes": materialized_note_count,
            },
            "skippedUncontainedPatternInstanceIds": skipped_uncontained_instance_ids,
            "ticksPerBeatAssumption": DEFAULT_TICKS_PER_BEAT,
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("catalog", nargs="?", default="heuristic_exports/index.json")
    parser.add_argument("--song-id", required=True)
    parser.add_argument("--source-settings-dir", default="", help="Optional user_settings directory for materializing source s_notes into clips")
    args = parser.parse_args()

    project = migrate_song(
        load_catalog(Path(args.catalog)),
        args.song_id,
        Path(args.source_settings_dir) if args.source_settings_dir else None,
    )
    print(json.dumps(project, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
