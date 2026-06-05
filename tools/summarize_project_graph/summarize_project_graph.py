#!/usr/bin/env python3
"""Summarize a musicgraph-project/v1 artifact for review and app import."""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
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


def count_notes(clips: list[dict[str, Any]]) -> int:
    return sum(len(as_list(clip.get("notes"))) for clip in clips)


def count_materialized_notes(clips: list[dict[str, Any]]) -> int:
    return sum(
        1
        for clip in clips
        for note in as_list(clip.get("notes"))
        if isinstance(note, dict) and note.get("source") == "catalog_s_notes"
    )


def item_by_id(items: object) -> dict[str, dict[str, Any]]:
    return {
        str(item.get("id")): item
        for item in as_list(items)
        if isinstance(item, dict) and isinstance(item.get("id"), str)
    }


def relationship_counts(project: dict[str, Any]) -> dict[str, int]:
    return dict(sorted(Counter(
        edge.get("type", "unknown")
        for edge in as_list(project.get("relationships"))
        if isinstance(edge, dict)
    ).items()))


def counter_dict(values: list[str]) -> dict[str, int]:
    return dict(sorted(Counter(value for value in values if value).items()))


def section_order(project: dict[str, Any]) -> dict[str, int]:
    root_id = as_dict(as_dict(project.get("songStructure")).get("rootNode")).get("id")
    result: dict[str, int] = {}
    if not isinstance(root_id, str):
        return result
    for edge in as_list(project.get("relationships")):
        if not isinstance(edge, dict) or edge.get("type") != "contains":
            continue
        if edge.get("sourceKind") == "complete_song" and edge.get("sourceId") == root_id and edge.get("targetKind") == "section":
            order = edge.get("orderIndex")
            if isinstance(order, int) and isinstance(edge.get("targetId"), str):
                result[edge["targetId"]] = order
    return result


def first_order_component(item: dict[str, Any]) -> int | None:
    order_path = item.get("orderPath")
    if isinstance(order_path, list) and order_path and isinstance(order_path[0], int):
        return order_path[0]
    return None


def pattern_instance_section_counts(project: dict[str, Any]) -> dict[str, int]:
    order_to_section = {order: section_id for section_id, order in section_order(project).items()}
    counts: dict[str, int] = defaultdict(int)
    for item in as_list(project.get("patternInstances")):
        if not isinstance(item, dict):
            continue
        root_order = first_order_component(item)
        if root_order in order_to_section:
            counts[order_to_section[root_order]] += 1
    return dict(counts)


def canonical_by_instance(project: dict[str, Any]) -> dict[str, str]:
    result: dict[str, str] = {}
    for edge in as_list(project.get("relationships")):
        if not isinstance(edge, dict) or edge.get("type") != "instantiates":
            continue
        if edge.get("sourceKind") == "pattern_instance" and edge.get("targetKind") == "canonical_pattern":
            result[str(edge.get("sourceId", ""))] = str(edge.get("targetId", ""))
    return result


def track_instances(project: dict[str, Any]) -> dict[str, list[str]]:
    result: dict[str, list[str]] = defaultdict(list)
    for edge in as_list(project.get("relationships")):
        if not isinstance(edge, dict) or edge.get("type") != "contains":
            continue
        if edge.get("sourceKind") == "instrument_role" and edge.get("targetKind") == "pattern_instance":
            result[str(edge.get("sourceId", ""))].append(str(edge.get("targetId", "")))
    return dict(result)


def source_summary(project: dict[str, Any]) -> dict[str, Any]:
    sources = as_list(project.get("catalogSources"))
    return {
        "catalogSources": [
            {
                "id": source.get("id", ""),
                "songId": source.get("songId", ""),
                "label": source.get("label", ""),
                "sourcePath": source.get("sourcePath", ""),
            }
            for source in sources
            if isinstance(source, dict)
        ],
        "migration": project.get("migration", {}),
    }


