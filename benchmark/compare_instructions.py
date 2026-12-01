#!/usr/bin/env python3
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.

"""
Compares how many CPU instructions two builds of the benchmark spend in
YGNodeCalculateLayout for each capture, using Valgrind's callgrind tool.

Unlike time, the instruction count barely changes from run to run, so small
regressions show up even on shared CI machines.

Usage:
  compare_instructions.py --base <benchmark> --head <benchmark> --captures <dir>
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

# Each capture is measured with the errata it was recorded with, and with no
# errata, which runs the code paths that follow the CSS specs more closely.
ERRATA_MODES = [None, "none"]


def count_instructions(benchmark: str, capture: Path, errata) -> int:
    with tempfile.TemporaryDirectory() as tmp:
        out_file = os.path.join(tmp, "callgrind.out")
        command = [
            os.environ.get("VALGRIND", "valgrind"),
            "--tool=callgrind",
            "--collect-atstart=no",
            "--toggle-collect=YGNodeCalculateLayout",
            f"--callgrind-out-file={out_file}",
            benchmark,
            "--repetitions",
            "1",
        ]
        if errata is not None:
            command += ["--errata", errata]
        command.append(str(capture))

        subprocess.run(command, check=True, capture_output=True)

        with open(out_file) as f:
            for line in f:
                match = re.match(r"^(?:totals|summary): (\d+)", line)
                if match:
                    return int(match.group(1))
    raise RuntimeError(f"No instruction count in callgrind output for {capture}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True, help="benchmark built from base")
    parser.add_argument("--head", required=True, help="benchmark built from PR")
    parser.add_argument("--captures", required=True, help="directory of captures")
    parser.add_argument(
        "--threshold",
        type=float,
        default=3.0,
        help="percent increase that counts as a regression",
    )
    parser.add_argument(
        "--fail-on-regression",
        action="store_true",
        help="exit with an error when a regression is found",
    )
    args = parser.parse_args()

    rows = []
    regressions = []
    for capture in sorted(Path(args.captures).glob("*.json")):
        for errata in ERRATA_MODES:
            base = count_instructions(args.base, capture, errata)
            head = count_instructions(args.head, capture, errata)
            change = (head - base) / base * 100 if base else 0.0
            label = errata or "as captured"
            flag = ""
            if change > args.threshold:
                flag = " ⚠️"
                regressions.append(f"{capture.stem} ({label}): {change:+.2f}%")
            rows.append(
                f"| {capture.stem} | {label} | {base:,} | {head:,} "
                f"| {change:+.2f}%{flag} |"
            )

    report = "\n".join(
        [
            "## Layout instruction count",
            "",
            "Instructions spent in `YGNodeCalculateLayout`, counted with "
            "Valgrind (callgrind). Lower is better.",
            "",
            "| Capture | Errata | Base | PR | Change |",
            "| --- | --- | ---: | ---: | ---: |",
            *rows,
            "",
            f"Changes above +{args.threshold:g}% are marked with ⚠️.",
            "",
        ]
    )
    print(report)

    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a") as f:
            f.write(report)

    for regression in regressions:
        print(f"::warning title=Layout instruction count::{regression}")

    if regressions and args.fail_on_regression:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
