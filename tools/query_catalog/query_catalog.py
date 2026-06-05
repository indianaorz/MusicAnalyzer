#!/usr/bin/env python3
"""Query the read-only MusicGraph catalog for proposal grounding evidence."""

from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[2]
IMPORTER_PATH = REPO_ROOT / "tools" / "import_old_corpus" / "import_old_corpus.py"


def load_importer():
    spec = importlib.util.spec_from_file_location("import_old_corpus", IMPORTER_PATH)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {IMPORTER_PATH}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def load_json(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)
    if not isinstance(data, dict):
        raise ValueError(f"{path} must contain a JSON object")
    return data


def load_catalog(path: Path) -> dict[str, Any]:
    data = load_json(path)
    if data.get("schemaVersion") == "musicgraph-catalog/v1":
        return data
    importer = load_importer()
    return importer.load_catalog(path)


def text_contains(value: object, needle: str) -> bool:
    return isinstance(value, str) and needle.casefold() in value.casefold()


def normalize(value: str | None) -> str:
    return value.strip().casefold() if value else ""


def as_list(value: object) -> list:
    return value if isinstance(value, list) else []


def as_dict(value: object) -> dict:
    return value if isinstance(value, dict) else {}


def int_arg_set(args: argparse.Namespace, name: str) -> set[int]:
    value = getattr(args, name, [])
    return {item for item in value if isinstance(item, int)}


def has_musical_pattern_filters(args: argparse.Namespace) -> bool:
    return bool(
        int_arg_set(args, "pitch_class")
        or int_arg_set(args, "duration_tick")
        or int_arg_set(args, "onset_interval_tick")
    )


def role_asset_matches(section: dict[str, Any], role: str) -> list[str]:
    if not role:
        return []
    role_text = normalize(role)
    manifest = as_dict(section.get("assetManifest"))
    labels = [
        str(label)
        for label in as_list(manifest.get("assetNormalizedLabels"))
        if role_text in str(label).casefold()
    ]
    return labels


def relationship_matches(song: dict[str, Any], relationship_type: str) -> int:
    if not relationship_type:
        return 0
    relationship_counts = as_dict(song.get("relationshipsByType"))
    direct = int(relationship_counts.get(relationship_type, 0) or 0)
    if direct:
        return direct
    edge_type = {
        "contains": "parent_child",
        "repetition_of": "repetition",
        "variation_of": "variation",
        "rhythmic_variation_of": "rhythmic_variation",
        "belongs_to_family": "section_family",
    }.get(relationship_type, relationship_type)
    return int(relationship_counts.get(edge_type, 0) or 0)


def section_filter_misses(section: dict[str, Any], args: argparse.Namespace) -> bool:
    checks = (
        ("section_purpose", "sectionPurpose"),
        ("subsection_function", "subsectionFunction"),
        ("loop_policy", "loopPolicy"),
        ("section_family", "sectionFamilyId"),
        ("skeleton", "sectionSkeletonId"),
    )
    for arg_name, field_name in checks:
        expected = normalize(getattr(args, arg_name))
        if expected and normalize(section.get(field_name)) != expected:
            return True
    if args.instrument_role and not role_asset_matches(section, args.instrument_role):
        return True
    return False


def style_matches_song(song: dict[str, Any], style: str) -> bool:
    if not style:
        return True
    return (
        text_contains(song.get("songId"), style)
        or text_contains(song.get("label"), style)
        or text_contains(song.get("sourcePath"), style)
        or text_contains(song.get("path"), style)
    )


