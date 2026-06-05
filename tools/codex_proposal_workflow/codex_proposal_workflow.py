#!/usr/bin/env python3
"""Prepare and verify the file-based Codex proposal workflow.

This tool does not call Codex or any model API. It makes the app/Codex
boundary explicit:

- `prepare` copies a validated proposal context into a request bundle and
  writes a concise Codex prompt for producing `proposal.pending.json`.
- `check` validates the returned proposal against both the proposal schema and
  the exact context request that produced the bundle.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
import shutil
from typing import Any


SCHEMA_VERSION = "musicgraph-codex-proposal-workflow/v1"
CONTEXT_FILE = "proposal-context.json"
PROMPT_FILE = "CODEX_PROMPT.md"
PROPOSAL_FILE = "proposal.pending.json"
MANIFEST_FILE = "workflow.manifest.json"


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def load_json(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle, parse_constant=reject_json_constant)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def reject_json_constant(value: str) -> None:
    raise ValueError(f"invalid JSON numeric constant: {value}")


def write_json(path: Path, data: dict[str, Any]) -> None:
    with path.open("w", encoding="utf-8", newline="\n") as handle:
        json.dump(data, handle, indent=2, sort_keys=True)
        handle.write("\n")


def slug(value: str) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9]+", "-", value).strip("-").lower()
    return cleaned or "request"


def finite_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def validate_context(context: dict[str, Any]) -> list[str]:
    validator = load_module(
        "validate_proposal_context",
        repo_root() / "tools" / "proposal_context_validator" / "validate_proposal_context.py",
    )
    return list(validator.validate(context))


def validate_proposal(proposal: dict[str, Any]) -> list[str]:
    validator = load_module(
        "validate_proposal",
        repo_root() / "tools" / "proposal_validator" / "validate_proposal.py",
    )
    return list(validator.validate(proposal))


def request_id_for_context(context: dict[str, Any]) -> str:
    request = context["request"]
    identity = "|".join(
        [
            str(request["prompt"]),
            str(request["sectionId"]),
            str(request["trackId"]),
            str(request["instrumentRole"]),
        ]
    )
    digest = hashlib.sha1(identity.encode("utf-8")).hexdigest()[:12]
    return f"codex-proposal:{slug(request['sectionId'])}:{slug(request['trackId'])}:{digest}"


def context_digest(context: dict[str, Any]) -> str:
    canonical = json.dumps(context, sort_keys=True, separators=(",", ":"))
    return hashlib.sha1(canonical.encode("utf-8")).hexdigest()


def context_file_digest(path: Path) -> str:
    return hashlib.sha1(path.read_bytes()).hexdigest()


def nonempty_string(value: object) -> bool:
    return isinstance(value, str) and bool(value)


def validate_manifest(manifest: dict[str, Any]) -> list[str]:
    issues: list[str] = []
    if manifest.get("schemaVersion") != SCHEMA_VERSION:
        issues.append(f"schemaVersion must be {SCHEMA_VERSION}")
    for field in ("requestId", "contextDigest", "contextFile", "promptFile", "expectedProposalFile"):
        if not nonempty_string(manifest.get(field)):
            issues.append(f"{field} must be a non-empty string")
    digest = manifest.get("contextDigest")
    if isinstance(digest, str) and not re.fullmatch(r"[0-9a-f]{40}", digest):
        issues.append("contextDigest must be a 40-character lowercase SHA-1 hex digest")

    request = manifest.get("request")
    if not isinstance(request, dict):
        issues.append("request must be an object")
    else:
        for field in ("prompt", "sectionId", "trackId", "instrumentRole"):
            if not nonempty_string(request.get(field)):
                issues.append(f"request.{field} must be a non-empty string")

    structure = manifest.get("structureContext")
    if not isinstance(structure, dict):
        issues.append("structureContext must be an object")
    else:
        functions = structure.get("pipelineFunctions")
        if not isinstance(functions, list):
            issues.append("structureContext.pipelineFunctions must be an array")
        else:
            for index, function in enumerate(functions):
                if not nonempty_string(function):
                    issues.append(f"structureContext.pipelineFunctions[{index}] must be a non-empty string")
        recursive_root = structure.get("recursiveRoot")
        if not isinstance(recursive_root, dict):
            issues.append("structureContext.recursiveRoot must be an object")
        else:
            for field in ("kind", "id"):
                if not isinstance(recursive_root.get(field), str):
                    issues.append(f"structureContext.recursiveRoot.{field} must be a string")
        for field in ("hasPrimitiveInventory", "hasRecursiveDecomposition"):
            if not isinstance(structure.get(field), bool):
                issues.append(f"structureContext.{field} must be a boolean")

    catalog = manifest.get("catalogContext")
    if not isinstance(catalog, dict):
        issues.append("catalogContext must be an object")
    else:
        for field in ("hasMusicalQuery", "hasQueryEvidence", "hasDetailEvidence", "hasNoteEvidence"):
            if not isinstance(catalog.get(field), bool):
                issues.append(f"catalogContext.{field} must be a boolean")

    rules = manifest.get("rules")
    if not isinstance(rules, list) or not rules:
        issues.append("rules must be a non-empty array")
    else:
        for index, rule in enumerate(rules):
            if not nonempty_string(rule):
                issues.append(f"rules[{index}] must be a non-empty string")
    return issues


def pipeline_functions(context: dict[str, Any]) -> list[str]:
    functions: list[str] = []
    steps = context.get("graph", {}).get("generationPipeline", [])
    if not isinstance(steps, list):
        return functions
    for step in steps:
        if isinstance(step, dict) and isinstance(step.get("function"), str) and step["function"]:
            functions.append(step["function"])
    return functions


def recursive_root_summary(context: dict[str, Any]) -> dict[str, str]:
    root = context.get("graph", {}).get("recursiveDecomposition", {})
    if not isinstance(root, dict):
        return {}
    return {
        "kind": root.get("kind", "") if isinstance(root.get("kind"), str) else "",
        "id": root.get("id", "") if isinstance(root.get("id"), str) else "",
    }


def build_manifest(context: dict[str, Any], digest: str | None = None) -> dict[str, Any]:
    request = context["request"]
    functions = pipeline_functions(context)
    root_summary = recursive_root_summary(context)
    catalog = context.get("catalog", {})
    has_catalog = isinstance(catalog, dict)
    return {
        "schemaVersion": SCHEMA_VERSION,
        "requestId": request_id_for_context(context),
        "contextDigest": digest if digest is not None else context_digest(context),
        "contextFile": CONTEXT_FILE,
        "promptFile": PROMPT_FILE,
        "expectedProposalFile": PROPOSAL_FILE,
        "request": {
            "prompt": request["prompt"],
            "sectionId": request["sectionId"],
            "trackId": request["trackId"],
            "instrumentRole": request["instrumentRole"],
        },
        "structureContext": {
            "pipelineFunctions": functions,
            "recursiveRoot": root_summary,
            "hasPrimitiveInventory": isinstance(context.get("graph", {}).get("primitiveInventory"), dict),
            "hasRecursiveDecomposition": bool(root_summary),
        },
        "catalogContext": {
            "hasMusicalQuery": has_catalog and isinstance(catalog.get("musicalQuery"), dict),
            "hasQueryEvidence": has_catalog and isinstance(catalog.get("queryEvidence"), dict),
            "hasDetailEvidence": has_catalog and isinstance(catalog.get("detailEvidence"), list),
            "hasNoteEvidence": has_catalog and isinstance(catalog.get("noteEvidence"), list),
        },
        "rules": [
            "Read proposal-context.json as the source of truth.",
            "Use graph.primitiveInventory, graph.generationPipeline, graph.recursiveDecomposition, catalog.musicalQuery, catalog.queryEvidence, catalog.detailEvidence, and catalog.noteEvidence when choosing material.",
            "Write exactly one musicgraph-proposal/v1 JSON object to proposal.pending.json.",
            "Keep status pending and target equal to the request target.",
            "Do not commit notes directly to any project file.",
            "Do not overwrite, delete, or replace committed notes; proposal acceptance is append-only and replacement is a separate explicit user edit in the app.",
            "Preserve sourceGraph* or sourceCatalog* fields when deriving notes from context evidence.",
            "Keep notes inside currentSection.loop and aligned with the requested instrument role.",
        ],
    }


def build_prompt(manifest: dict[str, Any]) -> str:
    request = manifest["request"]
    return "\n".join(
        [
            "# Codex Proposal Request",
            "",
            "Use `proposal-context.json` as the source of truth and write `proposal.pending.json`.",
            "Do not edit project files or commit musical material directly.",
            "Do not overwrite, delete, or replace committed notes; proposal acceptance is append-only and replacement is a separate explicit user edit in the app.",
            "Use `graph.primitiveInventory`, `graph.generationPipeline`, `graph.recursiveDecomposition`, `catalog.musicalQuery`, `catalog.queryEvidence`, `catalog.detailEvidence`, and `catalog.noteEvidence` to preserve song structure, current musical material, and old-corpus context.",
            "",
            "Required output:",
            "",
            "- JSON schema: `musicgraph-proposal/v1`",
            "- status: `pending`",
            f"- target.sectionId: `{request['sectionId']}`",
            f"- target.trackId: `{request['trackId']}`",
            f"- target.instrumentRole: `{request['instrumentRole']}`",
            "- notes: reviewable proposal notes only",
            "- provenance: preserve `sourceGraphClipId`, `sourceGraphNoteId`, `sourceCatalogPatternId`, or `sourceCatalogStartTick` when relevant",
            "- structure: keep notes inside `currentSection.loop` and aligned with the target role and section purpose",
            "- rationale: briefly name the structural basis you used, such as section purpose, subsection function, variation family, collection, call-response group, or pipeline step",
            "",
            "Important context fields:",
            "",
            "- `graph.primitiveInventory`: available structural, lineage, grouping, and function primitives",
            "- `graph.generationPipeline`: ordered functions from `complete_song` toward leaf material",
            "- `graph.recursiveDecomposition`: ordered graph tree derived from `contains` edges",
            "- `catalog.musicalQuery`: current target-track pitch, duration, and onset-interval hints",
            "- `catalog.queryEvidence`: ranked old-corpus matches when present",
            "- `catalog.detailEvidence`: compact old-corpus song, section, pattern, instance, relationship, source-settings, harmonic, and rhythmic evidence",
            "- `catalog.noteEvidence`: source-note snippets from migrated catalog graphs when present",
            "",
            "Prompt:",
            "",
            request["prompt"],
            "",
        ]
    )


def prepare_bundle(context_path: Path, out_dir: Path, overwrite: bool = False) -> dict[str, Any]:
    context = load_json(context_path)
    issues = validate_context(context)
    if issues:
        raise ValueError("context failed validation: " + "; ".join(issues))

    if out_dir.exists():
        if not overwrite:
            raise ValueError(f"{out_dir} already exists; use --overwrite to replace bundle files")
    else:
        out_dir.mkdir(parents=True)

    manifest = build_manifest(context, context_file_digest(context_path))
    shutil.copyfile(context_path, out_dir / CONTEXT_FILE)
    write_json(out_dir / MANIFEST_FILE, manifest)
    (out_dir / PROMPT_FILE).write_text(build_prompt(manifest), encoding="utf-8", newline="\n")
    return manifest


def graph_note_index(context: dict[str, Any]) -> tuple[set[str], dict[str, set[str]], set[str]]:
    clip_ids: set[str] = set()
    note_ids_by_clip: dict[str, set[str]] = {}
    all_note_ids: set[str] = set()
    clips = context.get("graph", {}).get("clips", [])
    if not isinstance(clips, list):
        return clip_ids, note_ids_by_clip, all_note_ids
    for clip in clips:
        if not isinstance(clip, dict):
            continue
        clip_id = clip.get("id")
        if not isinstance(clip_id, str) or not clip_id:
            continue
        clip_ids.add(clip_id)
        note_ids_by_clip[clip_id] = set()
        notes = clip.get("notes", [])
        if not isinstance(notes, list):
            continue
        for note in notes:
            if isinstance(note, dict) and isinstance(note.get("id"), str) and note["id"]:
                note_ids_by_clip[clip_id].add(note["id"])
                all_note_ids.add(note["id"])
    return clip_ids, note_ids_by_clip, all_note_ids


def catalog_note_evidence_index(context: dict[str, Any]) -> tuple[set[str], set[float], dict[str, set[float]]]:
    pattern_ids: set[str] = set()
    start_ticks: set[float] = set()
    ticks_by_pattern: dict[str, set[float]] = {}
    note_evidence = context.get("catalog", {}).get("noteEvidence", [])
    if not isinstance(note_evidence, list):
        return pattern_ids, start_ticks, ticks_by_pattern
    for item in note_evidence:
        if not isinstance(item, dict):
            continue
        item_pattern_id = item.get("sourcePatternId")
        if isinstance(item_pattern_id, str) and item_pattern_id:
            pattern_ids.add(item_pattern_id)
        else:
            item_pattern_id = ""
        notes = item.get("notes", [])
        if not isinstance(notes, list):
            continue
        for note in notes:
            if not isinstance(note, dict):
                continue
            note_pattern_id = note.get("sourcePatternId")
            if isinstance(note_pattern_id, str) and note_pattern_id:
                pattern_id = note_pattern_id
                pattern_ids.add(pattern_id)
            else:
                pattern_id = item_pattern_id
            source_tick = note.get("sourceStartTick")
            if finite_number(source_tick) and source_tick >= 0:
                tick = float(source_tick)
                start_ticks.add(tick)
                if pattern_id:
                    ticks_by_pattern.setdefault(pattern_id, set()).add(tick)
    return pattern_ids, start_ticks, ticks_by_pattern


def context_catalog_evidence_index(context: dict[str, Any]) -> tuple[set[str], set[str], dict[str, set[str]]]:
    song_ids: set[str] = set()
    section_ids: set[str] = set()
    sections_by_song: dict[str, set[str]] = {}

    def add(song_id: object, section_id: object = "") -> None:
        if not isinstance(song_id, str) or not song_id:
            return
        song_ids.add(song_id)
        if isinstance(section_id, str) and section_id:
            section_ids.add(section_id)
            sections_by_song.setdefault(song_id, set()).add(section_id)

    query_results = context.get("catalog", {}).get("queryEvidence", {}).get("results", [])
    if isinstance(query_results, list):
        for item in query_results:
            if isinstance(item, dict):
                add(item.get("songId"), item.get("sectionPatternId"))

    detail_evidence = context.get("catalog", {}).get("detailEvidence", [])
    if isinstance(detail_evidence, list):
        for item in detail_evidence:
            if not isinstance(item, dict):
                continue
            song_id = item.get("songId")
            add(song_id)
            matching_sections = item.get("matchingSections", [])
            if isinstance(matching_sections, list):
                for section in matching_sections:
                    if isinstance(section, dict):
                        add(song_id, section.get("sectionPatternId"))

    hints = context.get("catalog", {}).get("relevanceHints", [])
    if isinstance(hints, list):
        for item in hints:
            if not isinstance(item, dict):
                continue
            song_id = item.get("songId")
            add(song_id)
            matching_sections = item.get("matchingSections", [])
            if isinstance(matching_sections, list):
                for section in matching_sections:
                    if isinstance(section, dict):
                        add(song_id, section.get("sectionPatternId"))

    return song_ids, section_ids, sections_by_song


def validate_proposal_against_context(proposal: dict[str, Any], context: dict[str, Any]) -> list[str]:
    issues = validate_proposal(proposal)
    if issues:
        return issues

    request = context["request"]
    target = proposal.get("target", {})
    for field in ("sectionId", "trackId", "instrumentRole"):
        if target.get(field) != request.get(field):
            issues.append(f"proposal target {field} must match context request")

    if proposal.get("status") != "pending":
        issues.append("proposal status must remain pending for app review")

    prompt = proposal.get("prompt")
    if prompt is not None and prompt != request.get("prompt"):
        issues.append("proposal prompt must match context request when present")

    loop = context.get("currentSection", {}).get("loop", {})
    loop_start = loop.get("startBeat") if isinstance(loop, dict) else None
    loop_end = loop.get("endBeat") if isinstance(loop, dict) else None
    if not finite_number(loop_start) or not finite_number(loop_end) or loop_end <= loop_start:
        issues.append("context loop must be valid before proposal range checks")
        return issues

    clip_ids, note_ids_by_clip, all_note_ids = graph_note_index(context)
    source_pattern_ids, source_start_ticks, source_ticks_by_pattern = catalog_note_evidence_index(context)
    catalog_song_ids, catalog_section_ids, catalog_sections_by_song = context_catalog_evidence_index(context)

    catalog_evidence = proposal.get("catalogEvidence", [])
    if isinstance(catalog_evidence, list):
        for index, item in enumerate(catalog_evidence):
            if not isinstance(item, dict):
                continue
            song_id = item.get("songId")
            section_id = item.get("sectionPatternId")
            if isinstance(song_id, str) and song_id and song_id not in catalog_song_ids:
                issues.append(f"catalogEvidence[{index}].songId is not present in context catalog evidence")
            if isinstance(section_id, str) and section_id:
                if section_id not in catalog_section_ids:
                    issues.append(f"catalogEvidence[{index}].sectionPatternId is not present in context catalog evidence")
                elif isinstance(song_id, str) and song_id in catalog_song_ids and section_id not in catalog_sections_by_song.get(song_id, set()):
                    issues.append(f"catalogEvidence[{index}].sectionPatternId is not present for catalogEvidence songId")

    notes = proposal.get("notes", [])
    for index, note in enumerate(notes):
        if not isinstance(note, dict):
            continue
        start = note.get("startBeat")
        duration = note.get("durationBeats")
        if finite_number(start) and finite_number(duration):
            if start < loop_start or start >= loop_end or start + duration > loop_end:
                issues.append(f"notes[{index}] must fit inside currentSection.loop")

        source_clip_id = note.get("sourceGraphClipId")
        source_note_id = note.get("sourceGraphNoteId")
        if isinstance(source_clip_id, str) and source_clip_id:
            if source_clip_id not in clip_ids:
                issues.append(f"notes[{index}].sourceGraphClipId is not present in context graph")
            if isinstance(source_note_id, str) and source_note_id and source_note_id not in note_ids_by_clip.get(source_clip_id, set()):
                issues.append(f"notes[{index}].sourceGraphNoteId is not present in sourceGraphClipId")
        elif isinstance(source_note_id, str) and source_note_id and source_note_id not in all_note_ids:
            issues.append(f"notes[{index}].sourceGraphNoteId is not present in context graph")

        source_pattern_id = note.get("sourceCatalogPatternId")
        if "sourceCatalogPatternId" in note and source_pattern_id is not None:
            if not isinstance(source_pattern_id, str) or not source_pattern_id:
                issues.append(f"notes[{index}].sourceCatalogPatternId must be a non-empty string when present")
            elif source_pattern_id not in source_pattern_ids:
                issues.append(f"notes[{index}].sourceCatalogPatternId is not present in catalog note evidence")
        source_start_tick = note.get("sourceCatalogStartTick")
        if "sourceCatalogStartTick" in note and source_start_tick is not None:
            if not finite_number(source_start_tick) or source_start_tick < 0:
                issues.append(f"notes[{index}].sourceCatalogStartTick must be non-negative numeric or null")
            else:
                tick = float(source_start_tick)
                if isinstance(source_pattern_id, str) and source_pattern_id in source_pattern_ids:
                    if tick not in source_ticks_by_pattern.get(source_pattern_id, set()):
                        issues.append(
                            f"notes[{index}].sourceCatalogStartTick is not present for sourceCatalogPatternId in catalog note evidence"
                        )
                elif tick not in source_start_ticks:
                    issues.append(f"notes[{index}].sourceCatalogStartTick is not present in catalog note evidence")

    return issues


def check_bundle(bundle_dir: Path, proposal_path: Path | None = None) -> list[str]:
    manifest = load_json(bundle_dir / MANIFEST_FILE)
    manifest_issues = validate_manifest(manifest)
    if manifest_issues:
        return ["manifest " + issue for issue in manifest_issues]

    context_path = bundle_dir / manifest.get("contextFile", CONTEXT_FILE)
    context = load_json(context_path)
    context_issues = validate_context(context)
    if context_issues:
        return ["context failed validation: " + issue for issue in context_issues]

    expected_request = build_manifest(context)["requestId"]
    if manifest.get("requestId") != expected_request:
        return ["manifest requestId does not match proposal context"]
    expected_digest = context_file_digest(context_path)
    if manifest.get("contextDigest") != expected_digest:
        return ["manifest contextDigest does not match proposal context"]

    proposal_file = proposal_path if proposal_path else bundle_dir / manifest.get("expectedProposalFile", PROPOSAL_FILE)
    proposal = load_json(proposal_file)
    return validate_proposal_against_context(proposal, context)


def main() -> int:
    parser = argparse.ArgumentParser()
    subparsers = parser.add_subparsers(dest="command", required=True)

    prepare = subparsers.add_parser("prepare")
    prepare.add_argument("context", help="Path to musicgraph-proposal-context/v1 JSON")
    prepare.add_argument("--out-dir", required=True, help="Directory for the Codex proposal bundle")
    prepare.add_argument("--overwrite", action="store_true")

    check = subparsers.add_parser("check")
    check.add_argument("bundle_dir", help="Directory created by prepare")
    check.add_argument("--proposal", help="Optional proposal JSON path instead of bundle proposal.pending.json")

    args = parser.parse_args()
    try:
        if args.command == "prepare":
            manifest = prepare_bundle(Path(args.context), Path(args.out_dir), args.overwrite)
            print(f"codex proposal bundle ready: {args.out_dir}")
            print(f"requestId: {manifest['requestId']}")
            return 0
        if args.command == "check":
            issues = check_bundle(Path(args.bundle_dir), Path(args.proposal) if args.proposal else None)
            if issues:
                for issue in issues:
                    print(f"error: {issue}")
                return 1
            print("codex proposal workflow valid")
            return 0
    except (OSError, ValueError, RuntimeError) as error:
        print(f"error: {error}")
        return 1
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
