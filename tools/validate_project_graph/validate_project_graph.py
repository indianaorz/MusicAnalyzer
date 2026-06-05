#!/usr/bin/env python3
"""Validate a musicgraph-project/v1 JSON graph artifact."""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
from typing import Any


ENDPOINT_ARRAYS = {
    "catalog_source": "catalogSources",
    "section": "sections",
    "subsection_skeleton": "subsectionSkeletons",
    "instrument_role": "instrumentRoleTracks",
    "clip": "clips",
    "canonical_pattern": "canonicalPatterns",
    "pattern_instance": "patternInstances",
    "pattern_collection": "patternCollections",
    "section_family": "sectionFamilies",
    "variation_family": "variationFamilies",
    "call_response_group": "callResponseGroups",
}


ALLOWED_CONTAINS = {
    ("song", "complete_song"),
    ("complete_song", "section"),
    ("section", "subsection_skeleton"),
    ("section", "instrument_role"),
    ("section", "clip"),
    ("section", "pattern_instance"),
    ("subsection_skeleton", "instrument_role"),
    ("subsection_skeleton", "clip"),
    ("instrument_role", "clip"),
    ("instrument_role", "pattern_instance"),
    ("instrument_role", "note"),
    ("clip", "note"),
    ("canonical_pattern", "note"),
    ("pattern_instance", "note"),
    ("pattern_collection", "canonical_pattern"),
    ("pattern_collection", "pattern_instance"),
}


ALLOWED_EDGE_TYPES = {
    "contains",
    "instantiates",
    "repetition_of",
    "variation_of",
    "simplification_of",
    "rhythmic_variation_of",
    "belongs_to_family",
    "derived_from_proposal",
    "imported_from",
}


LINEAGE_TYPES = {"repetition_of", "variation_of", "simplification_of", "rhythmic_variation_of"}


PATTERN_LIKE_ENDPOINTS = {"canonical_pattern", "pattern_instance"}


IMPORTABLE_ENDPOINTS = {
    "song",
    "complete_song",
    "section",
    "subsection_skeleton",
    "instrument_role",
    "clip",
    "canonical_pattern",
    "pattern_instance",
    "section_family",
    "variation_family",
    "call_response_group",
    "pattern_collection",
    "note",
}


DERIVED_FROM_PROPOSAL_SOURCES = {"note", "clip", "pattern_instance", "canonical_pattern"}


def as_list(value: object) -> list:
    return value if isinstance(value, list) else []