def section_result(song: dict[str, Any], section: dict[str, Any], args: argparse.Namespace) -> dict[str, Any]:
    role_labels = role_asset_matches(section, args.instrument_role)
    relationship_count = relationship_matches(song, args.relationship_type)
    score = 0
    evidence: list[str] = []

    if args.style and style_matches_song(song, args.style):
        score += 2
        evidence.append("style_text")
    if args.section_purpose and normalize(section.get("sectionPurpose")) == normalize(args.section_purpose):
        score += 6
        evidence.append("section_purpose")
    if args.instrument_role and role_labels:
        score += 5 + len(role_labels)
        evidence.append("role_asset")
    if args.subsection_function and normalize(section.get("subsectionFunction")) == normalize(args.subsection_function):
        score += 4
        evidence.append("subsection_function")
    if args.loop_policy and normalize(section.get("loopPolicy")) == normalize(args.loop_policy):
        score += 3
        evidence.append("loop_policy")
    if args.section_family and normalize(section.get("sectionFamilyId")) == normalize(args.section_family):
        score += 3
        evidence.append("section_family")
    if args.skeleton and normalize(section.get("sectionSkeletonId")) == normalize(args.skeleton):
        score += 3
        evidence.append("skeleton")
    if args.relationship_type and relationship_count:
        score += min(relationship_count, 8)
        evidence.append("relationship_type")

    return {
        "resultType": "section",
        "score": score,
        "evidence": evidence,
        "songId": song.get("songId", ""),
        "songLabel": song.get("label", ""),
        "sectionPatternId": section.get("id", ""),
        "sectionName": section.get("name", ""),
        "sectionPurpose": section.get("sectionPurpose"),
        "subsectionFunction": section.get("subsectionFunction"),
        "loopPolicy": section.get("loopPolicy"),
        "sectionFamilyId": section.get("sectionFamilyId"),
        "sectionSkeletonId": section.get("sectionSkeletonId"),
        "roleAssetLabels": role_labels,
        "relationshipTypeCount": relationship_count,
        "assetManifest": section.get("assetManifest", {}),
    }


def pitch_class_matches(pattern: dict[str, Any], pitch_classes: set[int]) -> bool:
    if not pitch_classes:
        return True
    fingerprint = as_dict(pattern.get("harmonicFingerprint"))
    unique = {
        int(value)
        for value in as_list(fingerprint.get("uniquePitchClasses"))
        if isinstance(value, int)
    }
    return bool(unique & pitch_classes)


def rhythmic_value_matches(pattern: dict[str, Any], field_name: str, values: set[int]) -> bool:
    if not values:
        return True
    fingerprint = as_dict(pattern.get("rhythmicFingerprint"))
    present = {
        int(value)
        for value in as_list(fingerprint.get(field_name))
        if isinstance(value, int)
    }
    return bool(present & values)


def pattern_filter_misses(pattern: dict[str, Any], song: dict[str, Any], args: argparse.Namespace) -> bool:
    if args.style and not style_matches_song(song, args.style):
        return True
    if args.section_purpose and normalize(pattern.get("sectionPurpose")) != normalize(args.section_purpose):
        return True
    if args.subsection_function and normalize(pattern.get("subsectionFunction")) != normalize(args.subsection_function):
        return True
    if args.loop_policy and normalize(pattern.get("loopPolicy")) != normalize(args.loop_policy):
        return True
    if args.skeleton:
        skeleton = normalize(args.skeleton)
        if normalize(pattern.get("sectionSkeletonId")) != skeleton and normalize(pattern.get("subsectionSkeletonId")) != skeleton:
            return True
    if args.instrument_role:
        role_text = normalize(args.instrument_role)
        if role_text not in normalize(pattern.get("name")) and role_text not in normalize(pattern.get("normalizedName")):
            return True
    if not pitch_class_matches(pattern, int_arg_set(args, "pitch_class")):
        return True
    if not rhythmic_value_matches(pattern, "uniqueDurationTicks", int_arg_set(args, "duration_tick")):
        return True
    return not rhythmic_value_matches(pattern, "onsetIntervalTicks", int_arg_set(args, "onset_interval_tick"))