def primitive_inventory(project: dict[str, Any]) -> dict[str, Any]:
    relationships = [edge for edge in as_list(project.get("relationships")) if isinstance(edge, dict)]
    pattern_instances = [item for item in as_list(project.get("patternInstances")) if isinstance(item, dict)]
    canonical_patterns = [item for item in as_list(project.get("canonicalPatterns")) if isinstance(item, dict)]
    sections = [item for item in as_list(project.get("sections")) if isinstance(item, dict)]
    skeletons = [item for item in as_list(project.get("subsectionSkeletons")) if isinstance(item, dict)]

    contains_parent_counts = Counter(
        str(edge.get("sourceId", ""))
        for edge in relationships
        if edge.get("type") == "contains"
    )
    relationship_totals = Counter(str(edge.get("type", "")) for edge in relationships)

    return {
        "structural": {
            "complete_song": 1 if as_dict(as_dict(project.get("songStructure")).get("rootNode")).get("id") else 0,
            "sections": len(sections),
            "subsection_skeletons": len(skeletons),
            "instrument_role_tracks": len(as_list(project.get("instrumentRoleTracks"))),
            "clips": len(as_list(project.get("clips"))),
            "canonical_patterns": len(canonical_patterns),
            "pattern_instances": len(pattern_instances),
            "notes": count_notes([clip for clip in as_list(project.get("clips")) if isinstance(clip, dict)]),
        },
        "lineage": {
            "new_material": sum(1 for item in pattern_instances if item.get("materialRole") == "new_material"),
            "canonical_reuse": relationship_totals.get("instantiates", 0),
            "repetition": relationship_totals.get("repetition_of", 0),
            "variation": relationship_totals.get("variation_of", 0),
            "rhythmic_variation": relationship_totals.get("rhythmic_variation_of", 0),
            "simplification": relationship_totals.get("simplification_of", 0),
        },
        "grouping": {
            "pattern_collections": len(as_list(project.get("patternCollections"))),
            "section_families": len(as_list(project.get("sectionFamilies"))),
            "variation_families": len(as_list(project.get("variationFamilies"))),
            "call_response_groups": len(as_list(project.get("callResponseGroups"))),
            "ordered_containers": sum(1 for count in contains_parent_counts.values() if count > 0),
        },
        "functions": {
            "sectionPurposes": counter_dict([str(section.get("purpose", "")) for section in sections]),
            "subsectionFunctions": counter_dict([str(skeleton.get("function", "")) for skeleton in skeletons]),
            "loopPolicies": counter_dict([str(section.get("loopPolicy", "")) for section in sections]),
            "canonicalPatternRoles": counter_dict([str(pattern.get("instrumentRole", "")) for pattern in canonical_patterns]),
        },
    }


def endpoint_label(project: dict[str, Any], kind: str, item_id: str) -> dict[str, Any]:
    collections = {
        "section": project.get("sections"),
        "subsection_skeleton": project.get("subsectionSkeletons"),
        "instrument_role": project.get("instrumentRoleTracks"),
        "clip": project.get("clips"),
        "canonical_pattern": project.get("canonicalPatterns"),
        "pattern_instance": project.get("patternInstances"),
    }
    item = item_by_id(collections.get(kind, [])).get(item_id, {})
    result: dict[str, Any] = {}
    for field in (
        "name",
        "purpose",
        "loopPolicy",
        "function",
        "role",
        "trackId",
        "sectionId",
        "canonicalPatternId",
        "materialRole",
        "instrumentRole",
    ):
        value = item.get(field)
        if value not in (None, ""):
            result[field] = value
    if kind == "clip":
        result["noteCount"] = count_notes([item])
    return result


def build_contains_children(project: dict[str, Any]) -> dict[tuple[str, str], list[dict[str, Any]]]:
    children: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
    for edge in as_list(project.get("relationships")):
        if not isinstance(edge, dict) or edge.get("type") != "contains":
            continue
        source_kind = edge.get("sourceKind")
        source_id = edge.get("sourceId")
        target_kind = edge.get("targetKind")
        target_id = edge.get("targetId")
        if not all(isinstance(value, str) for value in (source_kind, source_id, target_kind, target_id)):
            continue
        children[(source_kind, source_id)].append(
            {
                "edgeId": edge.get("id", ""),
                "kind": target_kind,
                "id": target_id,
                "orderIndex": edge.get("orderIndex"),
                "orderPath": edge.get("orderPath", []),
                **endpoint_label(project, target_kind, target_id),
            }
        )
    for siblings in children.values():
        siblings.sort(key=lambda item: (
            item.get("orderPath") if isinstance(item.get("orderPath"), list) else [],
            item.get("orderIndex") if isinstance(item.get("orderIndex"), int) else 0,
            str(item.get("id", "")),
        ))
    return children


def build_decomposition_tree(
    project: dict[str, Any],
    kind: str,
    item_id: str,
    children_by_parent: dict[tuple[str, str], list[dict[str, Any]]],
) -> dict[str, Any]:
    node: dict[str, Any] = {
        "kind": kind,
        "id": item_id,
        **endpoint_label(project, kind, item_id),
    }
    children = [
        build_decomposition_tree(project, child["kind"], child["id"], children_by_parent)
        | {
            "edgeId": child.get("edgeId", ""),
            "orderIndex": child.get("orderIndex"),
            "orderPath": child.get("orderPath", []),
        }
        for child in children_by_parent.get((kind, item_id), [])
    ]
    if children:
        node["children"] = children
    return node


