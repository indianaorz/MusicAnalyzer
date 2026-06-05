#!/usr/bin/env python3
"""Generate a deterministic pending proposal from a MusicGraph context.

This is a test double for the file-based Codex proposal boundary. It consumes
the same structured context Codex reads and emits schema-valid
`musicgraph-proposal/v1` JSON without calling a model API or committing
anything to the project.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
from typing import Any


def load_json(path: Path) -> dict:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def load_validator(repo_root: Path):
    validator_path = repo_root / "tools" / "proposal_validator" / "validate_proposal.py"
    spec = importlib.util.spec_from_file_location("validate_proposal", validator_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {validator_path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def slug(value: str) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9]+", "-", value).strip("-").lower()
    return cleaned or "proposal"


def finite_number(value: object, default: float) -> float:
    if isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value):
        return float(value)
    return default


def select_evidence(context: dict, limit: int) -> list[dict]:
    evidence = []
    query_results = context.get("catalog", {}).get("queryEvidence", {}).get("results", [])
    if isinstance(query_results, list):
        for result in query_results:
            if not isinstance(result, dict) or result.get("resultType") != "section":
                continue
            evidence.append(
                {
                    "songId": result.get("songId", ""),
                    "label": result.get("songLabel", ""),
                    "reason": "ranked catalog query evidence: " + ", ".join(result.get("evidence", [])),
                    "sectionPatternId": result.get("sectionPatternId", ""),
                    "sectionName": result.get("sectionName", ""),
                    "sectionPurpose": result.get("sectionPurpose", ""),
                    "sectionFamilyId": result.get("sectionFamilyId", ""),
                    "sectionFamilyMode": "",
                    "roleAssetLabels": result.get("roleAssetLabels", []),
                    "relationshipsByType": {},
                    "queryScore": result.get("score", 0),
                    "queryEvidence": result.get("evidence", []),
                }
            )
            if len(evidence) >= limit:
                return evidence

    detail_evidence = context.get("catalog", {}).get("detailEvidence", [])
    if isinstance(detail_evidence, list):
        for detail in detail_evidence:
            if not isinstance(detail, dict):
                continue
            matching_sections = detail.get("matchingSections", [])
            first_section = matching_sections[0] if isinstance(matching_sections, list) and matching_sections else {}
            if not isinstance(first_section, dict):
                first_section = {}
            relationship_edges = detail.get("relationshipEdges", [])
            edge_types = []
            if isinstance(relationship_edges, list):
                for edge in relationship_edges[:6]:
                    if isinstance(edge, dict):
                        edge_type = edge.get("edgeType") or edge.get("oldType")
                        if isinstance(edge_type, str) and edge_type and edge_type not in edge_types:
                            edge_types.append(edge_type)
            evidence.append(
                {
                    "songId": detail.get("songId", ""),
                    "label": detail.get("label", ""),
                    "reason": "catalog detail evidence from app-exported old-corpus structure",
                    "sectionPatternId": first_section.get("sectionPatternId", ""),
                    "sectionName": first_section.get("sectionName", ""),
                    "sectionPurpose": first_section.get("sectionPurpose", ""),
                    "sectionFamilyId": first_section.get("sectionFamilyId", ""),
                    "sectionFamilyMode": first_section.get("sectionFamilyMode", ""),
                    "roleAssetLabels": first_section.get("roleAssetLabels", []),
                    "relationshipTypes": edge_types,
                    "patternDetailCount": len(detail.get("patternDetails", [])) if isinstance(detail.get("patternDetails"), list) else 0,
                    "patternInstanceDetailCount": len(detail.get("patternInstanceDetails", [])) if isinstance(detail.get("patternInstanceDetails"), list) else 0,
                    "sourceSettingsRefCount": len(detail.get("sourceSettingsRefs", [])) if isinstance(detail.get("sourceSettingsRefs"), list) else 0,
                }
            )
            if len(evidence) >= limit:
                return evidence

    hints = context.get("catalog", {}).get("relevanceHints", [])
    if not isinstance(hints, list):
        return evidence

    for hint in hints:
        if not isinstance(hint, dict):
            continue
        matching_sections = hint.get("matchingSections", [])
        first_section = matching_sections[0] if isinstance(matching_sections, list) and matching_sections else {}
        if not isinstance(first_section, dict):
            first_section = {}
        evidence.append(
            {
                "songId": hint.get("songId", ""),
                "label": hint.get("label", ""),
                "reason": hint.get("reason", ""),
                "sectionPatternId": first_section.get("sectionPatternId", ""),
                "sectionName": first_section.get("sectionName", ""),
                "sectionPurpose": first_section.get("sectionPurpose", ""),
                "sectionFamilyId": first_section.get("sectionFamilyId", ""),
                "sectionFamilyMode": first_section.get("sectionFamilyMode", ""),
                "roleAssetLabels": first_section.get("roleAssetLabels", []),
                "relationshipsByType": hint.get("relationshipsByType", {}),
            }
        )
        if len(evidence) >= limit:
            break
    return evidence


def role_pitch_cell(role: str) -> list[int]:
    role_lower = role.lower()
    if "bass" in role_lower:
        return [40, 43, 45, 43]
    if "drum" in role_lower or "percussion" in role_lower:
        return [36, 38, 36, 42]
    if "pad" in role_lower or "chord" in role_lower:
        return [52, 55, 59, 55]
    return [64, 67, 69, 67]


def role_adjusted_pitch(pitch: int, role: str) -> int:
    role_lower = role.lower()
    adjusted = pitch
    if "bass" in role_lower:
        while adjusted > 52:
            adjusted -= 12
        while adjusted < 36:
            adjusted += 12
    return max(0, min(127, adjusted))


def note_evidence_notes(context: dict) -> list[dict]:
    evidence = context.get("catalog", {}).get("noteEvidence", [])
    if not isinstance(evidence, list):
        return []
    for item in evidence:
        if isinstance(item, dict) and isinstance(item.get("notes"), list) and item["notes"]:
            return [note for note in item["notes"] if isinstance(note, dict)]
    return []


def graph_context_notes(context: dict) -> list[dict]:
    request = context.get("request", {})
    section_id = request.get("sectionId", "") if isinstance(request, dict) else ""
    track_id = request.get("trackId", "") if isinstance(request, dict) else ""
    clips = context.get("graph", {}).get("clips", [])
    if not isinstance(clips, list):
        return []
    for clip in clips:
        if not isinstance(clip, dict):
            continue
        if clip.get("sectionId") != section_id or clip.get("trackId") != track_id:
            continue
        notes = clip.get("notes", [])
        if isinstance(notes, list) and notes:
            result = []
            for note in notes:
                if isinstance(note, dict):
                    copied = dict(note)
                    copied["sourceGraphClipId"] = clip.get("id", "")
                    result.append(copied)
            return result
    return []


def first_count_key(value: object) -> str:
    if not isinstance(value, dict) or not value:
        return ""
    sorted_items = sorted(
        ((str(key), count) for key, count in value.items() if isinstance(key, str) and isinstance(count, int)),
        key=lambda item: (-item[1], item[0]),
    )
    return sorted_items[0][0] if sorted_items else ""


def pipeline_function_names(context: dict) -> list[str]:
    steps = context.get("graph", {}).get("generationPipeline", [])
    if not isinstance(steps, list):
        return []
    names = []
    for step in steps:
        if isinstance(step, dict) and isinstance(step.get("function"), str) and step["function"]:
            names.append(step["function"])
    return names


def structural_basis(context: dict) -> list[str]:
    basis: list[str] = []
    section = context.get("currentSection", {})
    if isinstance(section, dict):
        purpose = section.get("purpose")
        if isinstance(purpose, str) and purpose:
            basis.append(f"section purpose {purpose}")
        loop_policy = section.get("loopPolicy")
        if isinstance(loop_policy, str) and loop_policy:
            basis.append(f"loop policy {loop_policy}")

    graph = context.get("graph", {})
    if isinstance(graph, dict):
        inventory = graph.get("primitiveInventory", {})
        if isinstance(inventory, dict):
            functions = inventory.get("functions", {})
            if isinstance(functions, dict):
                subsection_function = first_count_key(functions.get("subsectionFunctions"))
                if subsection_function:
                    basis.append(f"subsection function {subsection_function}")
                role = first_count_key(functions.get("canonicalPatternRoles"))
                if role:
                    basis.append(f"canonical role {role}")

        pipeline = pipeline_function_names(context)
        if pipeline:
            useful = [name for name in pipeline if name in {"decompose_song_root", "expand_section_container", "expand_subsection_skeleton", "resolve_role_layer", "resolve_leaf_material"}]
            if useful:
                basis.append("pipeline " + " -> ".join(useful[:3]))

        root = graph.get("recursiveDecomposition", {})
        if isinstance(root, dict) and isinstance(root.get("kind"), str) and root["kind"]:
            basis.append(f"recursive root {root['kind']}")

        current_track = graph.get("inspection", {}).get("currentTrack", {}) if isinstance(graph.get("inspection"), dict) else {}
        if isinstance(current_track, dict):
            for family in current_track.get("variationFamilies", []):
                if isinstance(family, dict) and isinstance(family.get("variationType"), str) and family["variationType"]:
                    basis.append(f"variation family {family['variationType']}")
                    break
            for collection in current_track.get("patternCollections", []):
                if isinstance(collection, dict) and isinstance(collection.get("name"), str) and collection["name"]:
                    basis.append(f"pattern collection {collection['name']}")
                    break
            for group in current_track.get("callResponseGroups", []):
                if isinstance(group, dict) and isinstance(group.get("name"), str) and group["name"]:
                    basis.append(f"call-response group {group['name']}")
                    break

    catalog = context.get("catalog", {})
    detail_evidence = catalog.get("detailEvidence", []) if isinstance(catalog, dict) else []
    if isinstance(detail_evidence, list):
        for detail in detail_evidence:
            if not isinstance(detail, dict):
                continue
            label = detail.get("label") or detail.get("songId")
            if isinstance(label, str) and label:
                basis.append(f"catalog detail {label}")
            pattern_details = detail.get("patternDetails", [])
            if isinstance(pattern_details, list):
                for pattern in pattern_details:
                    if not isinstance(pattern, dict):
                        continue
                    primitive = pattern.get("primitiveType")
                    if isinstance(primitive, str) and primitive:
                        basis.append(f"catalog primitive {primitive}")
                        break
            relationship_edges = detail.get("relationshipEdges", [])
            if isinstance(relationship_edges, list):
                for edge in relationship_edges:
                    if not isinstance(edge, dict):
                        continue
                    edge_type = edge.get("edgeType") or edge.get("oldType")
                    if isinstance(edge_type, str) and edge_type:
                        basis.append(f"catalog relationship {edge_type}")
                        break
            break

    deduped: list[str] = []
    for item in basis:
        if item not in deduped:
            deduped.append(item)
    return deduped


def proposal_rationale(context: dict) -> str:
    basis = structural_basis(context)
    if not basis:
        return "Generated as a reviewable pending proposal from current-section context, catalog structure, and optional materialized note evidence; notes remain uncommitted until accepted."
    return "Generated as reviewable pending material using " + "; ".join(basis[:6]) + "; notes remain uncommitted until accepted."


def build_notes(context: dict) -> list[dict]:
    request = context.get("request", {})
    role = request.get("instrumentRole", "") if isinstance(request, dict) else ""
    loop = context.get("currentSection", {}).get("loop", {})
    loop_start = finite_number(loop.get("startBeat") if isinstance(loop, dict) else None, 0.0)
    loop_end = finite_number(loop.get("endBeat") if isinstance(loop, dict) else None, loop_start + 4.0)
    if loop_end <= loop_start:
        loop_end = loop_start + 4.0

    source_notes = note_evidence_notes(context)
    source_is_graph = False
    if not source_notes:
        source_notes = graph_context_notes(context)
        source_is_graph = bool(source_notes)
    grid = 0.25
    if source_notes:
        notes = []
        for index, source_note in enumerate(source_notes[:4]):
            source_start = finite_number(source_note.get("startBeat"), index * grid)
            start = source_start if source_is_graph else loop_start + source_start
            duration = max(grid, finite_number(source_note.get("durationBeats"), grid))
            if start + duration > loop_end:
                continue
            note = {
                "pitch": role_adjusted_pitch(int(source_note.get("pitch", 60)), str(role)),
                "velocity": max(1, min(127, int(source_note.get("velocity", 88) or 88))),
                "startBeat": round(start, 6),
                "durationBeats": round(duration, 6),
                "source": "generated_proposal",
            }
            if source_is_graph:
                note["sourceGraphClipId"] = source_note.get("sourceGraphClipId", "")
                note["sourceGraphNoteId"] = source_note.get("id", "")
            else:
                note["sourceCatalogPatternId"] = source_note.get("sourcePatternId", "")
                note["sourceCatalogStartTick"] = source_note.get("sourceStartTick")
            notes.append(note)
        if notes:
            return notes

    cell = role_pitch_cell(str(role))
    step = 0.5 if loop_end - loop_start >= 2.0 else grid
    notes = []
    for index, pitch in enumerate(cell):
        start = loop_start + index * step
        if start + grid > loop_end:
            break
        notes.append(
            {
                "pitch": pitch,
                "velocity": max(1, min(127, 88 - index * 2)),
                "startBeat": round(start, 6),
                "durationBeats": grid,
                "source": "generated_proposal",
            }
        )
    if not notes:
        notes.append(
            {
                "pitch": cell[0],
                "velocity": 88,
                "startBeat": round(loop_start, 6),
                "durationBeats": grid,
                "source": "generated_proposal",
            }
        )
    return notes


def build_proposal(context: dict, evidence_limit: int = 3) -> dict:
    request = context.get("request")
    if not isinstance(request, dict):
        raise ValueError("context.request is required")

    for field in ("prompt", "sectionId", "trackId", "instrumentRole"):
        if not isinstance(request.get(field), str) or not request.get(field):
            raise ValueError(f"context.request.{field} must be a non-empty string")

    evidence = select_evidence(context, evidence_limit)
    identity = "|".join([request["prompt"], request["sectionId"], request["trackId"], request["instrumentRole"]])
    digest = hashlib.sha1(identity.encode("utf-8")).hexdigest()[:10]
    proposal_id = f"proposal:generated:{slug(request['sectionId'])}:{slug(request['instrumentRole'])}:{digest}"

    proposal: dict[str, Any] = {
        "schemaVersion": "musicgraph-proposal/v1",
        "proposalId": proposal_id,
        "status": "pending",
        "target": {
            "sectionId": request["sectionId"],
            "instrumentRole": request["instrumentRole"],
            "trackId": request["trackId"],
        },
        "prompt": request["prompt"],
        "notes": build_notes(context),
        "catalogEvidence": evidence,
        "rationale": proposal_rationale(context),
    }
    return proposal


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("context", help="Path to musicgraph-proposal-context/v1 JSON")
    parser.add_argument("--evidence-limit", type=int, default=3)
    parser.add_argument("--output", default="", help="Optional path for writing proposal JSON")
    args = parser.parse_args()

    try:
        context = load_json(Path(args.context))
        proposal = build_proposal(context, args.evidence_limit)
        validator = load_validator(Path(__file__).resolve().parents[2])
        issues = validator.validate(proposal)
        if issues:
            for issue in issues:
                print(f"error: {issue}")
            return 1
    except (OSError, ValueError, RuntimeError) as error:
        print(f"error: {error}")
        return 1

    output = json.dumps(proposal, indent=2, sort_keys=True) + "\n"
    if args.output:
        output_path = Path(args.output)
        output_path.parent.mkdir(parents=True, exist_ok=True)
        output_path.write_text(output, encoding="utf-8")
    print(output, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
