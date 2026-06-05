#!/usr/bin/env python3
"""Dependency-free validator for musicgraph-proposal-context/v1 JSON."""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path


def is_json_integer(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def is_json_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def is_nonempty_string(value: object) -> bool:
    return isinstance(value, str) and bool(value)


def validate_track_context(track: object, prefix: str) -> list[str]:
    issues: list[str] = []
    if not isinstance(track, dict):
        return [f"{prefix} must be an object"]
    for field in ("id", "sectionId", "role"):
        if not is_nonempty_string(track.get(field)):
            issues.append(f"{prefix}.{field} must be a non-empty string")
    if "instrumentSlotId" not in track or not isinstance(track.get("instrumentSlotId"), str):
        issues.append(f"{prefix}.instrumentSlotId must be a string")
    for field in ("muted", "soloed", "recordArmed"):
        if not isinstance(track.get(field), bool):
            issues.append(f"{prefix}.{field} must be a boolean")
    return issues


def reject_json_constant(value: str) -> None:
    raise ValueError(f"invalid JSON numeric constant: {value}")


def validate_note_evidence_note(note: object, prefix: str) -> list[str]:
    issues: list[str] = []
    if not isinstance(note, dict):
        return [f"{prefix} must be an object"]
    pitch = note.get("pitch")
    if not is_json_integer(pitch) or not 0 <= pitch <= 127:
        issues.append(f"{prefix}.pitch must be 0..127")
    velocity = note.get("velocity", 96)
    if not is_json_integer(velocity) or not 1 <= velocity <= 127:
        issues.append(f"{prefix}.velocity must be 1..127")
    if not is_json_number(note.get("startBeat")):
        issues.append(f"{prefix}.startBeat must be numeric")
    duration = note.get("durationBeats")
    if not is_json_number(duration) or duration <= 0:
        issues.append(f"{prefix}.durationBeats must be positive")
    if "sourcePatternId" in note and not isinstance(note["sourcePatternId"], str):
        issues.append(f"{prefix}.sourcePatternId must be a string")
    if (
        "sourceStartTick" in note
        and note["sourceStartTick"] is not None
        and (not is_json_number(note["sourceStartTick"]) or note["sourceStartTick"] < 0)
    ):
        issues.append(f"{prefix}.sourceStartTick must be non-negative numeric or null")
    return issues


def validate_count_map(value: object, prefix: str) -> list[str]:
    if not isinstance(value, dict):
        return [f"{prefix} must be an object"]
    issues: list[str] = []
    for key, count in value.items():
        if not isinstance(key, str):
            issues.append(f"{prefix} keys must be strings")
        if not is_json_integer(count) or count < 0:
            issues.append(f"{prefix}.{key} must be a non-negative integer")
    return issues


def validate_primitive_inventory(value: object, prefix: str) -> list[str]:
    if not isinstance(value, dict):
        return [f"{prefix} must be an object"]
    issues: list[str] = []
    for group in ("structural", "lineage", "grouping"):
        group_value = value.get(group)
        if group_value is not None:
            issues.extend(validate_count_map(group_value, f"{prefix}.{group}"))
    functions = value.get("functions")
    if functions is not None:
        if not isinstance(functions, dict):
            issues.append(f"{prefix}.functions must be an object")
        else:
            for field in ("sectionPurposes", "subsectionFunctions", "loopPolicies", "canonicalPatternRoles"):
                if field in functions:
                    issues.extend(validate_count_map(functions[field], f"{prefix}.functions.{field}"))
    return issues


def validate_string_array(value: object, prefix: str) -> list[str]:
    if not isinstance(value, list):
        return [f"{prefix} must be an array"]
    issues: list[str] = []
    for index, item in enumerate(value):
        if not isinstance(item, str):
            issues.append(f"{prefix}[{index}] must be a string")
    return issues


def validate_order_path(value: object, prefix: str) -> list[str]:
    if not isinstance(value, list):
        return [f"{prefix} must be an array"]
    issues: list[str] = []
    for index, item in enumerate(value):
        if not is_json_integer(item) or item < 0:
            issues.append(f"{prefix}[{index}] must be a non-negative integer")
    return issues


def validate_catalog_detail_evidence_item(value: object, prefix: str) -> list[str]:
    if not isinstance(value, dict):
        return [f"{prefix} must be an object"]
    issues: list[str] = []
    if not is_nonempty_string(value.get("songId")):
        issues.append(f"{prefix}.songId must be a non-empty string")
    for field in ("label",):
        if field in value and not isinstance(value[field], str):
            issues.append(f"{prefix}.{field} must be a string")
    for field in ("sections", "patterns", "patternInstances", "relationships", "collections"):
        if field in value and (not is_json_integer(value[field]) or value[field] < 0):
            issues.append(f"{prefix}.{field} must be a non-negative integer")

    for array_field in ("matchingSections", "patternDetails", "patternInstanceDetails", "relationshipEdges", "sourceSettingsRefs"):
        if array_field in value and not isinstance(value[array_field], list):
            issues.append(f"{prefix}.{array_field} must be an array")

    for index, section in enumerate(value.get("matchingSections", []) if isinstance(value.get("matchingSections", []), list) else []):
        section_prefix = f"{prefix}.matchingSections[{index}]"
        if not isinstance(section, dict):
            issues.append(f"{section_prefix} must be an object")
            continue
        for field in ("sectionPatternId", "sectionName", "sectionPurpose", "loopPolicy", "sectionFamilyId", "sectionFamilyMode", "sectionSkeletonId"):
            if field in section and not isinstance(section[field], str):
                issues.append(f"{section_prefix}.{field} must be a string")
        if "roleAssetLabels" in section:
            issues.extend(validate_string_array(section["roleAssetLabels"], f"{section_prefix}.roleAssetLabels"))

    for index, pattern in enumerate(value.get("patternDetails", []) if isinstance(value.get("patternDetails", []), list) else []):
        pattern_prefix = f"{prefix}.patternDetails[{index}]"
        if not isinstance(pattern, dict):
            issues.append(f"{pattern_prefix} must be an object")
            continue
        for field in ("id", "name", "primitiveType", "containerKind", "sectionPurpose", "subsectionFunction", "loopPolicy"):
            if field in pattern and not isinstance(pattern[field], str):
                issues.append(f"{pattern_prefix}.{field} must be a string")
        if "orderedChildPatternIds" in pattern:
            issues.extend(validate_string_array(pattern["orderedChildPatternIds"], f"{pattern_prefix}.orderedChildPatternIds"))
        harmonic = pattern.get("harmonicFingerprint")
        if harmonic is not None:
            if not isinstance(harmonic, dict):
                issues.append(f"{pattern_prefix}.harmonicFingerprint must be an object")
            else:
                for field in ("noteCount", "bassPitchClass", "strongestPitchClass"):
                    if field in harmonic and not is_json_integer(harmonic[field]):
                        issues.append(f"{pattern_prefix}.harmonicFingerprint.{field} must be an integer")
        rhythmic = pattern.get("rhythmicFingerprint")
        if rhythmic is not None:
            if not isinstance(rhythmic, dict):
                issues.append(f"{pattern_prefix}.rhythmicFingerprint must be an object")
            else:
                for field in ("noteCount", "spanTicks", "totalDurationTicks", "smallestGridTicks"):
                    if field in rhythmic and not is_json_integer(rhythmic[field]):
                        issues.append(f"{pattern_prefix}.rhythmicFingerprint.{field} must be an integer")
                for field in ("uniqueDurationTicks", "onsetIntervalTicks"):
                    if field in rhythmic:
                        values = rhythmic[field]
                        if not isinstance(values, list):
                            issues.append(f"{pattern_prefix}.rhythmicFingerprint.{field} must be an array")
                        else:
                            for value_index, item in enumerate(values):
                                if not is_json_integer(item):
                                    issues.append(f"{pattern_prefix}.rhythmicFingerprint.{field}[{value_index}] must be an integer")

    for index, instance in enumerate(value.get("patternInstanceDetails", []) if isinstance(value.get("patternInstanceDetails", []), list) else []):
        instance_prefix = f"{prefix}.patternInstanceDetails[{index}]"
        if not isinstance(instance, dict):
            issues.append(f"{instance_prefix} must be an object")
            continue
        for field in ("id", "sourcePatternId", "canonicalPatternId", "materialRole", "primitiveType"):
            if field in instance and not isinstance(instance[field], str):
                issues.append(f"{instance_prefix}.{field} must be a string")
        if "orderPath" in instance:
            issues.extend(validate_order_path(instance["orderPath"], f"{instance_prefix}.orderPath"))

    for index, edge in enumerate(value.get("relationshipEdges", []) if isinstance(value.get("relationshipEdges", []), list) else []):
        edge_prefix = f"{prefix}.relationshipEdges[{index}]"
        if not isinstance(edge, dict):
            issues.append(f"{edge_prefix} must be an object")
            continue
        for field in ("edgeType", "oldType", "sourceId", "targetId", "scope", "label"):
            if field in edge and not isinstance(edge[field], str):
                issues.append(f"{edge_prefix}.{field} must be a string")

    for index, ref in enumerate(value.get("sourceSettingsRefs", []) if isinstance(value.get("sourceSettingsRefs", []), list) else []):
        ref_prefix = f"{prefix}.sourceSettingsRefs[{index}]"
        if not isinstance(ref, dict):
            issues.append(f"{ref_prefix} must be an object")
            continue
        for field in ("settingsPath", "title", "scale", "copyMode", "snapMode"):
            if field in ref and not isinstance(ref[field], str):
                issues.append(f"{ref_prefix}.{field} must be a string")
        if "exists" in ref and not isinstance(ref["exists"], bool):
            issues.append(f"{ref_prefix}.exists must be a boolean")
        if "patternCount" in ref and (not is_json_integer(ref["patternCount"]) or ref["patternCount"] < 0):
            issues.append(f"{ref_prefix}.patternCount must be a non-negative integer")
    return issues


def validate_integer_array(value: object, prefix: str, minimum: int, maximum: int | None = None) -> list[str]:
    issues: list[str] = []
    if not isinstance(value, list):
        return [f"{prefix} must be an array"]
    for index, item in enumerate(value):
        if not is_json_integer(item):
            issues.append(f"{prefix}[{index}] must be an integer")
            continue
        if item < minimum:
            issues.append(f"{prefix}[{index}] must be >= {minimum}")
        if maximum is not None and item > maximum:
            issues.append(f"{prefix}[{index}] must be <= {maximum}")
    return issues


def validate_musical_query(value: object, prefix: str) -> list[str]:
    issues: list[str] = []
    if not isinstance(value, dict):
        return [f"{prefix} must be an object"]
    if "source" in value and not isinstance(value["source"], str):
        issues.append(f"{prefix}.source must be a string")
    for field in ("ticksPerBeat", "noteCount"):
        if field in value and not is_json_integer(value[field]):
            issues.append(f"{prefix}.{field} must be an integer")
    if "ticksPerBeat" in value and is_json_integer(value["ticksPerBeat"]) and value["ticksPerBeat"] <= 0:
        issues.append(f"{prefix}.ticksPerBeat must be positive")
    if "noteCount" in value and is_json_integer(value["noteCount"]) and value["noteCount"] < 0:
        issues.append(f"{prefix}.noteCount must be non-negative")
    if "pitchClasses" in value:
        issues.extend(validate_integer_array(value["pitchClasses"], f"{prefix}.pitchClasses", 0, 11))
    if "durationTicks" in value:
        issues.extend(validate_integer_array(value["durationTicks"], f"{prefix}.durationTicks", 1))
    if "onsetIntervalTicks" in value:
        issues.extend(validate_integer_array(value["onsetIntervalTicks"], f"{prefix}.onsetIntervalTicks", 1))
    return issues


def validate_decomposition_node(value: object, prefix: str, depth: int = 0) -> list[str]:
    if not isinstance(value, dict):
        return [f"{prefix} must be an object"]
    issues: list[str] = []
    if not is_nonempty_string(value.get("kind")):
        issues.append(f"{prefix}.kind must be a non-empty string")
    if not is_nonempty_string(value.get("id")):
        issues.append(f"{prefix}.id must be a non-empty string")
    children = value.get("children", [])
    if children is not None:
        if not isinstance(children, list):
            issues.append(f"{prefix}.children must be an array")
        elif depth < 32:
            for index, child in enumerate(children):
                child_prefix = f"{prefix}.children[{index}]"
                if not isinstance(child, dict):
                    issues.append(f"{child_prefix} must be an object")
                    continue
                if "edgeId" in child and not isinstance(child["edgeId"], str):
                    issues.append(f"{child_prefix}.edgeId must be a string")
                if "orderIndex" in child and child["orderIndex"] is not None and not is_json_integer(child["orderIndex"]):
                    issues.append(f"{child_prefix}.orderIndex must be an integer or null")
                order_path = child.get("orderPath", [])
                if not isinstance(order_path, list) or any(not is_json_integer(item) or item < 0 for item in order_path):
                    issues.append(f"{child_prefix}.orderPath must be an array of non-negative integers")
                if "node" in child:
                    issues.extend(validate_decomposition_node(child["node"], f"{child_prefix}.node", depth + 1))
                else:
                    issues.extend(validate_decomposition_node(child, child_prefix, depth + 1))
    return issues


def validate_generation_pipeline(value: object, prefix: str) -> list[str]:
    if not isinstance(value, list):
        return [f"{prefix} must be an array"]
    issues: list[str] = []
    for index, step in enumerate(value):
        step_prefix = f"{prefix}[{index}]"
        if not isinstance(step, dict):
            issues.append(f"{step_prefix} must be an object")
            continue
        if not is_nonempty_string(step.get("function")):
            issues.append(f"{step_prefix}.function must be a non-empty string")
        if "childCount" in step and (not is_json_integer(step["childCount"]) or step["childCount"] < 0):
            issues.append(f"{step_prefix}.childCount must be a non-negative integer")
        if "committedNoteCount" in step and (not is_json_integer(step["committedNoteCount"]) or step["committedNoteCount"] < 0):
            issues.append(f"{step_prefix}.committedNoteCount must be a non-negative integer")
        if "patternInstanceCount" in step and (not is_json_integer(step["patternInstanceCount"]) or step["patternInstanceCount"] < 0):
            issues.append(f"{step_prefix}.patternInstanceCount must be a non-negative integer")
        children = step.get("children", [])
        if children is not None:
            if not isinstance(children, list):
                issues.append(f"{step_prefix}.children must be an array")
            else:
                for child_index, child in enumerate(children):
                    child_prefix = f"{step_prefix}.children[{child_index}]"
                    if not isinstance(child, dict):
                        issues.append(f"{child_prefix} must be an object")
                        continue
                    if not is_nonempty_string(child.get("kind")):
                        issues.append(f"{child_prefix}.kind must be a non-empty string")
                    if not is_nonempty_string(child.get("id")):
                        issues.append(f"{child_prefix}.id must be a non-empty string")
                    if "orderIndex" in child and child["orderIndex"] is not None and not is_json_integer(child["orderIndex"]):
                        issues.append(f"{child_prefix}.orderIndex must be an integer or null")
                    order_path = child.get("orderPath", [])
                    if not isinstance(order_path, list) or any(not is_json_integer(item) or item < 0 for item in order_path):
                        issues.append(f"{child_prefix}.orderPath must be an array of non-negative integers")
    return issues


def validate(data: object) -> list[str]:
    issues: list[str] = []
    if not isinstance(data, dict):
        return ["proposal context must be a JSON object"]
    if data.get("schemaVersion") != "musicgraph-proposal-context/v1":
        issues.append("schemaVersion must be musicgraph-proposal-context/v1")

    request = data.get("request")
    if not isinstance(request, dict):
        issues.append("request object is required")
    else:
        for field in ("prompt", "sectionId", "trackId", "instrumentRole"):
            if not is_nonempty_string(request.get(field)):
                issues.append(f"request.{field} must be a non-empty string")

    section = data.get("currentSection")
    if not isinstance(section, dict):
        issues.append("currentSection object is required")
    else:
        if not is_nonempty_string(section.get("id")):
            issues.append("currentSection.id must be a non-empty string")
        if "loopPolicy" in section and not isinstance(section["loopPolicy"], str):
            issues.append("currentSection.loopPolicy must be a string")
        for field in ("sectionFamilyId", "sectionFamilyName", "sectionFamilyMode"):
            if field in section and not isinstance(section[field], str):
                issues.append(f"currentSection.{field} must be a string")
        if "assetManifest" in section:
            manifest = section["assetManifest"]
            if not isinstance(manifest, dict):
                issues.append("currentSection.assetManifest must be an object")
            else:
                role_assets = manifest.get("roleAssets", [])
                if not isinstance(role_assets, list):
                    issues.append("currentSection.assetManifest.roleAssets must be an array")
                else:
                    for index, asset in enumerate(role_assets):
                        prefix = f"currentSection.assetManifest.roleAssets[{index}]"
                        if not isinstance(asset, dict):
                            issues.append(f"{prefix} must be an object")
                            continue
                        if not is_nonempty_string(asset.get("trackId")):
                            issues.append(f"{prefix}.trackId must be a non-empty string")
                        if "role" in asset and not isinstance(asset["role"], str):
                            issues.append(f"{prefix}.role must be a string")
                        if "label" in asset and not isinstance(asset["label"], str):
                            issues.append(f"{prefix}.label must be a string")
                        if "required" in asset and not isinstance(asset["required"], bool):
                            issues.append(f"{prefix}.required must be a boolean")
        loop = section.get("loop")
        if not isinstance(loop, dict):
            issues.append("currentSection.loop object is required")
        else:
            if not is_json_number(loop.get("startBeat")):
                issues.append("currentSection.loop.startBeat must be numeric")
            if not is_json_number(loop.get("endBeat")):
                issues.append("currentSection.loop.endBeat must be numeric")
            if is_json_number(loop.get("startBeat")) and is_json_number(loop.get("endBeat")) and loop["endBeat"] <= loop["startBeat"]:
                issues.append("currentSection.loop.endBeat must be greater than startBeat")

    target_track = data.get("targetTrack")
    issues.extend(validate_track_context(target_track, "targetTrack"))

    graph = data.get("graph")
    if not isinstance(graph, dict):
        issues.append("graph object is required")
    else:
        if not isinstance(graph.get("relationships"), list):
            issues.append("graph.relationships must be an array")
        tracks = graph.get("instrumentRoleTracks")
        if not isinstance(tracks, list):
            issues.append("graph.instrumentRoleTracks must be an array")
        else:
            target_track_id = target_track.get("id") if isinstance(target_track, dict) else None
            target_track_listed = False
            for index, track in enumerate(tracks):
                prefix = f"graph.instrumentRoleTracks[{index}]"
                issues.extend(validate_track_context(track, prefix))
                if isinstance(track, dict) and track.get("id") == target_track_id:
                    target_track_listed = True
            if is_nonempty_string(target_track_id) and not target_track_listed:
                issues.append("targetTrack.id must be present in graph.instrumentRoleTracks")
        inspection = graph.get("inspection")
        if inspection is not None:
            if not isinstance(inspection, dict):
                issues.append("graph.inspection must be an object")
            else:
                for field in ("sectionCount", "trackCount", "clipCount", "noteCount", "canonicalPatternCount", "patternInstanceCount"):
                    if not isinstance(inspection.get(field), int) or inspection.get(field, 0) < 0:
                        issues.append(f"graph.inspection.{field} must be a non-negative integer")
                lineage = inspection.get("lineageCounts")
                if lineage is not None and not isinstance(lineage, dict):
                    issues.append("graph.inspection.lineageCounts must be an object")
                current_track = inspection.get("currentTrack")
                if current_track is not None:
                    if not isinstance(current_track, dict):
                        issues.append("graph.inspection.currentTrack must be an object")
                    else:
                        for field in ("subsectionSkeletonId", "subsectionSkeletonFunction"):
                            if field in current_track and not isinstance(current_track[field], str):
                                issues.append(f"graph.inspection.currentTrack.{field} must be a string")
                        variation_families = current_track.get("variationFamilies")
                        if variation_families is not None:
                            if not isinstance(variation_families, list):
                                issues.append("graph.inspection.currentTrack.variationFamilies must be an array")
                            else:
                                for index, family in enumerate(variation_families):
                                    prefix = f"graph.inspection.currentTrack.variationFamilies[{index}]"
                                    if not isinstance(family, dict):
                                        issues.append(f"{prefix} must be an object")
                                        continue
                                    for field in ("id", "name", "variationType"):
                                        if field in family and not isinstance(family[field], str):
                                            issues.append(f"{prefix}.{field} must be a string")
                        pattern_collections = current_track.get("patternCollections")
                        if pattern_collections is not None:
                            if not isinstance(pattern_collections, list):
                                issues.append("graph.inspection.currentTrack.patternCollections must be an array")
                            else:
                                for index, collection in enumerate(pattern_collections):
                                    prefix = f"graph.inspection.currentTrack.patternCollections[{index}]"
                                    if not isinstance(collection, dict):
                                        issues.append(f"{prefix} must be an object")
                                        continue
                                    for field in ("id", "name"):
                                        if field in collection and not isinstance(collection[field], str):
                                            issues.append(f"{prefix}.{field} must be a string")
                        call_response_groups = current_track.get("callResponseGroups")
                        if call_response_groups is not None:
                            if not isinstance(call_response_groups, list):
                                issues.append("graph.inspection.currentTrack.callResponseGroups must be an array")
                            else:
                                for index, group in enumerate(call_response_groups):
                                    prefix = f"graph.inspection.currentTrack.callResponseGroups[{index}]"
                                    if not isinstance(group, dict):
                                        issues.append(f"{prefix} must be an object")
                                        continue
                                    for field in ("id", "name"):
                                        if field in group and not isinstance(group[field], str):
                                            issues.append(f"{prefix}.{field} must be a string")
        if "primitiveInventory" in graph:
            issues.extend(validate_primitive_inventory(graph["primitiveInventory"], "graph.primitiveInventory"))
        if "generationPipeline" in graph:
            issues.extend(validate_generation_pipeline(graph["generationPipeline"], "graph.generationPipeline"))
        if "recursiveDecomposition" in graph:
            issues.extend(validate_decomposition_node(graph["recursiveDecomposition"], "graph.recursiveDecomposition"))

    catalog = data.get("catalog")
    if not isinstance(catalog, dict):
        issues.append("catalog object is required")
    else:
        if not isinstance(catalog.get("summary"), dict):
            issues.append("catalog.summary must be an object")
        musical_query = catalog.get("musicalQuery")
        if musical_query is not None:
            issues.extend(validate_musical_query(musical_query, "catalog.musicalQuery"))
        hints = catalog.get("relevanceHints")
        if not isinstance(hints, list):
            issues.append("catalog.relevanceHints must be an array")
        else:
            for index, hint in enumerate(hints):
                if not isinstance(hint, dict):
                    issues.append(f"catalog.relevanceHints[{index}] must be an object")
                elif not is_nonempty_string(hint.get("songId")) or not is_nonempty_string(hint.get("reason")):
                    issues.append(f"catalog.relevanceHints[{index}] must include songId and reason")

        query_evidence = catalog.get("queryEvidence")
        if query_evidence is not None:
            if not isinstance(query_evidence, dict):
                issues.append("catalog.queryEvidence must be an object")
            elif query_evidence.get("schemaVersion") != "musicgraph-catalog-query/v1":
                issues.append("catalog.queryEvidence.schemaVersion must be musicgraph-catalog-query/v1")

        detail_evidence = catalog.get("detailEvidence")
        if detail_evidence is not None:
            if not isinstance(detail_evidence, list):
                issues.append("catalog.detailEvidence must be an array")
            else:
                for index, item in enumerate(detail_evidence):
                    issues.extend(validate_catalog_detail_evidence_item(item, f"catalog.detailEvidence[{index}]"))

        note_evidence = catalog.get("noteEvidence", [])
        if not isinstance(note_evidence, list):
            issues.append("catalog.noteEvidence must be an array")
        else:
            for index, item in enumerate(note_evidence):
                prefix = f"catalog.noteEvidence[{index}]"
                if not isinstance(item, dict):
                    issues.append(f"{prefix} must be an object")
                    continue
                if not is_nonempty_string(item.get("clipId")):
                    issues.append(f"{prefix}.clipId must be a non-empty string")
                if not is_nonempty_string(item.get("reason")):
                    issues.append(f"{prefix}.reason must be a non-empty string")
                if "sourcePatternId" in item and not isinstance(item["sourcePatternId"], str):
                    issues.append(f"{prefix}.sourcePatternId must be a string")
                notes = item.get("notes")
                if not isinstance(notes, list) or not notes:
                    issues.append(f"{prefix}.notes must be a non-empty array")
                else:
                    for note_index, note in enumerate(notes):
                        issues.extend(validate_note_evidence_note(note, f"{prefix}.notes[{note_index}]"))
    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("context", help="Path to proposal-context JSON")
    args = parser.parse_args()

    try:
        with Path(args.context).open("r", encoding="utf-8") as handle:
            data = json.load(handle, parse_constant=reject_json_constant)
    except ValueError as error:
        print(f"error: {error}")
        return 1

    issues = validate(data)
    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1
    print("proposal context valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