def build_generation_pipeline(project: dict[str, Any]) -> list[dict[str, Any]]:
    root_id = as_dict(as_dict(project.get("songStructure")).get("rootNode")).get("id")
    if not isinstance(root_id, str) or not root_id:
        return []

    children_by_parent = build_contains_children(project)
    steps: list[dict[str, Any]] = [
        {
            "function": "instantiate_complete_song",
            "outputKind": "complete_song",
            "outputId": root_id,
        }
    ]

    root_children = children_by_parent.get(("complete_song", root_id), [])
    steps.append(
        {
            "function": "decompose_song_root",
            "sourceKind": "complete_song",
            "sourceId": root_id,
            "childCount": len(root_children),
            "children": root_children,
        }
    )

    for section in root_children:
        section_id = str(section.get("id", ""))
        section_children = children_by_parent.get(("section", section_id), [])
        steps.append(
            {
                "function": "expand_section_container",
                "sourceKind": "section",
                "sourceId": section_id,
                "sectionPurpose": section.get("purpose", ""),
                "loopPolicy": section.get("loopPolicy", ""),
                "childCount": len(section_children),
                "children": section_children,
            }
        )
        for child in section_children:
            if child.get("kind") == "subsection_skeleton":
                skeleton_id = str(child.get("id", ""))
                skeleton_children = children_by_parent.get(("subsection_skeleton", skeleton_id), [])
                steps.append(
                    {
                        "function": "expand_subsection_skeleton",
                        "sourceKind": "subsection_skeleton",
                        "sourceId": skeleton_id,
                        "subsectionFunction": child.get("function", ""),
                        "childCount": len(skeleton_children),
                        "children": skeleton_children,
                    }
                )
                for skeleton_child in skeleton_children:
                    if skeleton_child.get("kind") == "instrument_role":
                        track_id = str(skeleton_child.get("id", ""))
                        role_children = children_by_parent.get(("instrument_role", track_id), [])
                        steps.append(
                            {
                                "function": "resolve_role_layer",
                                "sourceKind": "instrument_role",
                                "sourceId": track_id,
                                "role": skeleton_child.get("role", ""),
                                "childCount": len(role_children),
                                "children": role_children,
                            }
                        )
            elif child.get("kind") == "instrument_role":
                track_id = str(child.get("id", ""))
                role_children = children_by_parent.get(("instrument_role", track_id), [])
                steps.append(
                    {
                        "function": "resolve_role_layer",
                        "sourceKind": "instrument_role",
                        "sourceId": track_id,
                        "role": child.get("role", ""),
                        "childCount": len(role_children),
                        "children": role_children,
                    }
                )

    steps.append(
        {
            "function": "resolve_leaf_material",
            "committedNoteCount": count_notes([clip for clip in as_list(project.get("clips")) if isinstance(clip, dict)]),
            "patternInstanceCount": len(as_list(project.get("patternInstances"))),
        }
    )
    return steps


def build_recursive_decomposition(project: dict[str, Any]) -> dict[str, Any]:
    root_id = as_dict(as_dict(project.get("songStructure")).get("rootNode")).get("id")
    if not isinstance(root_id, str) or not root_id:
        return {}
    return build_decomposition_tree(project, "complete_song", root_id, build_contains_children(project))


def build_section_summaries(project: dict[str, Any]) -> list[dict[str, Any]]:
    tracks_by_section: dict[str, list[dict[str, Any]]] = defaultdict(list)
    clips_by_section: dict[str, list[dict[str, Any]]] = defaultdict(list)
    skeletons_by_section: dict[str, list[dict[str, Any]]] = defaultdict(list)

    for track in as_list(project.get("instrumentRoleTracks")):
        if isinstance(track, dict):
            tracks_by_section[str(track.get("sectionId", ""))].append(track)
    for clip in as_list(project.get("clips")):
        if isinstance(clip, dict):
            clips_by_section[str(clip.get("sectionId", ""))].append(clip)
    for skeleton in as_list(project.get("subsectionSkeletons")):
        if isinstance(skeleton, dict):
            skeletons_by_section[str(skeleton.get("sectionId", ""))].append(skeleton)

    instance_counts = pattern_instance_section_counts(project)
    order_by_section = section_order(project)
    sections = [item for item in as_list(project.get("sections")) if isinstance(item, dict)]
    sections.sort(key=lambda item: order_by_section.get(str(item.get("id", "")), 0))

    summaries: list[dict[str, Any]] = []
    for section in sections:
        section_id = str(section.get("id", ""))
        clips = clips_by_section.get(section_id, [])
        summaries.append(
            {
                "id": section_id,
                "name": section.get("name", ""),
                "purpose": section.get("purpose", ""),
                "loopPolicy": section.get("loopPolicy", ""),
                "loop": section.get("loop", {}),
                "sourcePatternId": section.get("sourcePatternId", ""),
                "orderIndex": order_by_section.get(section_id),
                "subsectionSkeletonCount": len(skeletons_by_section.get(section_id, [])),
                "trackCount": len(tracks_by_section.get(section_id, [])),
                "clipCount": len(clips),
                "noteCount": count_notes(clips),
                "materializedNoteCount": count_materialized_notes(clips),
                "patternInstanceCount": instance_counts.get(section_id, 0),
            }
        )
    return summaries


