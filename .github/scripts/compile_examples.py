"""
@file      compile_examples.py
@license   MIT
@copyright Copyright (c) 2026  ShenZhen XinYuan Electronic Technology Co., Ltd
@date      2026-11-30

Compile a board's example batch and report every failure before exiting.
"""

import argparse
import json
import os
from pathlib import Path
import subprocess

from generate_build_matrix import IDENTIFIER, ROOT, sketch_path


def build_examples(root, board, examples, libraries, arduino_cli="arduino-cli"):
    if not IDENTIFIER.fullmatch(board) or not examples:
        raise ValueError("Expected a board identifier and a nonempty example batch")
    commands = []
    for example in examples:
        sketch, radio = example["sketch"], example["radio"]
        if not IDENTIFIER.fullmatch(radio):
            raise ValueError("Invalid radio identifier")
        partition_scheme = "custom" if Path(sketch).parts[0] == "factory" else "app3M_fat9M_16MB"
        path = sketch_path(root, sketch)
        fqbn = (f"esp32:esp32:{board}:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,"
                "MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,"
                f"PartitionScheme={partition_scheme},DebugLevel=none,LoopCore=1,EventsCore=1,"
                f"EraseFlash=none,JTAGAdapter=default,Revision={radio}")
        commands.append((sketch, radio, [arduino_cli, "compile", "--fqbn", fqbn,
                                 "--library", str(root), "--libraries", str(libraries), str(path)]))

    results = []
    for sketch, radio, command in commands:
        print(f"::group::Compile {board}: {sketch}", flush=True)
        print(f"Active radio: {radio}", flush=True)
        result = subprocess.run(command, cwd=root, check=False)
        print("::endgroup::", flush=True)
        passed = result.returncode == 0
        results.append((sketch, passed))
        if not passed:
            print(f"::error file=examples/{sketch}::Compilation failed for {board}", flush=True)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", required=True)
    parser.add_argument("--examples-json", required=True)
    parser.add_argument("--libraries", type=Path, required=True)
    parser.add_argument("--arduino-cli", default="arduino-cli")
    args = parser.parse_args()
    try:
        examples = json.loads(args.examples_json)
        if not isinstance(examples, list) or not args.libraries.is_dir():
            raise ValueError("Expected an example array and an existing library collection")
        results = build_examples(ROOT, args.board, examples, args.libraries, args.arduino_cli)
    except (ValueError, KeyError, TypeError, OSError) as error:
        parser.error(str(error))

    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as stream:
            stream.write(f"## {args.board} build results\n\n| Sketch | Result |\n| --- | --- |\n")
            for sketch, passed in results:
                stream.write(f"| {sketch} | {'Passed' if passed else 'Failed'} |\n")
    failed = sum(not passed for _, passed in results)
    print(f"{len(results) - failed} passed, {failed} failed", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