def load_json(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def endpoint_ids(project: dict[str, Any]) -> set[tuple[str, str]]:
    endpoints: set[tuple[str, str]] = set()
    if isinstance(project.get("projectId"), str):
        endpoints.add(("song", project["projectId"]))
    root = project.get("songStructure", {}).get("rootNode", {})
    if isinstance(root, dict) and isinstance(root.get("id"), str):
        endpoints.add(("complete_song", root["id"]))

    for kind, array_name in ENDPOINT_ARRAYS.items():
        for item in as_list(project.get(array_name)):
            if isinstance(item, dict) and isinstance(item.get("id"), str):
                endpoints.add((kind, item["id"]))
            if kind == "clip":
                for note in as_list(item.get("notes")):
                    if isinstance(note, dict) and isinstance(note.get("id"), str):
                        endpoints.add(("note", note["id"]))
    for proposal in as_list(project.get("proposals")):
        if isinstance(proposal, dict):
            proposal_id = proposal.get("id", proposal.get("proposalId"))
            if isinstance(proposal_id, str):
                endpoints.add(("proposal", proposal_id))
    return endpoints


def collect_duplicate_ids(project: dict[str, Any]) -> list[str]:
    seen: dict[tuple[str, str], int] = {}
    for kind, array_name in ENDPOINT_ARRAYS.items():
        for item in as_list(project.get(array_name)):
            if isinstance(item, dict) and isinstance(item.get("id"), str):
                key = (kind, item["id"])
                seen[key] = seen.get(key, 0) + 1
    for item in as_list(project.get("rawPerformanceEvents")):
        if isinstance(item, dict) and isinstance(item.get("id"), str):
            key = ("raw_performance_event", item["id"])
            seen[key] = seen.get(key, 0) + 1
    for item in as_list(project.get("proposals")):
        if isinstance(item, dict):
            proposal_id = item.get("id", item.get("proposalId"))
            if isinstance(proposal_id, str):
                key = ("proposal", proposal_id)
                seen[key] = seen.get(key, 0) + 1
    return [f"{kind}:{item_id}" for (kind, item_id), count in sorted(seen.items()) if count > 1]


def parent_paths(relationships: list[dict[str, Any]], root_id: str) -> dict[str, list[int]]:
    paths = {root_id: []}
    changed = True
    while changed:
        changed = False
        for edge in relationships:
            if edge.get("type") != "contains":
                continue
            source_id = edge.get("sourceId")
            target_id = edge.get("targetId")
            order_path = edge.get("orderPath")
            if isinstance(source_id, str) and isinstance(target_id, str) and isinstance(order_path, list) and source_id in paths and target_id not in paths:
                paths[target_id] = order_path
                changed = True
    return paths


def is_finite_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(float(value))


def validate_ordered_beats(prefix: str, items: list[dict[str, Any]], issues: list[str]) -> None:
    previous_beat: float | None = None
    for index, item in enumerate(items):
        beat = item.get("beat")
        if not is_finite_number(beat) or float(beat) < 0.0:
            issues.append(f"{prefix}[{index}].beat must be a finite non-negative number")
            continue
        beat_value = float(beat)
        if index == 0 and beat_value != 0.0:
            issues.append(f"{prefix}[0].beat must be 0")
        if previous_beat is not None and beat_value <= previous_beat:
            issues.append(f"{prefix}[{index}].beat must be greater than the previous entry")
        previous_beat = beat_value


def validate_timing_maps(project: dict[str, Any], issues: list[str]) -> None:
    tempo_values = as_list(project.get("tempoMap"))
    for index, item in enumerate(tempo_values):
        if not isinstance(item, dict):
            issues.append(f"tempoMap[{index}] must be an object")
    tempo_items = [item for item in tempo_values if isinstance(item, dict)]
    if not tempo_items:
        issues.append("tempoMap must contain at least one entry")
    validate_ordered_beats("tempoMap", tempo_items, issues)
    for index, tempo in enumerate(tempo_items):
        bpm = tempo.get("bpm")
        if not is_finite_number(bpm) or float(bpm) <= 0.0:
            issues.append(f"tempoMap[{index}].bpm must be a finite positive number")

    signature_values = as_list(project.get("timeSignatureMap"))
    for index, item in enumerate(signature_values):
        if not isinstance(item, dict):
            issues.append(f"timeSignatureMap[{index}] must be an object")
    signature_items = [item for item in signature_values if isinstance(item, dict)]
    if not signature_items:
        issues.append("timeSignatureMap must contain at least one entry")
    validate_ordered_beats("timeSignatureMap", signature_items, issues)
    for index, signature in enumerate(signature_items):
        numerator = signature.get("numerator")
        denominator = signature.get("denominator")
        denominator_power_of_two = isinstance(denominator, int) and not isinstance(denominator, bool) and denominator > 0 and (denominator & (denominator - 1)) == 0
        if not isinstance(numerator, int) or isinstance(numerator, bool) or numerator <= 0 or numerator > 255:
            issues.append(f"timeSignatureMap[{index}].numerator must be 1..255")
        if not denominator_power_of_two:
            issues.append(f"timeSignatureMap[{index}].denominator must be a positive power of two")

    key_values = as_list(project.get("keyMap"))
    for index, item in enumerate(key_values):
        if not isinstance(item, dict):
            issues.append(f"keyMap[{index}] must be an object")
    key_items = [item for item in key_values if isinstance(item, dict)]
    if not key_items:
        issues.append("keyMap must contain at least one entry")
    validate_ordered_beats("keyMap", key_items, issues)
    for index, key in enumerate(key_items):
        if not isinstance(key.get("root"), str) or not key.get("root"):
            issues.append(f"keyMap[{index}].root must be a non-empty string")
        if not isinstance(key.get("mode"), str) or not key.get("mode"):
            issues.append(f"keyMap[{index}].mode must be a non-empty string")


def items_by_id(project: dict[str, Any], array_name: str) -> dict[str, dict[str, Any]]:
    return {
        item["id"]: item
        for item in as_list(project.get(array_name))
        if isinstance(item, dict) and isinstance(item.get("id"), str)
    }


def contains_edge_exists(relationships: list[dict[str, Any]], source_kind: str, source_id: str, target_kind: str, target_id: str) -> bool:
    return any(
        edge.get("type") == "contains"
        and edge.get("sourceKind") == source_kind
        and edge.get("sourceId") == source_id
        and edge.get("targetKind") == target_kind
        and edge.get("targetId") == target_id
        for edge in relationships
    )


def can_belong_to_family(source_kind: object, target_kind: object) -> bool:
    if source_kind == "section":
        return target_kind == "section_family"
    if source_kind == "subsection_skeleton":
        return target_kind in {"section_family", "variation_family", "call_response_group"}
    if source_kind in PATTERN_LIKE_ENDPOINTS:
        return target_kind in {"variation_family", "call_response_group", "pattern_collection"}
    return False


def validate_core_entities(project: dict[str, Any], relationships: list[dict[str, Any]], issues: list[str]) -> None:
    sections = items_by_id(project, "sections")
    skeletons = items_by_id(project, "subsectionSkeletons")
    tracks = items_by_id(project, "instrumentRoleTracks")
    clips = items_by_id(project, "clips")
    project_note_ids: set[str] = set()

    for index, section in enumerate(as_list(project.get("sections"))):
        if not isinstance(section, dict):
            issues.append(f"sections[{index}] must be an object")
            continue
        if not isinstance(section.get("id"), str) or not section.get("id"):
            issues.append(f"sections[{index}].id is required")
        loop = section.get("loop")
        if not isinstance(loop, dict):
            issues.append(f"sections[{index}].loop must be an object")
            continue
        start = loop.get("startBeat")
        end = loop.get("endBeat")
        if not is_finite_number(start) or not is_finite_number(end) or float(end) <= float(start):
            issues.append(f"sections[{index}].loop must have finite startBeat/endBeat with endBeat > startBeat")

    for index, skeleton in enumerate(as_list(project.get("subsectionSkeletons"))):
        if not isinstance(skeleton, dict):
            issues.append(f"subsectionSkeletons[{index}] must be an object")
            continue
        skeleton_id = skeleton.get("id")
        section_id = skeleton.get("sectionId")
        if not isinstance(skeleton_id, str) or not skeleton_id:
            issues.append(f"subsectionSkeletons[{index}].id is required")
        if not isinstance(section_id, str) or section_id not in sections:
            issues.append(f"subsectionSkeletons[{index}] references missing section: {section_id}")
        elif isinstance(skeleton_id, str) and skeleton_id and not contains_edge_exists(relationships, "section", section_id, "subsection_skeleton", skeleton_id):
            issues.append(f"subsectionSkeletons[{index}] must be reachable through a section contains edge: {skeleton_id}")

    for index, track in enumerate(as_list(project.get("instrumentRoleTracks"))):
        if not isinstance(track, dict):
            issues.append(f"instrumentRoleTracks[{index}] must be an object")
            continue
        track_id = track.get("id")
        section_id = track.get("sectionId")
        if not isinstance(track_id, str) or not track_id:
            issues.append(f"instrumentRoleTracks[{index}].id is required")
        if not isinstance(track.get("role"), str) or not track.get("role"):
            issues.append(f"instrumentRoleTracks[{index}].role must be a non-empty string")
        if not isinstance(section_id, str) or section_id not in sections:
            issues.append(f"instrumentRoleTracks[{index}] references missing section: {section_id}")
        elif isinstance(track_id, str) and track_id:
            reachable_from_section = contains_edge_exists(relationships, "section", section_id, "instrument_role", track_id)
            reachable_from_skeleton = any(
                skeleton.get("sectionId") == section_id
                and contains_edge_exists(relationships, "subsection_skeleton", skeleton_id, "instrument_role", track_id)
                for skeleton_id, skeleton in skeletons.items()
            )
            if not reachable_from_section and not reachable_from_skeleton:
                issues.append(f"instrumentRoleTracks[{index}] must be reachable through a section or subsection contains edge: {track_id}")

    for clip_index, clip in enumerate(as_list(project.get("clips"))):
        if not isinstance(clip, dict):
            issues.append(f"clips[{clip_index}] must be an object")
            continue
        clip_id = clip.get("id")
        section_id = clip.get("sectionId")
        track_id = clip.get("trackId")
        if not isinstance(clip_id, str) or not clip_id:
            issues.append(f"clips[{clip_index}].id is required")
        if not isinstance(section_id, str) or section_id not in sections:
            issues.append(f"clips[{clip_index}] references missing section: {section_id}")
        track = tracks.get(track_id) if isinstance(track_id, str) else None
        if track is None:
            issues.append(f"clips[{clip_index}] references missing track: {track_id}")
        elif track.get("sectionId") != section_id:
            issues.append(f"clips[{clip_index}].sectionId must match its track section")
        elif isinstance(clip_id, str) and clip_id and not contains_edge_exists(relationships, "instrument_role", track_id, "clip", clip_id):
            issues.append(f"clips[{clip_index}] must be reachable through an instrument_role contains edge: {clip_id}")

        clip_note_ids: set[str] = set()
        for note_index, note in enumerate(as_list(clip.get("notes"))):
            note_prefix = f"clips[{clip_index}].notes[{note_index}]"
            if not isinstance(note, dict):
                issues.append(f"{note_prefix} must be an object")
                continue
            note_id = note.get("id")
            if not isinstance(note_id, str) or not note_id:
                issues.append(f"{note_prefix}.id is required")
            else:
                if note_id in clip_note_ids:
                    issues.append(f"{note_prefix}.id duplicates a note in the clip: {note_id}")
                clip_note_ids.add(note_id)
                if note_id in project_note_ids:
                    issues.append(f"{note_prefix}.id duplicates a note in the project: {note_id}")
                project_note_ids.add(note_id)
                if isinstance(clip_id, str) and clip_id and not contains_edge_exists(relationships, "clip", clip_id, "note", note_id):
                    issues.append(f"{note_prefix} must be reachable through a clip contains edge: {note_id}")
            pitch = note.get("pitch")
            velocity = note.get("velocity")
            start = note.get("startBeat")
            duration = note.get("durationBeats")
            if not isinstance(pitch, int) or isinstance(pitch, bool) or pitch < 0 or pitch > 127:
                issues.append(f"{note_prefix}.pitch must be 0..127")
            if not isinstance(velocity, int) or isinstance(velocity, bool) or velocity < 1 or velocity > 127:
                issues.append(f"{note_prefix}.velocity must be 1..127")
            if not is_finite_number(start) or float(start) < 0.0:
                issues.append(f"{note_prefix}.startBeat must be a finite non-negative number")
            if not is_finite_number(duration) or float(duration) <= 0.0:
                issues.append(f"{note_prefix}.durationBeats must be a finite positive number")


def validate_project(project: dict[str, Any]) -> list[str]:
    issues: list[str] = []
    if project.get("schemaVersion") != "musicgraph-project/v1":
        issues.append("schemaVersion must be musicgraph-project/v1")

    validate_timing_maps(project, issues)

    root = project.get("songStructure", {}).get("rootNode", {})
    if not isinstance(root, dict) or root.get("kind") != "complete_song" or not isinstance(root.get("id"), str):
        issues.append("songStructure.rootNode must be a complete_song with an id")
        root_id = ""
    else:
        root_id = root["id"]

    duplicate_ids = collect_duplicate_ids(project)
    for item in duplicate_ids:
        issues.append(f"duplicate endpoint id: {item}")

    endpoints = endpoint_ids(project)
    relationships = [edge for edge in as_list(project.get("relationships")) if isinstance(edge, dict)]
    validate_core_entities(project, relationships, issues)
    edge_ids: set[str] = set()
    edges_by_id: dict[str, dict[str, Any]] = {}
    contains_by_target: dict[tuple[str, str], list[dict[str, Any]]] = {}
    contains_order_by_parent: dict[tuple[str, str], dict[int, str]] = {}
    instantiates_targets_by_source: dict[str, set[str]] = {}
    imported_sources: set[str] = set()
    raw_event_ids: set[str] = set()

    for index, item in enumerate(as_list(project.get("rawPerformanceEvents"))):
        prefix = f"rawPerformanceEvents[{index}]"
        if not isinstance(item, dict):
            issues.append(f"{prefix} must be an object")
            continue
        event_id = item.get("id")
        event_type = item.get("type")
        beat = item.get("beat")
        pitch = item.get("pitch")
        velocity = item.get("velocity")
        if not isinstance(event_id, str) or not event_id:
            issues.append(f"{prefix}.id is required")
        else:
            raw_event_ids.add(event_id)
        if event_type not in {"note_on", "note_off"}:
            issues.append(f"{prefix}.type must be note_on or note_off")
        if not isinstance(beat, (int, float)) or isinstance(beat, bool):
            issues.append(f"{prefix}.beat must be numeric")
        if not isinstance(pitch, int) or isinstance(pitch, bool) or pitch < 0 or pitch > 127:
            issues.append(f"{prefix}.pitch must be 0..127")
        if not isinstance(velocity, int) or isinstance(velocity, bool) or velocity < 0 or velocity > 127:
            issues.append(f"{prefix}.velocity must be 0..127")

    for edge in relationships:
        edge_id = edge.get("id")
        if not isinstance(edge_id, str) or not edge_id:
            issues.append("relationship id is required")
        elif edge_id in edge_ids:
            issues.append(f"duplicate relationship id: {edge_id}")
        else:
            edge_ids.add(edge_id)
            edges_by_id[edge_id] = edge

        edge_type = edge.get("type")
        source = (edge.get("sourceKind"), edge.get("sourceId"))
        target = (edge.get("targetKind"), edge.get("targetId"))
        if edge_type not in ALLOWED_EDGE_TYPES:
            issues.append(f"relationship type is unsupported: {edge_type}")
        if source not in endpoints:
            issues.append(f"relationship source endpoint is missing: {source[0]}:{source[1]}")
        if target not in endpoints:
            issues.append(f"relationship target endpoint is missing: {target[0]}:{target[1]}")

        order_index = edge.get("orderIndex")
        order_path = edge.get("orderPath")
        if edge_type == "contains":
            if (source[0], target[0]) not in ALLOWED_CONTAINS:
                issues.append(f"contains edge has unsupported endpoint kinds: {source[0]} -> {target[0]}")
            if not isinstance(order_index, int):
                issues.append(f"contains edge must have integer orderIndex: {edge_id}")
            if not isinstance(order_path, list) or not order_path:
                issues.append(f"contains edge must have non-empty orderPath: {edge_id}")
            elif isinstance(order_index, int) and order_path[-1] != order_index:
                issues.append(f"contains edge orderPath final component must match orderIndex: {edge_id}")
            if isinstance(order_index, int):
                sibling_orders = contains_order_by_parent.setdefault((str(source[0]), str(source[1])), {})
                if order_index in sibling_orders:
                    issues.append(f"duplicate contains orderIndex {order_index} under parent {source[0]}:{source[1]}: {edge_id} conflicts with {sibling_orders[order_index]}")
                else:
                    sibling_orders[order_index] = str(edge_id)
            contains_by_target.setdefault((target[0], target[1]), []).append(edge)
        else:
            if order_index is not None or order_path is not None:
                issues.append(f"non-contains edge must not carry orderIndex/orderPath: {edge_id}")
            if edge_type == "instantiates":
                if source[0] != "pattern_instance" or target[0] != "canonical_pattern":
                    issues.append(f"instantiates edge must be pattern_instance -> canonical_pattern: {edge_id}")
                instantiates_targets_by_source.setdefault(str(source[1]), set()).add(str(target[1]))
            elif edge_type in LINEAGE_TYPES:
                if source[0] not in PATTERN_LIKE_ENDPOINTS or target[0] not in PATTERN_LIKE_ENDPOINTS:
                    issues.append(f"lineage edge endpoints must be pattern endpoints: {edge_id}")
            elif edge_type == "imported_from":
                if source[0] not in IMPORTABLE_ENDPOINTS or target[0] != "catalog_source":
                    issues.append(f"imported_from edge must link an imported graph endpoint to catalog_source: {edge_id}")
                imported_sources.add(str(source[1]))
            elif edge_type == "belongs_to_family":
                if not can_belong_to_family(source[0], target[0]):
                    issues.append(f"belongs_to_family edge endpoints are invalid: {edge_id}")
            elif edge_type == "derived_from_proposal":
                if source[0] not in DERIVED_FROM_PROPOSAL_SOURCES or target[0] != "proposal":
                    issues.append(f"derived_from_proposal edge must be note, clip, pattern_instance, or canonical_pattern -> proposal: {edge_id}")

    root_child_edge_value = root.get("childEdgeIds") if isinstance(root, dict) else None
    root_child_edge_ids = as_list(root_child_edge_value)
    if not isinstance(root_child_edge_value, list):
        issues.append("songStructure.rootNode.childEdgeIds must be a list")
    elif not root_child_edge_ids and as_list(project.get("sections")):
        issues.append("songStructure.rootNode.childEdgeIds must contain at least one root section edge")
    root_child_edge_id_set = {
        child_edge_id
        for child_edge_id in root_child_edge_ids
        if isinstance(child_edge_id, str)
    }
    for child_index, child_edge_id in enumerate(root_child_edge_ids):
        if not isinstance(child_edge_id, str) or not child_edge_id:
            issues.append(f"root childEdgeIds[{child_index}] must be a non-empty string")
            continue
        child_edge = edges_by_id.get(child_edge_id)
        if child_edge is None:
            issues.append(f"root childEdgeIds references missing edge: {child_edge_id}")
            continue
        if not (
            child_edge.get("type") == "contains"
            and child_edge.get("sourceKind") == "complete_song"
            and child_edge.get("sourceId") == root_id
            and child_edge.get("targetKind") == "section"
        ):
            issues.append(f"root childEdgeIds must reference complete_song -> section contains edges: {child_edge_id}")

    root_section_edge_ids = {
        str(edge.get("id"))
        for edge in relationships
        if edge.get("type") == "contains"
        and edge.get("sourceKind") == "complete_song"
        and edge.get("sourceId") == root_id
        and edge.get("targetKind") == "section"
        and isinstance(edge.get("id"), str)
    }
    for edge_id in sorted(root_section_edge_ids - root_child_edge_id_set):
        issues.append(f"root childEdgeIds is missing root section edge: {edge_id}")

    paths = parent_paths(relationships, root_id)
    for edge in relationships:
        if edge.get("type") != "contains":
            continue
        source_id = edge.get("sourceId")
        target_id = edge.get("targetId")
        order_path = edge.get("orderPath")
        if isinstance(source_id, str) and isinstance(target_id, str) and isinstance(order_path, list):
            parent_path = paths.get(source_id)
            if parent_path is not None and order_path[: len(parent_path)] != parent_path:
                issues.append(f"contains edge orderPath must extend parent orderPath: {edge.get('id')}")

    for item in as_list(project.get("patternInstances")):
        if not isinstance(item, dict) or not isinstance(item.get("id"), str):
            continue
        instance_id = item["id"]
        contains_edges = contains_by_target.get(("pattern_instance", instance_id), [])
        if not contains_edges:
            issues.append(f"pattern instance is not reachable through contains: {instance_id}")
        elif item.get("orderPath") != contains_edges[0].get("orderPath"):
            issues.append(f"pattern instance orderPath must match contains edge: {instance_id}")
        canonical_pattern_id = item.get("canonicalPatternId")
        instantiates_targets = instantiates_targets_by_source.get(instance_id, set())
        if not instantiates_targets:
            issues.append(f"pattern instance is missing instantiates edge: {instance_id}")
        elif canonical_pattern_id not in instantiates_targets:
            issues.append(f"pattern instance instantiates edge must target its canonicalPatternId: {instance_id}")

    for pattern in as_list(project.get("canonicalPatterns")):
        if isinstance(pattern, dict) and isinstance(pattern.get("id"), str) and pattern["id"] not in imported_sources:
            issues.append(f"canonical pattern is missing imported_from edge: {pattern['id']}")

    required_reachable = {
        "section": project.get("sections"),
        "subsection_skeleton": project.get("subsectionSkeletons"),
        "instrument_role": project.get("instrumentRoleTracks"),
        "clip": project.get("clips"),
        "pattern_instance": project.get("patternInstances"),
    }
    for kind, items in required_reachable.items():
        for item in as_list(items):
            if isinstance(item, dict) and isinstance(item.get("id"), str) and item["id"] not in paths:
                issues.append(f"{kind} is not reachable from complete_song: {item['id']}")

    for clip_index, clip in enumerate(as_list(project.get("clips"))):
        if not isinstance(clip, dict):
            continue
        for note_index, note in enumerate(as_list(clip.get("notes"))):
            if not isinstance(note, dict):
                continue
            note_prefix = f"clips[{clip_index}].notes[{note_index}]"
            for raw_index, raw_event_id in enumerate(as_list(note.get("rawPerformanceEventIds"))):
                if not isinstance(raw_event_id, str) or not raw_event_id:
                    issues.append(f"{note_prefix}.rawPerformanceEventIds[{raw_index}] must be a non-empty string")
                elif raw_event_id not in raw_event_ids:
                    issues.append(f"{note_prefix} references missing raw performance event: {raw_event_id}")

    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("project")
    args = parser.parse_args()

    try:
        issues = validate_project(load_json(Path(args.project)))
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: {error}")
        return 1

    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1
    print("musicgraph project graph is valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