def build_proposal_targets(project: dict[str, Any]) -> list[dict[str, Any]]:
    sections = item_by_id(project.get("sections"))
    clips_by_track: dict[str, list[dict[str, Any]]] = defaultdict(list)
    for clip in as_list(project.get("clips")):
        if isinstance(clip, dict):
            clips_by_track[str(clip.get("trackId", ""))].append(clip)

    instances_by_track = track_instances(project)
    canonical_for_instance = canonical_by_instance(project)
    targets: list[dict[str, Any]] = []
    for track in as_list(project.get("instrumentRoleTracks")):
        if not isinstance(track, dict):
            continue
        track_id = str(track.get("id", ""))
        section = sections.get(str(track.get("sectionId", "")), {})
        for clip in clips_by_track.get(track_id, []):
            note_total = count_notes([clip])
            materialized_total = count_materialized_notes([clip])
            instance_ids = instances_by_track.get(track_id, [])
            targets.append(
                {
                    "sectionId": section.get("id", ""),
                    "sectionName": section.get("name", ""),
                    "sectionPurpose": section.get("purpose", ""),
                    "trackId": track_id,
                    "role": track.get("role", ""),
                    "clipId": clip.get("id", ""),
                    "sourcePatternId": track.get("sourcePatternId") or clip.get("sourcePatternId", ""),
                    "noteCount": note_total,
                    "materializedNoteCount": materialized_total,
                    "patternInstanceIds": instance_ids,
                    "canonicalPatternIds": [
                        canonical_for_instance[instance_id]
                        for instance_id in instance_ids
                        if instance_id in canonical_for_instance
                    ],
                    "hasEditableNotes": note_total > 0,
                }
            )
    targets.sort(key=lambda item: (
        str(item.get("sectionId", "")),
        str(item.get("role", "")),
        str(item.get("trackId", "")),
        str(item.get("clipId", "")),
    ))
    return targets


def summarize_project(project: dict[str, Any]) -> dict[str, Any]:
    validator = load_module("validate_project_graph", VALIDATOR_PATH)
    issues = validator.validate_project(project)
    clips = [clip for clip in as_list(project.get("clips")) if isinstance(clip, dict)]

    counts = {
        "sections": len(as_list(project.get("sections"))),
        "subsectionSkeletons": len(as_list(project.get("subsectionSkeletons"))),
        "instrumentRoleTracks": len(as_list(project.get("instrumentRoleTracks"))),
        "clips": len(clips),
        "notes": count_notes(clips),
        "materializedNotes": count_materialized_notes(clips),
        "canonicalPatterns": len(as_list(project.get("canonicalPatterns"))),
        "patternInstances": len(as_list(project.get("patternInstances"))),
        "sectionFamilies": len(as_list(project.get("sectionFamilies"))),
        "variationFamilies": len(as_list(project.get("variationFamilies"))),
        "callResponseGroups": len(as_list(project.get("callResponseGroups"))),
        "patternCollections": len(as_list(project.get("patternCollections"))),
        "relationships": len(as_list(project.get("relationships"))),
    }

    return {
        "schemaVersion": "musicgraph-project-summary/v1",
        "projectId": project.get("projectId", ""),
        "title": project.get("title", ""),
        "valid": not issues,
        "issues": issues,
        "counts": counts,
        "relationshipCounts": relationship_counts(project),
        "primitiveInventory": primitive_inventory(project),
        "generationPipeline": build_generation_pipeline(project),
        "recursiveDecomposition": build_recursive_decomposition(project),
        "sections": build_section_summaries(project),
        "proposalTargets": build_proposal_targets(project),
        "source": source_summary(project),
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("project")
    args = parser.parse_args()

    try:
        summary = summarize_project(load_json(Path(args.project)))
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: {error}")
        return 1

    print(json.dumps(summary, indent=2, sort_keys=True))
    return 0 if summary["valid"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
