#!/usr/bin/env python3
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.

"""
Compares two builds of the benchmark for each capture, using Valgrind's
callgrind tool:

- whether the layouts of all nodes are the same;
- the number of measure calls, which cost almost nothing in the benchmark but
  can cost more than the layout itself in an app, for example to lay out text;
- the estimated CPU cycles of the first layout of a new tree: the instructions
  spent in YGNodeCalculateLayout, plus the simulated cache misses and
  mispredicted branches, each weighted by its approximate cost;
- the instructions spent in relayouts after common changes (see relayout() in
  Benchmark.cpp);
- the sizes of the node structs, which affect memory use and cache misses.

Unlike time, these counts do not change from run to run, so small regressions
show up even on shared CI machines. To compare the wall time of two builds on
a quiet machine, use compare_time.py.

Usage:
  compare_instructions.py --base <benchmark> --head <benchmark> --captures <dir>
      [--compiler <name>]
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional

# Each capture is measured with the errata it was recorded with, and with no
# errata, which runs the code paths that follow the CSS specs more closely.
ERRATA_MODES = [None, "none"]

# A fixed cache geometry (size, associativity, line size), so that the
# simulated misses do not depend on the CPU of the CI machine. The branch
# simulation models a simple predictor, so its counts show changes rather than
# the exact numbers of a real CPU.
SIMULATION_OPTIONS = [
    "--cache-sim=yes",
    "--I1=32768,8,64",
    "--D1=32768,8,64",
    "--LL=8388608,16,64",
    "--branch-sim=yes",
]

# Approximate cost in cycles of each simulated event, as in KCachegrind's cycle
# estimation: an instruction costs 1, a first-level cache miss or a
# mispredicted branch 10, and a last-level cache miss 100.
L1_MISS_CYCLES = 10
BRANCH_MISS_CYCLES = 10
LAST_LEVEL_MISS_CYCLES = 100

# Benchmark options that an older base program may not support. Without them,
# the measure functions wait for the recorded time, and callgrind counts the
# instructions of that wait, so both programs must use the same options.
NEW_OPTIONS = ["--no-measure-delay"]

STRUCTS = ["Node", "Style", "Layout results"]


@dataclass
class Run:
    instructions: int
    # Reads and writes that miss the first-level data cache
    l1_data_misses: int
    # Reads and writes that miss the last-level cache
    last_level_data_misses: int
    # Instruction fetches that miss the first-level instruction cache, and the
    # last-level cache. They grow when the code becomes larger, for example
    # after more inlining.
    l1_instruction_misses: int
    last_level_instruction_misses: int
    # Conditional and indirect branches that the simulated predictor got wrong
    branch_misses: int
    # The values below are None when the benchmark program does not report them,
    # because it was built from a base that is older than they are.
    measure_calls: Optional[int]
    layout_hash: Optional[str]
    relayout_measure_calls: Optional[int]
    relayout_hash: Optional[str]
    # Measure calls that the capture did not record, which return a fake size
    fake_measure_sizes: Optional[int]
    relayout_fake_measure_sizes: Optional[int]
    struct_sizes: Dict[str, Optional[int]]


def supports_new_options(benchmark: str, capture: Path) -> bool:
    command = [benchmark, "--repetitions", "1", "--relayout", *NEW_OPTIONS]
    result = subprocess.run([*command, str(capture)], capture_output=True, text=True)
    if result.returncode == 0:
        return True
    if "Unexpected argument" in result.stderr:
        return False
    raise RuntimeError(
        f"{benchmark} failed with exit code {result.returncode}:\n{result.stderr}"
    )


def run_benchmark(
    benchmark: str, capture: Path, errata, relayout: bool, new_options: bool
) -> Run:
    with tempfile.TemporaryDirectory() as tmp:
        out_file = os.path.join(tmp, "callgrind.out")
        command = [
            os.environ.get("VALGRIND", "valgrind"),
            "--tool=callgrind",
            # Only the first layout reports cache misses and branches. The
            # simulation does not change the instruction count, so relayout
            # runs skip it.
            *([] if relayout else SIMULATION_OPTIONS),
            "--collect-atstart=no",
            "--toggle-collect=YGNodeCalculateLayout",
            f"--callgrind-out-file={out_file}",
            benchmark,
            "--repetitions",
            "1",
        ]
        if new_options:
            command += NEW_OPTIONS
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
        last_level_data_misses=counts.get("DLmr", 0) + counts.get("DLmw", 0),
        l1_instruction_misses=counts.get("I1mr", 0),
        last_level_instruction_misses=counts.get("ILmr", 0),
        branch_misses=counts.get("Bcm", 0) + counts.get("Bim", 0),
        measure_calls=output_count("Measure calls"),
        layout_hash=output("Layout hash"),
        relayout_measure_calls=output_count("Relayout measure calls"),
        relayout_hash=output("Relayout hash"),
        fake_measure_sizes=output_count("Measure calls not in the capture"),
        relayout_fake_measure_sizes=output_count(
            "Relayout measure calls not in the capture"
        ),
        struct_sizes={name: output_count(f"{name} size") for name in STRUCTS},
    )


def estimated_cycles(run: Run) -> int:
    return (
        run.instructions
        + L1_MISS_CYCLES * (run.l1_data_misses + run.l1_instruction_misses)
        + BRANCH_MISS_CYCLES * run.branch_misses
        + LAST_LEVEL_MISS_CYCLES
        * (run.last_level_data_misses + run.last_level_instruction_misses)
    )


def format_change(base: int, head: int) -> str:
    """The change from base to head in percent, or "new" from zero."""
    if base == 0:
        return "+0.00%" if head == 0 else "new"
    return f"{(head - base) / base * 100:+.2f}%"


def exceeds(base: int, head: int, threshold: float) -> bool:
    if base == 0:
        return head > 0
    return (head - base) / base * 100 > threshold


def count_cell(base: Optional[int], head: Optional[int]) -> str:
    """A count that should not increase, such as the measure calls."""
    if base is None or head is None:
        return "n/a"
    if base == head:
        return f"{base:,}"
    return f"{base:,} → {head:,}" + (" ⚠️" if head > base else "")


def fake_cell(base: Optional[int], head: Optional[int]) -> str:
    """A count that should not change, in either direction."""
    if base is None or head is None:
        return "n/a"
    if base == head:
        return f"{base:,}"
    return f"{base:,} → {head:,} ⚠️"


def detail_cell(base: int, head: int) -> str:
    return f"{base:,} → {head:,} ({format_change(base, head)})"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True, help="benchmark built from base")
    parser.add_argument("--head", required=True, help="benchmark built from PR")
    parser.add_argument("--captures", required=True, help="directory of captures")
    parser.add_argument(
        "--base-captures",
        help="directory of the base's captures; a capture that is not in it "
        "runs on the PR's program only",
    )
    parser.add_argument(
        "--compiler",
        help="compiler of both builds, shown in the report heading",
    )
    parser.add_argument(
        "--threshold",
        type=float,
        default=3.0,
        help="percent increase in estimated cycles or relayout instructions "
        "that counts as a regression",
    )
    parser.add_argument(
        "--fail-on-regression",
        action="store_true",
        help="exit with an error when a regression is found",
    )
    args = parser.parse_args()
    # A program name without a directory would be looked up in PATH
    args.base = os.path.abspath(args.base)
    args.head = os.path.abspath(args.head)

    captures = sorted(Path(args.captures).glob("*.json"))
    if not captures:
        sys.exit(f"No captures (*.json) in {args.captures}")
    # A capture that the PR adds can use styles that the base cannot read
    base_captures = (
        {path.name for path in Path(args.base_captures).glob("*.json")}
        if args.base_captures
        else None
    )

    def is_on_base(capture: Path) -> bool:
        return base_captures is None or capture.name in base_captures

    # Both programs must use the same options, so a program that is older than
    # the options turns them off for both.
    probe = next((capture for capture in captures if is_on_base(capture)), captures[0])
    new_options = supports_new_options(args.base, probe) and supports_new_options(
        args.head, probe
    )

    rows: List[str] = []
    detail_rows: List[str] = []
    layout_changes: List[str] = []
    fake_changes: List[str] = []
    regressions: List[str] = []
    layouts_compared = False
    base_sizes: Dict[str, Optional[int]] = {}
    head_sizes: Dict[str, Optional[int]] = {}
    for capture in captures:
        for errata in ERRATA_MODES:
            label = errata or "as captured"
            name = f"{capture.stem} ({label})"
            if not is_on_base(capture):
                head = run_benchmark(args.head, capture, errata, False, new_options)
                rows.append(
                    f"| {capture.stem} | {label} | n/a | n/a | n/a | n/a | new | n/a |"
                )
                detail_rows.append(
                    f"| {capture.stem} | {label} "
                    f"| {estimated_cycles(head):,} (new) "
                    f"| {head.instructions:,} (new) | n/a | n/a | n/a | n/a |"
                )
                continue
            base = run_benchmark(args.base, capture, errata, False, new_options)
            head = run_benchmark(args.head, capture, errata, False, new_options)
            base_sizes = base.struct_sizes
            head_sizes = head.struct_sizes
            base_relayout = None
            head_relayout = None
            if new_options:
                base_relayout = run_benchmark(
                    args.base, capture, errata, True, new_options
                )
                head_relayout = run_benchmark(
                    args.head, capture, errata, True, new_options
                )

            # Layouts: compare only hashes that both programs reported
            hashes = [(base.layout_hash, head.layout_hash, "first layout")]
            if base_relayout is not None and head_relayout is not None:
                hashes.append(
                    (
                        base_relayout.relayout_hash,
                        head_relayout.relayout_hash,
                        "relayouts",
                    )
                )
            changed = []
            compared = False
            for base_hash, head_hash, layouts in hashes:
                if base_hash is None or head_hash is None:
                    continue
                compared = True
                if base_hash != head_hash:
                    changed.append(layouts)
                    layout_changes.append(f"{layouts.capitalize()} of {name}")
            layouts_compared = layouts_compared or compared
            if not compared:
                layout_cell = "n/a"
            elif changed:
                layout_cell = "⚠️ changed: " + " and ".join(changed)
            else:
                layout_cell = "same"

            # Measure calls: any increase is a regression
            measure_cell = count_cell(base.measure_calls, head.measure_calls)
            if (
                base.measure_calls is not None
                and head.measure_calls is not None
                and head.measure_calls > base.measure_calls
            ):
                regressions.append(
                    f"Measure calls in the first layout of {name}: "
                    f"{base.measure_calls:,} → {head.measure_calls:,}"
                )
            relayout_measure_cell = "n/a"
            if base_relayout is not None and head_relayout is not None:
                base_calls = base_relayout.relayout_measure_calls
                head_calls = head_relayout.relayout_measure_calls
                relayout_measure_cell = count_cell(base_calls, head_calls)
                if (
                    base_calls is not None
                    and head_calls is not None
                    and head_calls > base_calls
                ):
                    regressions.append(
                        f"Measure calls in the relayouts of {name}: "
                        f"{base_calls:,} → {head_calls:,}"
                    )

            # Fake measure sizes: the same number in both programs means that
            # both used the same fake sizes
            fake_cells = [fake_cell(base.fake_measure_sizes, head.fake_measure_sizes)]
            fake_counts = [
                (base.fake_measure_sizes, head.fake_measure_sizes, "first layout")
            ]
            if base_relayout is not None and head_relayout is not None:
                fake_cells.append(
                    fake_cell(
                        base_relayout.relayout_fake_measure_sizes,
                        head_relayout.relayout_fake_measure_sizes,
                    )
                )
                fake_counts.append(
                    (
                        base_relayout.relayout_fake_measure_sizes,
                        head_relayout.relayout_fake_measure_sizes,
                        "relayouts",
                    )
                )
            for base_count, head_count, layouts in fake_counts:
                if (
                    base_count is not None
                    and head_count is not None
                    and base_count != head_count
                ):
                    fake_changes.append(
                        f"Fake measure sizes in the {layouts} of {name}: "
                        f"{base_count:,} → {head_count:,}"
                    )
            fake_measure_cell = " / ".join(fake_cells)

            # Estimated cycles of the first layout
            base_cycles = estimated_cycles(base)
            head_cycles = estimated_cycles(head)
            cycle_cell = format_change(base_cycles, head_cycles)
            if exceeds(base_cycles, head_cycles, args.threshold):
                cycle_cell += " ⚠️"
                regressions.append(
                    f"Estimated cycles of {name}: "
                    f"{format_change(base_cycles, head_cycles)}"
                )

            # Relayout instructions. The relayout run repeats the first layout,
            # which gives the same instructions as the run without relayouts.
            relayout_cell = "n/a"
            if base_relayout is not None and head_relayout is not None:
                base_count = base_relayout.instructions - base.instructions
                head_count = head_relayout.instructions - head.instructions
                relayout_cell = format_change(base_count, head_count)
                if exceeds(base_count, head_count, args.threshold):
                    relayout_cell += " ⚠️"
                    regressions.append(
                        f"Relayout instructions of {name}: "
                        f"{format_change(base_count, head_count)}"
                    )

            rows.append(
                f"| {capture.stem} | {label} | {layout_cell} | {measure_cell} "
                f"| {relayout_measure_cell} | {fake_measure_cell} | {cycle_cell} "
                f"| {relayout_cell} |"
            )
            detail_rows.append(
                f"| {capture.stem} | {label} "
                f"| {detail_cell(base_cycles, head_cycles)} "
                f"| {detail_cell(base.instructions, head.instructions)} "
                f"| {detail_cell(base.l1_data_misses, head.l1_data_misses)} "
                f"| {detail_cell(base.l1_instruction_misses, head.l1_instruction_misses)} "
                f"| {detail_cell(base.last_level_data_misses + base.last_level_instruction_misses, head.last_level_data_misses + head.last_level_instruction_misses)} "
                f"| {detail_cell(base.branch_misses, head.branch_misses)} |"
            )

    size_rows = []
    for struct in STRUCTS:
        base_size = base_sizes.get(struct)
        head_size = head_sizes.get(struct)
        size_rows.append(f"| {struct} | {count_cell(base_size, head_size)} |")
        if base_size is not None and head_size is not None and head_size > base_size:
            regressions.append(f"Size of {struct}: {base_size:,} → {head_size:,} bytes")

    if not layouts_compared:
        summary_lines = [
            "A benchmark program is older than this report, so layouts, "
            "measure calls, relayouts and struct sizes were not compared."
        ]
    else:
        summary_lines = []
    if layout_changes:
        summary_lines.append(
            "⚠️ Some layouts differ from the base. This is expected only when "
            "the PR changes layout behavior."
        )
    if fake_changes:
        summary_lines.append(
            "⚠️ The PR asks for a different number of measurements that the "
            "capture did not record. These get a fake size, so a layout change "
            "in these rows can come from the fake sizes, not from Yoga."
        )
    if regressions:
        summary_lines.append(
            f"⚠️ {len(regressions)} possible "
            f"regression{'s' if len(regressions) != 1 else ''}. "
            f"{'They are' if len(regressions) != 1 else 'It is'} marked with ⚠️ "
            "below."
        )
    if not summary_lines:
        summary_lines.append(
            "✅ The layouts are the same as in the base, and no regressions were found."
        )

    heading = "# Layout cost"
    if args.compiler:
        heading += f" ({args.compiler})"
    report = "\n".join(
        [
            heading,
            "",
            # Separate paragraphs in Markdown
            "\n\n".join(summary_lines),
            "",
            "| Capture | Errata | Layouts | Measure calls | Relayout measure "
            "calls | Fake measure sizes | Estimated cycles | Relayout "
            "instructions |",
            "| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |",
            *rows,
            "",
            "- **Layouts:** the position and size of every node after the first "
            "layout and after the relayouts.",
            "- **Measure calls:** calls to measure functions, shown as base → PR "
            "when they change. In an app, one call can cost more than the "
            "layout itself, for example to lay out text. Any increase is marked "
            "with ⚠️.",
            "- **Fake measure sizes:** measure calls that the capture did not "
            "record, in the first layout / in the relayouts. They return 10×10, "
            "so those layouts are not the app's. The relayout at 80% width and "
            "the `none` errata ask for many of them. Both programs get the same "
            "fake sizes, so the comparison stays fair, unless the counts differ: "
            "then the row is marked with ⚠️.",
            "- **Estimated cycles:** the CPU cost of the first layout of a new "
            "tree. It adds the instructions spent in `YGNodeCalculateLayout` "
            "and the cache misses and mispredicted branches that callgrind "
            "simulates, so that a change that removes cheap instructions but "
            "adds costly misses shows as a cost.",
            "- **Relayout instructions:** instructions spent when the tree is "
            "laid out again: with no change, after one measured node is marked "
            "dirty, at 80% of the root width, and at the full width again. This "
            "covers Yoga's layout caches.",
            f"- Increases above +{args.threshold:g}% are marked with ⚠️. Lower "
            "is better.",
            "",
            "| Struct | Size in bytes |",
            "| --- | ---: |",
            *size_rows,
            "",
            "Larger structs use more memory and cause more cache misses. Any "
            "increase is marked with ⚠️.",
            "",
            "<details>",
            "<summary>Details of the first layout</summary>",
            "",
            "Each value is base → PR. Estimated cycles = instructions + "
            f"{L1_MISS_CYCLES} × L1 misses + {BRANCH_MISS_CYCLES} × "
            f"mispredicted branches + {LAST_LEVEL_MISS_CYCLES} × last-level "
            "misses, as in KCachegrind's cycle estimation. Callgrind simulates "
            "32 KiB L1 data and instruction caches, an 8 MiB last-level cache, "
            "and a simple branch predictor, so compare the changes rather than "
            "the numbers. Data misses grow, for example, when nodes become "
            "larger, and instruction misses when the code becomes larger.",
            "",
            "| Capture | Errata | Estimated cycles | Instructions | L1 data "
            "misses | L1 instruction misses | Last-level misses | Mispredicted "
            "branches |",
            "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |",
            *detail_rows,
            "",
            "</details>",
            "",
        ]
    )
    print(report)

    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a") as f:
            f.write(report)

    suffix = f" ({args.compiler})" if args.compiler else ""
    for change in layout_changes:
        print(f"::warning title=Layout changed{suffix}::{change}")
    for change in fake_changes:
        print(f"::warning title=Fake measure sizes{suffix}::{change}")
    for regression in regressions:
        print(f"::warning title=Layout performance{suffix}::{regression}")

    if regressions and args.fail_on_regression:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
