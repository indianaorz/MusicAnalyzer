#!/usr/bin/env python3
"""Scan built-in, VST3, and SoundFont instrument candidates.

This is an inventory boundary only. It does not load plugins, execute plugin
code, parse SoundFont sample data, or touch the realtime audio path.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import struct
from typing import Any


SCHEMA_VERSION = "musicgraph-instrument-catalog/v1"


def slug(value: str) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9]+", "-", value).strip("-").lower()
    return cleaned or "instrument"


def normalized_path(path: Path) -> str:
    return str(path.resolve())


def instrument_record(kind: str, name: str, path: Path | None = None, available: bool = True, warnings: list[str] | None = None) -> dict[str, Any]:
    record: dict[str, Any] = {
        "id": f"instrument:{kind}:{slug(name)}",
        "kind": kind,
        "name": name,
        "available": available,
        "warnings": warnings or [],
    }
    if path is not None:
        record["path"] = normalized_path(path)
    if kind == "vst3":
        record["pluginFormat"] = "VST3"
    elif kind == "sf2":
        record["pluginFormat"] = "SoundFont2"
    else:
        record["pluginFormat"] = "built_in"
    return record


def read_u32_le(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def iter_riff_chunks(data: bytes, start: int, end: int):
    offset = start
    while offset + 8 <= end:
        chunk_id = data[offset:offset + 4]
        chunk_size = read_u32_le(data, offset + 4)
        payload_start = offset + 8
        payload_end = payload_start + chunk_size
        if payload_end > end:
            raise ValueError("RIFF chunk extends past file end")
        yield chunk_id, payload_start, payload_end
        offset = payload_end + (chunk_size % 2)


def decode_sf2_name(raw: bytes) -> str:
    return raw.split(b"\x00", 1)[0].decode("latin-1", errors="replace").strip()


def parse_sf2_presets(path: Path) -> tuple[list[dict[str, Any]], list[str]]:
    try:
        data = path.read_bytes()
    except OSError as error:
        return [], [f"could not read SoundFont: {error}"]

    try:
        if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"sfbk":
            raise ValueError("not a RIFF sfbk SoundFont")

        presets: list[dict[str, Any]] = []
        for chunk_id, payload_start, payload_end in iter_riff_chunks(data, 12, len(data)):
            if chunk_id != b"LIST" or payload_end - payload_start < 4:
                continue
            list_type = data[payload_start:payload_start + 4]
            if list_type != b"pdta":
                continue
            for sub_id, sub_start, sub_end in iter_riff_chunks(data, payload_start + 4, payload_end):
                if sub_id != b"phdr":
                    continue
                phdr = data[sub_start:sub_end]
                if len(phdr) % 38 != 0:
                    raise ValueError("SoundFont phdr chunk size is not a multiple of 38")
                for offset in range(0, len(phdr), 38):
                    name_raw, preset, bank, _bag_index, _library, _genre, _morphology = struct.unpack_from(
                        "<20sHHHIII",
                        phdr,
                        offset,
                    )
                    name = decode_sf2_name(name_raw)
                    if name == "EOP":
                        continue
                    presets.append({"name": name, "bank": bank, "preset": preset})
                return presets, []
        return [], ["SoundFont preset header chunk not found"]
    except (struct.error, ValueError) as error:
        return [], [f"could not parse SoundFont preset directory: {error}"]


def built_in_instruments() -> list[dict[str, Any]]:
    return [
        instrument_record("builtin", "Sine"),
        instrument_record("builtin", "Square"),
    ]


def candidate_vst3_roots() -> list[Path]:
    roots: list[Path] = []
    for env_name in ("COMMONPROGRAMFILES", "ProgramFiles", "ProgramW6432"):
        value = os.environ.get(env_name)
        if value:
            roots.append(Path(value) / "VST3")
            roots.append(Path(value) / "Common Files" / "VST3")

    local_app_data = os.environ.get("LOCALAPPDATA")
    if local_app_data:
        roots.append(Path(local_app_data) / "Programs" / "Common" / "VST3")

    # Useful when running from WSL against a Windows filesystem.
    roots.extend(
        [
            Path("/mnt/c/Program Files/Common Files/VST3"),
            Path("/mnt/c/Program Files/VST3"),
            Path("/mnt/c/Program Files (x86)/Common Files/VST3"),
        ]
    )
    return dedupe_paths(roots)


def candidate_soundfont_roots() -> list[Path]:
    roots = [
        Path("soundfonts"),
        Path("assets/soundfonts"),
        Path("instruments"),
        Path("/mnt/c/Users/Public/Documents/SoundFonts"),
    ]
    documents = os.environ.get("USERPROFILE")
    if documents:
        roots.append(Path(documents) / "Documents" / "SoundFonts")
    return dedupe_paths(roots)


def dedupe_paths(paths: list[Path]) -> list[Path]:
    seen: set[str] = set()
    result: list[Path] = []
    for path in paths:
        key = str(path)
        if key not in seen:
            seen.add(key)
            result.append(path)
    return result


def scan_vst3_root(root: Path) -> list[dict[str, Any]]:
    if not root.exists():
        return []
    matches = sorted(root.rglob("*.vst3"), key=lambda item: str(item).lower())
    instruments = []
    for match in matches:
        instruments.append(instrument_record("vst3", match.stem, match))
    return instruments


def scan_soundfont_root(root: Path) -> list[dict[str, Any]]:
    if not root.exists():
        return []
    matches = sorted(root.rglob("*.sf2"), key=lambda item: str(item).lower())
    instruments = []
    for match in matches:
        record = instrument_record("sf2", match.stem, match)
        presets, warnings = parse_sf2_presets(match)
        if presets:
            record["sf2PresetCount"] = len(presets)
            record["sf2Presets"] = presets
        if warnings:
            record["warnings"].extend(warnings)
        instruments.append(record)
    return instruments


def merge_instruments(records: list[dict[str, Any]]) -> list[dict[str, Any]]:
    by_id: dict[str, dict[str, Any]] = {}
    for record in records:
        candidate = dict(record)
        base_id = str(candidate["id"])
        unique_id = base_id
        suffix = 2
        while unique_id in by_id:
            unique_id = f"{base_id}-{suffix}"
            suffix += 1
        candidate["id"] = unique_id
        by_id[unique_id] = candidate
    return [by_id[key] for key in sorted(by_id)]


def build_catalog(vst3_roots: list[Path], sf2_roots: list[Path], include_defaults: bool = True) -> dict[str, Any]:
    source_roots = {
        "vst3": [str(root) for root in vst3_roots],
        "sf2": [str(root) for root in sf2_roots],
    }
    instruments: list[dict[str, Any]] = []
    if include_defaults:
        instruments.extend(built_in_instruments())
    for root in vst3_roots:
        instruments.extend(scan_vst3_root(root))
    for root in sf2_roots:
        instruments.extend(scan_soundfont_root(root))

    merged = merge_instruments(instruments)
    return {
        "schemaVersion": SCHEMA_VERSION,
        "sourceRoots": source_roots,
        "summary": {
            "total": len(merged),
            "builtin": sum(1 for item in merged if item["kind"] == "builtin"),
            "vst3": sum(1 for item in merged if item["kind"] == "vst3"),
            "sf2": sum(1 for item in merged if item["kind"] == "sf2"),
        },
        "instruments": merged,
    }


def is_nonempty_string(value: object) -> bool:
    return isinstance(value, str) and bool(value)


def validate_catalog(data: object) -> list[str]:
    issues: list[str] = []
    if not isinstance(data, dict):
        return ["instrument catalog must be a JSON object"]
    if data.get("schemaVersion") != SCHEMA_VERSION:
        issues.append(f"schemaVersion must be {SCHEMA_VERSION}")
    summary = data.get("summary")
    if not isinstance(summary, dict):
        issues.append("summary object is required")
    instruments = data.get("instruments")
    if not isinstance(instruments, list):
        issues.append("instruments must be an array")
        return issues

    ids: set[str] = set()
    counts = {"builtin": 0, "vst3": 0, "sf2": 0}
    for index, instrument in enumerate(instruments):
        prefix = f"instruments[{index}]"
        if not isinstance(instrument, dict):
            issues.append(f"{prefix} must be an object")
            continue
        instrument_id = instrument.get("id")
        if not is_nonempty_string(instrument_id):
            issues.append(f"{prefix}.id must be a non-empty string")
        elif instrument_id in ids:
            issues.append(f"{prefix}.id must be unique")
        else:
            ids.add(instrument_id)
        kind = instrument.get("kind")
        if kind not in counts:
            issues.append(f"{prefix}.kind must be builtin, vst3, or sf2")
        else:
            counts[kind] += 1
        if not is_nonempty_string(instrument.get("name")):
            issues.append(f"{prefix}.name must be a non-empty string")
        if not isinstance(instrument.get("available"), bool):
            issues.append(f"{prefix}.available must be boolean")
        if not isinstance(instrument.get("warnings", []), list):
            issues.append(f"{prefix}.warnings must be an array")
        if kind in {"vst3", "sf2"} and not is_nonempty_string(instrument.get("path")):
            issues.append(f"{prefix}.path is required for {kind}")
        preset_count = instrument.get("sf2PresetCount")
        presets = instrument.get("sf2Presets")
        if preset_count is not None:
            if kind != "sf2":
                issues.append(f"{prefix}.sf2PresetCount is only valid for sf2 instruments")
            elif not isinstance(preset_count, int) or preset_count < 0:
                issues.append(f"{prefix}.sf2PresetCount must be a non-negative integer")
        if presets is not None:
            if kind != "sf2":
                issues.append(f"{prefix}.sf2Presets is only valid for sf2 instruments")
            elif not isinstance(presets, list):
                issues.append(f"{prefix}.sf2Presets must be an array")
            else:
                for preset_index, preset in enumerate(presets):
                    preset_prefix = f"{prefix}.sf2Presets[{preset_index}]"
                    if not isinstance(preset, dict):
                        issues.append(f"{preset_prefix} must be an object")
                        continue
                    if not is_nonempty_string(preset.get("name")):
                        issues.append(f"{preset_prefix}.name must be a non-empty string")
                    if not isinstance(preset.get("bank"), int) or preset.get("bank") < 0:
                        issues.append(f"{preset_prefix}.bank must be a non-negative integer")
                    if not isinstance(preset.get("preset"), int) or preset.get("preset") < 0:
                        issues.append(f"{preset_prefix}.preset must be a non-negative integer")
                if isinstance(preset_count, int) and preset_count != len(presets):
                    issues.append(f"{prefix}.sf2PresetCount must match sf2Presets length")

    if isinstance(summary, dict):
        expected_total = len(instruments)
        if summary.get("total") != expected_total:
            issues.append("summary.total must match instrument count")
        for kind, count in counts.items():
            if summary.get(kind) != count:
                issues.append(f"summary.{kind} must match {kind} instrument count")
    return issues


def load_json(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def main() -> int:
    parser = argparse.ArgumentParser()
    subparsers = parser.add_subparsers(dest="command", required=True)

    scan = subparsers.add_parser("scan")
    scan.add_argument("--vst3-dir", action="append", default=[], help="VST3 root to scan; may be repeated")
    scan.add_argument("--sf2-dir", action="append", default=[], help="SoundFont root to scan; may be repeated")
    scan.add_argument("--no-defaults", action="store_true", help="Do not include built-in preview instruments")

    validate = subparsers.add_parser("validate")
    validate.add_argument("catalog", help="Path to musicgraph-instrument-catalog/v1 JSON")

    args = parser.parse_args()
    if args.command == "scan":
        vst3_roots = [Path(path) for path in args.vst3_dir] if args.vst3_dir else candidate_vst3_roots()
        sf2_roots = [Path(path) for path in args.sf2_dir] if args.sf2_dir else candidate_soundfont_roots()
        catalog = build_catalog(vst3_roots, sf2_roots, include_defaults=not args.no_defaults)
        issues = validate_catalog(catalog)
        if issues:
            for issue in issues:
                print(f"error: {issue}")
            return 1
        print(json.dumps(catalog, indent=2, sort_keys=True))
        return 0

    if args.command == "validate":
        try:
            catalog = load_json(Path(args.catalog))
        except (OSError, ValueError, json.JSONDecodeError) as error:
            print(f"error: {error}")
            return 1
        issues = validate_catalog(catalog)
        if issues:
            for issue in issues:
                print(f"error: {issue}")
            return 1
        print("instrument catalog valid")
        return 0

    return 1


if __name__ == "__main__":
    raise SystemExit(main())
