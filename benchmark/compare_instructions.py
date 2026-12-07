#!/usr/bin/env python3
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.

"""
Compares two builds of the benchmark for each capture, using Valgrind's
callgrind tool:

- the CPU instructions spent in YGNodeCalculateLayout, in the first layout of
  a new tree and in relayouts after common changes (see relayout() in
  Benchmark.cpp);
- the number of measure calls, which cost almost nothing in the benchmark but
  can cost more than the layout itself in an app, for example to lay out text;
- the simulated data cache misses in the first layout, which the instruction
  count does not show, for example when a change makes nodes larger;
- whether the layouts of all nodes are the same.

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
class Run:
    instructions: int
    # Reads and writes that miss the first-level data cache
    l1_data_misses: int
    # Reads and writes that miss the last-level cache
    last_level_misses: int
    # The values below are None when the benchmark program does not report them,
    # because it was built from a base that is older than they are.
    measure_calls: Optional[int]
    layout_hash: Optional[str]
    relayout_measure_calls: Optional[int]
    relayout_hash: Optional[str]


def run_benchmark(benchmark: str, capture: Path, errata, relayout: bool) -> Run:
    with tempfile.TemporaryDirectory() as tmp:
        out_file = os.path.join(tmp, "callgrind.out")
        command = [
            os.environ.get("VALGRIND", "valgrind"),
            "--tool=callgrind",
            # Only the first layout reports cache misses. The simulation does
            # not change the instruction count, so relayout runs skip it.
            *([] if relayout else CACHE_OPTIONS),
            "--collect-atstart=no",
            "--toggle-collect=YGNodeCalculateLayout",
            f"--callgrind-out-file={out_file}",
            benchmark,
            "--repetitions",
            "1",
        ]
        if errata is not None:
            command += ["--errata", errata]
        if relayout:
            command.append("--relayout")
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

    def output(label: str) -> Optional[str]:
        match = re.search(rf"^{label}: (\w+)", result.stdout, re.M)
        return match.group(1) if match else None

    def output_count(label: str) -> Optional[int]:
        value = output(label)
        return int(value) if value is not None else None

    return Run(
        instructions=counts["Ir"],
        l1_data_misses=counts.get("D1mr", 0) + counts.get("D1mw", 0),
        last_level_misses=counts.get("DLmr", 0) + counts.get("DLmw", 0),
        measure_calls=output_count("Measure calls"),
        layout_hash=output("Layout hash"),
        relayout_measure_calls=output_count("Relayout measure calls"),
        relayout_hash=output("Relayout hash"),
    )


def percent_change(base: int, head: int) -> float:
    return (head - base) / base * 100 if base else 0.0


def count_row(capture: str, label: str, base: Optional[int], head: Optional[int]):
    if base is None or head is None:
        return f"| {capture} | {label} | n/a | n/a | |", False
    increased = head > base
    flag = " ⚠️" if increased else ""
    return (
        f"| {capture} | {label} | {base:,} | {head:,} | {head - base:+,}{flag} |",
        increased,
    )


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
    relayout_rows = []
    measure_rows = []
    relayout_measure_rows = []
    cache_rows = []
    layout_changes = []
    layouts_compared = False
    regressions = []
    for capture in sorted(Path(args.captures).glob("*.json")):
        for errata in ERRATA_MODES:
            label = errata or "as captured"
            name = f"{capture.stem} ({label})"
            base = run_benchmark(args.base, capture, errata, relayout=False)
            head = run_benchmark(args.head, capture, errata, relayout=False)
            # A base benchmark program without the layout hash does not know
            # --relayout either, and then there is nothing to compare with.
            base_relayout = None
            head_relayout = None
            if base.layout_hash is not None:
                base_relayout = run_benchmark(args.base, capture, errata, relayout=True)
                head_relayout = run_benchmark(args.head, capture, errata, relayout=True)

            change = percent_change(base.instructions, head.instructions)
            flag = ""
            if change > args.threshold:
                flag = " ⚠️"
                regressions.append(f"Instructions in {name}: {change:+.2f}%")
            instruction_rows.append(
                f"| {capture.stem} | {label} | {base.instructions:,} "
                f"| {head.instructions:,} | {change:+.2f}%{flag} |"
            )

            # The relayout run repeats the first layout, which gives the same
            # counts as the run without relayouts.
            if base_relayout is None or head_relayout is None:
                relayout_rows.append(f"| {capture.stem} | {label} | n/a | n/a | |")
            else:
                base_count = base_relayout.instructions - base.instructions
                head_count = head_relayout.instructions - head.instructions
                change = percent_change(base_count, head_count)
                flag = ""
                if change > args.threshold:
                    flag = " ⚠️"
                    regressions.append(
                        f"Relayout instructions in {name}: {change:+.2f}%"
                    )
                relayout_rows.append(
                    f"| {capture.stem} | {label} | {base_count:,} "
                    f"| {head_count:,} | {change:+.2f}%{flag} |"
                )

            row, increased = count_row(
                capture.stem, label, base.measure_calls, head.measure_calls
            )
            measure_rows.append(row)
            if increased:
                regressions.append(
                    f"Measure calls in {name}: "
                    f"{base.measure_calls:,} → {head.measure_calls:,}"
                )
            row, increased = count_row(
                capture.stem,
                label,
                base_relayout.relayout_measure_calls if base_relayout else None,
                head_relayout.relayout_measure_calls if head_relayout else None,
            )
            relayout_measure_rows.append(row)
            if increased:
                regressions.append(
                    f"Relayout measure calls in {name}: "
                    f"{base_relayout.relayout_measure_calls:,} → "
                    f"{head_relayout.relayout_measure_calls:,}"
                )

            l1_change = percent_change(base.l1_data_misses, head.l1_data_misses)
            ll_change = percent_change(base.last_level_misses, head.last_level_misses)
            cache_rows.append(
                f"| {capture.stem} | {label} | {base.l1_data_misses:,} "
                f"| {head.l1_data_misses:,} | {l1_change:+.2f}% "
                f"| {base.last_level_misses:,} | {head.last_level_misses:,} "
                f"| {ll_change:+.2f}% |"
            )

            # Compare only hashes that both programs reported
            hashes = [(base.layout_hash, head.layout_hash, "First layout")]
            if base_relayout is not None and head_relayout is not None:
                hashes.append(
                    (
                        base_relayout.relayout_hash,
                        head_relayout.relayout_hash,
                        "Relayouts",
                    )
                )
            for base_hash, head_hash, layouts in hashes:
                if base_hash is None or head_hash is None:
                    continue
                layouts_compared = True
                if base_hash != head_hash:
                    layout_changes.append(f"{layouts} in {name}")

    if not layouts_compared:
        layout_report = [
            "The base benchmark program does not report layouts, so they were "
            "not compared.",
        ]
    elif layout_changes:
        layout_report = [
            "⚠️ These layouts differ from the base. This is expected only when "
            "the PR changes layout behavior.",
            "",
            *[f"- {change}" for change in layout_changes],
        ]
    else:
        layout_report = ["All layouts and relayouts are the same as in the base."]

    report = "\n".join(
        [
            "## Layouts",
            "",
            "Compares the position and size of every node after the first "
            "layout and after each relayout.",
            "",
            *layout_report,
            "",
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
            "## Relayout instruction count",
            "",
            "Instructions spent in `YGNodeCalculateLayout` when the tree is laid "
            "out again: with no change, after one measured node is marked dirty, "
            "at 80% of the root width, and at the full width again. Lower is "
            "better.",
            "",
            "| Capture | Errata | Base | PR | Change |",
            "| --- | --- | ---: | ---: | ---: |",
            *relayout_rows,
            "",
            f"Changes above +{args.threshold:g}% are marked with ⚠️.",
            "",
            "## Measure calls",
            "",
            "Calls to measure functions. In an app, each call can cost more than "
            "the layout itself. Lower is better. Any increase is marked with ⚠️.",
            "",
            "### First layout",
            "",
            "| Capture | Errata | Base | PR | Change |",
            "| --- | --- | ---: | ---: | ---: |",
            *measure_rows,
            "",
            "### Relayouts",
            "",
            "| Capture | Errata | Base | PR | Change |",
            "| --- | --- | ---: | ---: | ---: |",
            *relayout_measure_rows,
            "",
            "## Data cache misses",
            "",
            "Cache misses in `YGNodeCalculateLayout` in the first layout, "
            "simulated by callgrind with a 32 KiB L1 data cache and an 8 MiB "
            "last-level cache. They show memory costs that the instruction count "
            "does not, for example when a change makes nodes larger. Lower is "
            "better.",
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

    for change in layout_changes:
        print(f"::warning title=Layout changed::{change}")
    for regression in regressions:
        print(f"::warning title=Layout performance::{regression}")

    if regressions and args.fail_on_regression:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
