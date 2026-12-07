#!/usr/bin/env python3
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.

"""
Compares two builds of the benchmark for each capture, using Valgrind's
callgrind tool:

- the CPU instructions spent in YGNodeCalculateLayout;
- the simulated data cache misses in YGNodeCalculateLayout, which the
  instruction count does not show, for example when a change makes nodes
  larger;
- the number of measure calls, which cost almost nothing in the benchmark but
  can cost more than the layout itself in an app, for example to lay out text.

Unlike time, these counts barely change from run to run, so small regressions
show up even on shared CI machines.

Usage:
  compare_instructions.py --base <benchmark> --head <benchmark> --captures <dir>
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

# Each capture is measured with the errata it was recorded with, and with no
# errata, which runs the code paths that follow the CSS specs more closely.
ERRATA_MODES = [None, "none"]

# A fixed cache geometry (size, associativity, line size), so that the
# simulated misses do not depend on the CPU of the CI machine.
CACHE_OPTIONS = [
    "--cache-sim=yes",
    "--I1=32768,8,64",
    "--D1=32768,8,64",
    "--LL=8388608,16,64",
]


@dataclass
class Counts:
    instructions: int
    # Reads and writes that miss the first-level data cache
    l1_data_misses: int
    # Instruction and data accesses that miss the last-level cache
    last_level_misses: int
    # None when the benchmark program does not report measure calls
    measure_calls: Optional[int]


def run_benchmark(benchmark: str, capture: Path, errata) -> Counts:
    with tempfile.TemporaryDirectory() as tmp:
        out_file = os.path.join(tmp, "callgrind.out")
        command = [
            os.environ.get("VALGRIND", "valgrind"),
            "--tool=callgrind",
            *CACHE_OPTIONS,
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

        result = subprocess.run(command, check=True, capture_output=True, text=True)

        events = None
        totals = None
        with open(out_file) as f:
            for line in f:
                if line.startswith("events:"):
                    events = line.split()[1:]
                match = re.match(r"^(?:totals|summary):((?: \d+)+)", line)
                if match:
                    totals = [int(value) for value in match.group(1).split()]
    if events is None or totals is None:
        raise RuntimeError(f"No event counts in callgrind output for {capture}")

    # Events that are zero are left out at the end of the line
    counts = dict(zip(events, totals + [0] * (len(events) - len(totals))))
    measure_calls = re.search(r"^Measure calls: (\d+) per run", result.stdout, re.M)
    return Counts(
        instructions=counts["Ir"],
        l1_data_misses=counts.get("D1mr", 0) + counts.get("D1mw", 0),
        last_level_misses=counts.get("ILmr", 0)
        + counts.get("DLmr", 0)
        + counts.get("DLmw", 0),
        measure_calls=int(measure_calls.group(1)) if measure_calls else None,
    )


def percent_change(base: int, head: int) -> float:
    return (head - base) / base * 100 if base else 0.0


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True, help="benchmark built from base")
    parser.add_argument("--head", required=True, help="benchmark built from PR")
    parser.add_argument("--captures", required=True, help="directory of captures")
    parser.add_argument(
        "--threshold",
        type=float,
        default=3.0,
        help="percent increase in instructions that counts as a regression",
    )
    parser.add_argument(
        "--fail-on-regression",
        action="store_true",
        help="exit with an error when a regression is found",
    )
    args = parser.parse_args()

    instruction_rows = []
    cache_rows = []
    measure_rows = []
    regressions = []
    for capture in sorted(Path(args.captures).glob("*.json")):
        for errata in ERRATA_MODES:
            base = run_benchmark(args.base, capture, errata)
            head = run_benchmark(args.head, capture, errata)
            label = errata or "as captured"
            name = f"{capture.stem} ({label})"

            change = percent_change(base.instructions, head.instructions)
            flag = ""
            if change > args.threshold:
                flag = " ⚠️"
                regressions.append(f"Instructions in {name}: {change:+.2f}%")
            instruction_rows.append(
                f"| {capture.stem} | {label} | {base.instructions:,} "
                f"| {head.instructions:,} | {change:+.2f}%{flag} |"
            )

            l1_change = percent_change(base.l1_data_misses, head.l1_data_misses)
            ll_change = percent_change(base.last_level_misses, head.last_level_misses)
            cache_rows.append(
                f"| {capture.stem} | {label} | {base.l1_data_misses:,} "
                f"| {head.l1_data_misses:,} | {l1_change:+.2f}% "
                f"| {base.last_level_misses:,} | {head.last_level_misses:,} "
                f"| {ll_change:+.2f}% |"
            )

            if base.measure_calls is None or head.measure_calls is None:
                measure_rows.append(f"| {capture.stem} | {label} | n/a | n/a | |")
                continue
            flag = ""
            if head.measure_calls > base.measure_calls:
                flag = " ⚠️"
                regressions.append(
                    f"Measure calls in {name}: "
                    f"{base.measure_calls:,} → {head.measure_calls:,}"
                )
            difference = head.measure_calls - base.measure_calls
            measure_rows.append(
                f"| {capture.stem} | {label} | {base.measure_calls:,} "
                f"| {head.measure_calls:,} | {difference:+,}{flag} |"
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
            *instruction_rows,
            "",
            f"Changes above +{args.threshold:g}% are marked with ⚠️.",
            "",
            "## Measure calls",
            "",
            "Calls to measure functions in one layout. In an app, each call can "
            "cost more than the layout itself. Lower is better.",
            "",
            "| Capture | Errata | Base | PR | Change |",
            "| --- | --- | ---: | ---: | ---: |",
            *measure_rows,
            "",
            "Any increase is marked with ⚠️.",
            "",
            "## Data cache misses",
            "",
            "Cache misses in `YGNodeCalculateLayout`, simulated by callgrind "
            "with a 32 KiB L1 data cache and an 8 MiB last-level cache. They "
            "show memory costs that the instruction count does not, for "
            "example when a change makes nodes larger. Lower is better.",
            "",
            "| Capture | Errata | L1 base | L1 PR | L1 change "
            "| Last level base | Last level PR | Last level change |",
            "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |",
            *cache_rows,
            "",
        ]
    )
    print(report)

    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a") as f:
            f.write(report)

    for regression in regressions:
        print(f"::warning title=Layout performance::{regression}")

    if regressions and args.fail_on_regression:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