def pattern_result(song: dict[str, Any], pattern: dict[str, Any], args: argparse.Namespace) -> dict[str, Any]:
    fingerprint = as_dict(pattern.get("harmonicFingerprint"))
    rhythmic = as_dict(pattern.get("rhythmicFingerprint"))
    matched_pcs = [
        pc for pc in as_list(fingerprint.get("uniquePitchClasses"))
        if isinstance(pc, int) and pc in int_arg_set(args, "pitch_class")
    ]
    matched_durations = [
        duration for duration in as_list(rhythmic.get("uniqueDurationTicks"))
        if isinstance(duration, int) and duration in int_arg_set(args, "duration_tick")
    ]
    matched_intervals = [
        interval for interval in as_list(rhythmic.get("onsetIntervalTicks"))
        if isinstance(interval, int) and interval in int_arg_set(args, "onset_interval_tick")
    ]
    score = 1
    evidence: list[str] = []
    if args.style:
        score += 2
        evidence.append("style_text")
    if args.section_purpose:
        score += 4
        evidence.append("section_purpose")
    if args.instrument_role:
        score += 4
        evidence.append("role_name")
    if args.subsection_function:
        score += 3
        evidence.append("subsection_function")
    if args.loop_policy:
        score += 2
        evidence.append("loop_policy")
    if args.skeleton:
        score += 2
        evidence.append("skeleton")
    if matched_pcs:
        score += 4 + len(matched_pcs)
        evidence.append("harmonic_pitch_class")
    if matched_durations:
        score += 3 + len(matched_durations)
        evidence.append("rhythmic_duration")
    if matched_intervals:
        score += 3 + len(matched_intervals)
        evidence.append("rhythmic_onset_interval")

    return {
        "resultType": "pattern",
        "score": score,
        "evidence": evidence,
        "songId": song.get("songId", ""),
        "songLabel": song.get("label", ""),
        "patternId": pattern.get("id", ""),
        "patternName": pattern.get("name", ""),
        "primitiveType": pattern.get("primitiveType"),
        "sectionPurpose": pattern.get("sectionPurpose"),
        "subsectionFunction": pattern.get("subsectionFunction"),
        "loopPolicy": pattern.get("loopPolicy"),
        "sectionSkeletonId": pattern.get("sectionSkeletonId"),
        "subsectionSkeletonId": pattern.get("subsectionSkeletonId"),
        "harmonicFingerprint": fingerprint,
        "rhythmicFingerprint": rhythmic,
        "matchedPitchClasses": matched_pcs,
        "matchedDurationTicks": matched_durations,
        "matchedOnsetIntervalTicks": matched_intervals,
    }


def query_catalog(catalog: dict[str, Any], args: argparse.Namespace) -> dict[str, Any]:
    results: list[dict[str, Any]] = []
    for song in as_list(catalog.get("songs")):
        if not isinstance(song, dict):
            continue
        if args.style and not style_matches_song(song, args.style):
            continue
        if args.relationship_type and not relationship_matches(song, args.relationship_type):
            continue

        if not has_musical_pattern_filters(args):
            for section in as_list(song.get("sectionPlans")):
                if isinstance(section, dict) and not section_filter_misses(section, args):
                    results.append(section_result(song, section, args))

        for pattern in as_list(song.get("patternDetails")):
            if isinstance(pattern, dict) and not pattern_filter_misses(pattern, song, args):
                results.append(pattern_result(song, pattern, args))

    results.sort(key=lambda item: (item["score"], item.get("songLabel", ""), item.get("sectionName", item.get("patternName", ""))), reverse=True)
    return {
        "schemaVersion": "musicgraph-catalog-query/v1",
        "query": {
            "style": args.style,
            "sectionPurpose": args.section_purpose,
            "instrumentRole": args.instrument_role,
            "subsectionFunction": args.subsection_function,
            "loopPolicy": args.loop_policy,
            "relationshipType": args.relationship_type,
            "sectionFamily": args.section_family,
            "skeleton": args.skeleton,
            "pitchClasses": getattr(args, "pitch_class", []),
            "durationTicks": getattr(args, "duration_tick", []),
            "onsetIntervalTicks": getattr(args, "onset_interval_tick", []),
        },
        "catalogSummary": catalog.get("summary", {}),
        "resultCount": min(len(results), args.limit),
        "results": results[: args.limit],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("catalog", nargs="?", default="heuristic_exports/index.json")
    parser.add_argument("--style", default="")
    parser.add_argument("--section-purpose", default="")
    parser.add_argument("--instrument-role", default="")
    parser.add_argument("--subsection-function", default="")
    parser.add_argument("--loop-policy", default="")
    parser.add_argument("--relationship-type", default="")
    parser.add_argument("--section-family", default="")
    parser.add_argument("--skeleton", default="")
    parser.add_argument("--pitch-class", type=int, action="append", default=[])
    parser.add_argument("--duration-tick", type=int, action="append", default=[])
    parser.add_argument("--onset-interval-tick", type=int, action="append", default=[])
    parser.add_argument("--limit", type=int, default=10)
    args = parser.parse_args()

    for pitch_class in args.pitch_class:
        if pitch_class < 0 or pitch_class > 11:
            raise ValueError("--pitch-class must be between 0 and 11")
    for duration_tick in args.duration_tick:
        if duration_tick <= 0:
            raise ValueError("--duration-tick must be positive")
    for onset_interval_tick in args.onset_interval_tick:
        if onset_interval_tick <= 0:
            raise ValueError("--onset-interval-tick must be positive")
    if args.limit < 1:
        raise ValueError("--limit must be at least 1")

    result = query_catalog(load_catalog(Path(args.catalog)), args)
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
