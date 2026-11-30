"""
@file      generate_build_matrix.py
@license   MIT
@copyright Copyright (c) 2026  ShenZhen XinYuan Electronic Technology Co., Ltd
@date      2026-11-30

Select supported example builds and batch them by board for GitHub Actions.
"""

import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[2]
IDENTIFIER = re.compile(r"[A-Za-z0-9_]+\Z")


def read_names(path):
    values = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(values, list) or not values:
        raise ValueError(f"{path}: expected a nonempty array")
    if any(not isinstance(value, str) or not value for value in values):
        raise ValueError(f"{path}: entries must be nonempty strings")
    if len(set(values)) != len(values):
        raise ValueError(f"{path}: duplicate entries")
    return values


def sketch_path(root, sketch):
    relative = Path(sketch)
    if relative.is_absolute() or ".." in relative.parts or relative.suffix != ".ino":
        raise ValueError(f"Invalid example path: {sketch}")
    path = root / "examples" / relative
    if not path.is_file():
        raise ValueError(f"Example does not exist: {sketch}")
    return path


def example_config(path):
    config = path.parent / "ci.json"
    data = json.loads(config.read_text(encoding="utf-8")) if config.exists() else {}
    if not isinstance(data, dict):
        raise ValueError(f"{config}: expected an object")
    targets = data.get("targets", {})
    if not isinstance(targets, dict) or any(type(value) is not bool for value in targets.values()):
        raise ValueError(f"{config}: targets must map board names to booleans")
    radio = data.get("active_radio", "Radio_SX1262")
    if not isinstance(radio, str) or not IDENTIFIER.fullmatch(radio):
        raise ValueError(f"{config}: invalid active_radio")
    return targets, radio


def plan_builds(root, boards, examples, coverage, category, full_matrix=False, batch_size=5):
    if type(batch_size) is not int or batch_size < 1:
        raise ValueError("batch_size must be a positive integer")
    if not boards or len(set(boards)) != len(boards) or any(not IDENTIFIER.fullmatch(board) for board in boards):
        raise ValueError("Expected unique board identifiers")
    if len(set(examples)) != len(examples):
        raise ValueError("Duplicate examples")
    policy = coverage["categories"][category]
    if not isinstance(policy, dict) or set(policy) - {"default", "representative_examples", "all_board_examples"}:
        raise ValueError(f"Invalid coverage policy for {category}")
    if policy.get("default") not in ("all", "representative"):
        raise ValueError(f"Invalid default coverage for {category}")
    overrides = {}
    for name, mode in (("representative_examples", "representative"), ("all_board_examples", "all")):
        paths = policy.get(name, [])
        if not isinstance(paths, list) or any(not isinstance(path, str) for path in paths):
            raise ValueError(f"{name} must be an array of example paths")
        for sketch in paths:
            if sketch not in examples or sketch in overrides:
                raise ValueError(f"Unknown or repeated coverage override: {sketch}")
            overrides[sketch] = mode

    builds = {board: [] for board in boards}
    supported = 0
    for sketch in examples:
        targets, radio = example_config(sketch_path(root, sketch))
        eligible = [board for board in boards if targets.get(board, True)]
        supported += len(eligible)
        mode = overrides.get(sketch, policy["default"])
        if eligible and not full_matrix and mode == "representative":
            preferred = coverage["representative_board"]
            eligible = [preferred if preferred in eligible else eligible[0]]
        for board in eligible:
            builds[board].append({"sketch": sketch, "radio": radio})

    batches = []
    for board, selected in builds.items():
        for start in range(0, len(selected), batch_size):
            batches.append({"board": board, "batch": start // batch_size + 1,
                            "examples": selected[start:start + batch_size]})
    return {
        "matrix": {"include": batches},
        "compilations": sum(len(selected) for selected in builds.values()),
        "supported": supported,
        "unsupported": len(boards) * len(examples) - supported,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--boards-file", type=Path, required=True)
    parser.add_argument("--examples-file", type=Path, required=True)
    parser.add_argument("--coverage-file", type=Path, default=ROOT / ".github/examples/example_coverage.json")
    parser.add_argument("--category", required=True)
    parser.add_argument("--full-matrix", action="store_true")
    parser.add_argument("--batch-size", type=int, default=5)
    args = parser.parse_args()
    try:
        plan = plan_builds(ROOT, read_names(args.boards_file), read_names(args.examples_file),
                           json.loads(args.coverage_file.read_text(encoding="utf-8")),
                           args.category, args.full_matrix, args.batch_size)
    except (ValueError, KeyError, TypeError, OSError) as error:
        parser.error(str(error))

    batches = plan["matrix"]["include"]
    matrix = json.dumps(plan["matrix"], separators=(",", ":"))
    print(f"{args.category}: {plan['compilations']} compilations in {len(batches)} jobs; "
          f"{plan['unsupported']} unsupported combinations excluded")
    output = os.environ.get("GITHUB_OUTPUT")
    if output:
        with open(output, "a", encoding="utf-8") as stream:
            stream.write(f"matrix={matrix}\nhas_builds={str(bool(batches)).lower()}\n")
    else:
        print(matrix)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        counts = Counter()
        for batch in batches:
            counts[batch["board"]] += len(batch["examples"])
        with open(summary, "a", encoding="utf-8") as stream:
            stream.write(f"## {args.category} coverage\n\n")
            stream.write(f"Mode: {'full matrix' if args.full_matrix else 'default coverage'}. "
                         f"{plan['compilations']} compilations in {len(batches)} jobs; "
                         f"{plan['unsupported']} unsupported combinations excluded.\n\n")
            stream.write("| Board | Compilations |\n| --- | ---: |\n")
            for board, count in counts.items():
                stream.write(f"| {board} | {count} |\n")


if __name__ == "__main__":
    main()
