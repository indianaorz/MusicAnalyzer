#!/usr/bin/env python3
"""Dependency-free validator for musicgraph-backend-readiness/v1 JSON."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re


BACKENDS = {
    "win32-preview",
    "juce-vst3",
    "sf2-sampler",
    "native-production",
    "tracktion",
}

BACKEND_CAPABILITIES = {
    "win32-preview": {
        "builtinPreview": True,
        "vst3PluginHosting": False,
        "sf2Sampling": False,
        "arrangementEngine": False,
    },
    "juce-vst3": {
        "builtinPreview": True,
        "vst3PluginHosting": True,
        "sf2Sampling": False,
        "arrangementEngine": False,
    },
    "sf2-sampler": {
        "builtinPreview": True,
        "vst3PluginHosting": False,
        "sf2Sampling": True,
        "arrangementEngine": False,
    },
    "native-production": {
        "builtinPreview": True,
        "vst3PluginHosting": True,
        "sf2Sampling": True,
        "arrangementEngine": False,
    },
    "tracktion": {
        "builtinPreview": True,
        "vst3PluginHosting": True,
        "sf2Sampling": False,
        "arrangementEngine": True,
    },
}

RENDER_MODES = {
    "unavailable",
    "builtin_preview",
    "vst3_plugin",
    "soundfont",
    "preview_fallback",
}

SUMMARY_FIELDS = (
    "totalTracks",
    "audibleTracks",
    "fallbackTracks",
    "unavailableTracks",
    "builtinPreviewTracks",
    "vst3PluginTracks",
    "soundFontTracks",
)

DIGEST_PATTERN = re.compile(r"^[0-9a-f]{16}$")


def reject_json_constant(value: str) -> None:
    raise ValueError(f"invalid JSON numeric constant: {value}")


def is_json_integer(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def is_nonempty_string(value: object) -> bool:
    return isinstance(value, str) and bool(value)


def fnv1a64_hex(payload: bytes) -> str:
    value = 14695981039346656037
    for byte in payload:
        value ^= byte
        value = (value * 1099511628211) & 0xffffffffffffffff
    return f"{value:016x}"


def resolve_input_path(path_value: str, input_root: Path | None, artifact_path: Path | None) -> Path:
    path = Path(path_value)
    if path.is_absolute():
        return path
    if input_root is not None:
        return input_root / path
    if artifact_path is not None:
        return artifact_path.parent / path
    return path


def validate_summary(summary: object) -> list[str]:
    if not isinstance(summary, dict):
        return ["summary object is required"]

    issues: list[str] = []
    for field in SUMMARY_FIELDS:
        value = summary.get(field)
        if not is_json_integer(value) or value < 0:
            issues.append(f"summary.{field} must be a non-negative integer")
    return issues


def validate_input_source(value: object, prefix: str) -> list[str]:
    if not isinstance(value, dict):
        return [f"{prefix} object is required"]

    issues: list[str] = []
    if not is_nonempty_string(value.get("path")):
        issues.append(f"{prefix}.path must be a non-empty string")
    digest = value.get("digest")
    if not isinstance(digest, str) or DIGEST_PATTERN.fullmatch(digest) is None:
        issues.append(f"{prefix}.digest must be a 16-character lowercase hex string")
    return issues


def validate_inputs(value: object) -> list[str]:
    if not isinstance(value, dict):
        return ["inputs object is required"]

    issues = validate_input_source(value.get("projectGraph"), "inputs.projectGraph")
    if "instrumentCatalog" in value:
        issues.extend(validate_input_source(value.get("instrumentCatalog"), "inputs.instrumentCatalog"))
    return issues


def verify_input_source_digest(
    value: object,
    prefix: str,
    input_root: Path | None,
    artifact_path: Path | None,
) -> list[str]:
    if not isinstance(value, dict) or not isinstance(value.get("path"), str) or not isinstance(value.get("digest"), str):
        return []

    path = resolve_input_path(value["path"], input_root, artifact_path)
    try:
        actual = fnv1a64_hex(path.read_bytes())
    except OSError as error:
        return [f"{prefix}.path could not be read for digest verification: {error}"]

    if actual != value["digest"]:
        return [f"{prefix}.digest does not match file {path} ({actual})"]
    return []


def verify_input_digests(data: object, input_root: Path | None, artifact_path: Path | None) -> list[str]:
    if not isinstance(data, dict) or not isinstance(data.get("inputs"), dict):
        return []
    inputs = data["inputs"]
    issues = verify_input_source_digest(inputs.get("projectGraph"), "inputs.projectGraph", input_root, artifact_path)
    if "instrumentCatalog" in inputs:
        issues.extend(verify_input_source_digest(inputs.get("instrumentCatalog"), "inputs.instrumentCatalog", input_root, artifact_path))
    return issues


def load_json_input_source(
    value: object,
    prefix: str,
    input_root: Path | None,
    artifact_path: Path | None,
) -> tuple[object | None, list[str]]:
    if not isinstance(value, dict) or not isinstance(value.get("path"), str):
        return None, []

    path = resolve_input_path(value["path"], input_root, artifact_path)
    try:
        with path.open("r", encoding="utf-8") as handle:
            return json.load(handle, parse_constant=reject_json_constant), []
    except (OSError, ValueError, json.JSONDecodeError) as error:
        return None, [f"{prefix}.path could not be read as JSON for semantic verification: {error}"]


def verify_project_graph_semantics(
    data: object,
    input_root: Path | None,
    artifact_path: Path | None,
) -> list[str]:
    if not isinstance(data, dict) or not isinstance(data.get("inputs"), dict):
        return []

    project, issues = load_json_input_source(
        data["inputs"].get("projectGraph"),
        "inputs.projectGraph",
        input_root,
        artifact_path,
    )
    if issues or not isinstance(project, dict):
        return issues

    if project.get("projectId") != data.get("projectId"):
        issues.append("projectId must match inputs.projectGraph.projectId")

    role_tracks = project.get("instrumentRoleTracks", [])
    if not isinstance(role_tracks, list):
        return issues + ["inputs.projectGraph.instrumentRoleTracks must be an array"]

    project_tracks: dict[str, str] = {}
    for index, track in enumerate(role_tracks):
        if not isinstance(track, dict):
            issues.append(f"inputs.projectGraph.instrumentRoleTracks[{index}] must be an object")
            continue
        track_id = track.get("id")
        instrument_slot = track.get("instrumentSlotId")
        if isinstance(track_id, str):
            project_tracks[track_id] = instrument_slot if isinstance(instrument_slot, str) else ""

    readiness_tracks = data.get("tracks", [])
    if not isinstance(readiness_tracks, list):
        return issues

    readiness_ids: set[str] = set()
    for index, track in enumerate(readiness_tracks):
        if not isinstance(track, dict) or not isinstance(track.get("trackId"), str):
            continue
        track_id = track["trackId"]
        readiness_ids.add(track_id)
        if track_id not in project_tracks:
            issues.append(f"tracks[{index}].trackId is not present in inputs.projectGraph")
            continue
        if track.get("instrumentSlotId") != project_tracks[track_id]:
            issues.append(f"tracks[{index}].instrumentSlotId must match inputs.projectGraph for {track_id}")

    missing = sorted(set(project_tracks) - readiness_ids)
    for track_id in missing:
        issues.append(f"tracks is missing project instrument role track {track_id}")
    return issues


def validate_capabilities(value: object, backend: object) -> list[str]:
    if not isinstance(value, dict):
        return ["capabilities object is required"]

    issues: list[str] = []
    for field in ("builtinPreview", "vst3PluginHosting", "sf2Sampling", "arrangementEngine"):
        if not isinstance(value.get(field), bool):
            issues.append(f"capabilities.{field} must be a boolean")

    expected = BACKEND_CAPABILITIES.get(backend) if isinstance(backend, str) else None
    if expected is not None:
        for field, expected_value in expected.items():
            if value.get(field) != expected_value:
                issues.append(f"capabilities.{field} must match backend {backend} ({str(expected_value).lower()})")
    return issues


def validate_track(track: object, index: int) -> list[str]:
    prefix = f"tracks[{index}]"
    if not isinstance(track, dict):
        return [f"{prefix} must be an object"]

    issues: list[str] = []
    if not is_nonempty_string(track.get("trackId")):
        issues.append(f"{prefix}.trackId must be a non-empty string")
    if not is_nonempty_string(track.get("instrumentSlotId")):
        issues.append(f"{prefix}.instrumentSlotId must be a non-empty string")

    render_mode = track.get("renderMode")
    if render_mode not in RENDER_MODES:
        issues.append(f"{prefix}.renderMode is invalid")

    can_render = track.get("canRenderAudibly")
    uses_fallback = track.get("usesPreviewFallback")
    if not isinstance(can_render, bool):
        issues.append(f"{prefix}.canRenderAudibly must be a boolean")
    if not isinstance(uses_fallback, bool):
        issues.append(f"{prefix}.usesPreviewFallback must be a boolean")
    if not isinstance(track.get("detail"), str):
        issues.append(f"{prefix}.detail must be a string")

    if render_mode == "unavailable" and can_render is True:
        issues.append(f"{prefix}.canRenderAudibly must be false for unavailable renderMode")
    if render_mode in {"builtin_preview", "vst3_plugin", "soundfont", "preview_fallback"} and can_render is False:
        issues.append(f"{prefix}.canRenderAudibly must be true for audible renderMode")
    if render_mode == "preview_fallback" and uses_fallback is False:
        issues.append(f"{prefix}.usesPreviewFallback must be true for preview_fallback renderMode")
    if render_mode != "preview_fallback" and uses_fallback is True:
        issues.append(f"{prefix}.usesPreviewFallback must be false unless renderMode is preview_fallback")

    return issues


def validate_track_against_capabilities(track: object, index: int, capabilities: object) -> list[str]:
    if not isinstance(track, dict) or not isinstance(capabilities, dict):
        return []

    prefix = f"tracks[{index}]"
    issues: list[str] = []
    render_mode = track.get("renderMode")
    if render_mode == "builtin_preview" and capabilities.get("builtinPreview") is not True:
        issues.append(f"{prefix}.renderMode builtin_preview requires capabilities.builtinPreview")
    if render_mode == "vst3_plugin" and capabilities.get("vst3PluginHosting") is not True:
        issues.append(f"{prefix}.renderMode vst3_plugin requires capabilities.vst3PluginHosting")
    if render_mode == "soundfont" and capabilities.get("sf2Sampling") is not True:
        issues.append(f"{prefix}.renderMode soundfont requires capabilities.sf2Sampling")
    if render_mode == "preview_fallback" and capabilities.get("builtinPreview") is not True:
        issues.append(f"{prefix}.renderMode preview_fallback requires capabilities.builtinPreview")
    return issues


def validate(
    data: object,
    *,
    verify_digests: bool = False,
    verify_project_graph: bool = False,
    input_root: Path | None = None,
    artifact_path: Path | None = None,
) -> list[str]:
    issues: list[str] = []
    if not isinstance(data, dict):
        return ["backend readiness must be a JSON object"]

    if data.get("schemaVersion") != "musicgraph-backend-readiness/v1":
        issues.append("schemaVersion must be musicgraph-backend-readiness/v1")
    if data.get("backend") not in BACKENDS:
        issues.append("backend is invalid")
    issues.extend(validate_inputs(data.get("inputs")))
    if verify_digests:
        issues.extend(verify_input_digests(data, input_root, artifact_path))
    if verify_project_graph:
        issues.extend(verify_project_graph_semantics(data, input_root, artifact_path))
    issues.extend(validate_capabilities(data.get("capabilities"), data.get("backend")))
    if not is_nonempty_string(data.get("projectId")):
        issues.append("projectId must be a non-empty string")

    summary = data.get("summary")
    issues.extend(validate_summary(summary))

    tracks = data.get("tracks")
    if not isinstance(tracks, list):
        issues.append("tracks must be an array")
        tracks = []
    else:
        for index, track in enumerate(tracks):
            issues.extend(validate_track(track, index))
            issues.extend(validate_track_against_capabilities(track, index, data.get("capabilities")))

    if isinstance(summary, dict) and all(is_json_integer(summary.get(field)) for field in SUMMARY_FIELDS):
        audible = sum(1 for track in tracks if isinstance(track, dict) and track.get("canRenderAudibly") is True)
        fallback = sum(1 for track in tracks if isinstance(track, dict) and track.get("usesPreviewFallback") is True)
        unavailable = sum(1 for track in tracks if isinstance(track, dict) and track.get("renderMode") == "unavailable")
        builtin = sum(1 for track in tracks if isinstance(track, dict) and track.get("renderMode") == "builtin_preview")
        vst3 = sum(1 for track in tracks if isinstance(track, dict) and track.get("renderMode") == "vst3_plugin")
        soundfont = sum(1 for track in tracks if isinstance(track, dict) and track.get("renderMode") == "soundfont")

        expected = {
            "totalTracks": len(tracks),
            "audibleTracks": audible,
            "fallbackTracks": fallback,
            "unavailableTracks": unavailable,
            "builtinPreviewTracks": builtin,
            "vst3PluginTracks": vst3,
            "soundFontTracks": soundfont,
        }
        for field, value in expected.items():
            if summary.get(field) != value:
                issues.append(f"summary.{field} must match tracks ({value})")

    return issues


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("readiness", help="Path to backend readiness JSON")
    parser.add_argument(
        "--verify-input-digests",
        action="store_true",
        help="Verify input digests against files referenced by the artifact",
    )
    parser.add_argument(
        "--verify-project-graph",
        action="store_true",
        help="Verify projectId and track assignments against the referenced project graph",
    )
    parser.add_argument(
        "--input-root",
        help="Base directory for relative input paths when verifying digests",
    )
    args = parser.parse_args()

    readiness_path = Path(args.readiness)
    try:
        with readiness_path.open("r", encoding="utf-8") as handle:
            data = json.load(handle, parse_constant=reject_json_constant)
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"error: {error}")
        return 1

    issues = validate(
        data,
        verify_digests=args.verify_input_digests,
        verify_project_graph=args.verify_project_graph,
        input_root=Path(args.input_root) if args.input_root else None,
        artifact_path=readiness_path,
    )
    if issues:
        for issue in issues:
            print(f"error: {issue}")
        return 1

    print("backend readiness valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
