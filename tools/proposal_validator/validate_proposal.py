#!/usr/bin/env python3
"""Small dependency-free validator for musicgraph-proposal/v1 examples."""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path


def is_json_integer(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def is_json_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def reject_json_constant(value: str) -> None:
    raise ValueError(f"invalid JSON numeric constant: {value}")


def is_nonempty_string(value: object) -> bool:
    return isinstance(value, str) and bool(value)


def validate_string_array(value: object, prefix: str) -> list[str]:
    if not isinstance(value, list):
        return [f"{prefix} must be an array"]
    issues: list[str] = []
    for index, item in enumerate(value):
        if not isinstance(item, str):
            issues.append(f"{prefix}[{index}] must be a string")
    return issues


def validate(data: object) -> list[str]:
    issues: list[str] = []
    if not isinstance(data, dict):
        return ["proposal must be a JSON object"]

    if data.get("schemaVersion") != "musicgraph-proposal/v1":
        issues.append("schemaVersion must be musicgraph-proposal/v1")
    if not is_nonempty_string(data.get("proposalId")):
        issues.append("proposalId must be a non-empty string")
    if data.get("status") not in {"pending", "auditioned", "accepted", "rejected", "partially_accepted"}:
        issues.append("status is invalid")

    target = data.get("target")
    if not isinstance(target, dict):
        issues.append("target object is required")
    else:
        for field in ("sectionId", "instrumentRole", "trackId"):
            if not is_nonempty_string(target.get(field)):
                issues.append(f"target.{field} must be a non-empty string")

    notes = data.get("notes")
    if not isinstance(notes, list) or not notes:
        issues.append("notes must be a non-empty array")
    else:
        for index, note in enumerate(notes):
            if not isinstance(note, dict):
                issues.append(f"notes[{index}] must be an object")
                continue
            pitch = note.get("pitch")
            velocity = note.get("velocity")
            duration = note.get("durationBeats")
            if not is_json_integer(pitch) or not 0 <= pitch <= 127:
                issues.append(f"notes[{index}].pitch must be 0..127")
            if not is_json_integer(velocity) or not 1 <= velocity <= 127:
                issues.append(f"notes[{index}].velocity must be 1..127")
            if not is_json_number(note.get("startBeat")):
                issues.append(f"notes[{index}].startBeat must be numeric")
            if not is_json_number(duration) or duration <= 0:
                issues.append(f"notes[{index}].durationBeats must be positive")
            for field in ("sourceGraphClipId", "sourceGraphNoteId", "sourceCatalogPatternId"):
                if field in note and note[field] is not None and not is_nonempty_string(note[field]):
                    issues.append(f"notes[{index}].{field} must be a non-empty string when present")
            if (
                "sourceCatalogStartTick" in note
                and note["sourceCatalogStartTick"] is not None
                and (not is_json_number(note["sourceCatalogStartTick"]) or note["sourceCatalogStartTick"] < 0)
            ):
                issues.append(f"notes[{index}].sourceCatalogStartTick must be non-negative numeric or null")

    catalog_evidence = data.get("catalogEvidence")
    if catalog_evidence is not None:
        if not isinstance(catalog_evidence, list):
            issues.append("catalogEvidence must be an array")
        else:
            for index, item in enumerate(catalog_evidence):
                prefix = f"catalogEvidence[{index}]"
                if not isinstance(item, dict):
                    issues.append(f"{prefix} must be an object")
                    continue
                if not is_nonempty_string(item.get("songId")):
                    issues.append(f"{prefix}.songId must be a non-empty string")
                if not is_nonempty_string(item.get("reason")):
                    issues.append(f"{prefix}.reason must be a non-empty string")
                for field in ("label", "sectionPatternId", "sectionName", "sectionPurpose", "sectionFamilyId", "sectionFamilyMode"):
                    if field in item and item[field] is not None and not isinstance(item[field], str):
                        issues.append(f"{prefix}.{field} must be a string")
                if "roleAssetLabels" in item:
                    issues.extend(validate_string_array(item["roleAssetLabels"], f"{prefix}.roleAssetLabels"))
                if "relationshipTypes" in item:
                    issues.extend(validate_string_array(item["relationshipTypes"], f"{prefix}.relationshipTypes"))
                for field in ("patternDetailCount", "patternInstanceDetailCount", "sourceSettingsRefCount"):
                    if field in item and (not is_json_integer(item[field]) or item[field] < 0):
                        issues.append(f"{prefix}.{field} must be a non-negative integer")
                if "queryScore" in item and not is_json_number(item["queryScore"]):
                    issues.append(f"{prefix}.queryScore must be numeric")
                relationships = item.get("relationshipsByType")
                if relationships is not None:
                    if not isinstance(relationships, dict):
                        issues.append(f"{prefix}.relationshipsByType must be an object")
                    else:
                        for key, count in relationships.items():
                            if not isinstance(key, str):
                                issues.append(f"{prefix}.relationshipsByType keys must be strings")
                            if not is_json_integer(count) or count < 0:
                                issues.append(f"{prefix}.relationshipsByType.{key} must be a non-negative integer")

    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("proposal", help="Path to proposal JSON")
    args = parser.parse_args()

    try:
        with Path(args.proposal).open("r", encoding="utf-8") as handle:
            data = json.load(handle, parse_constant=reject_json_constant)
    except ValueError as error:
        print(f"error: {error}")
        return 1

    issues = validate(data)
    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1

    print("proposal valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
