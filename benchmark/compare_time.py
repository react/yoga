#!/usr/bin/env python3
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.

"""
Compares the wall time of two builds of the benchmark for each capture. Use it
on a quiet machine to check a PR that claims to make layouts faster.

This is not a CI check. On shared CI machines, two builds of the same code can
differ by 2% or more in all rounds, for example because the two programs are
in different places in memory. compare_instructions.py gives counts that do
not change from run to run.

Time varies from run to run, so the script runs the two builds in turns for
several rounds, in the order base, PR, PR, base, and so on, so that a slow
period affects both. Each round gives the ratio of the PR's median time to the
base's. The result is the median of these ratios. A change counts only when
enough rounds agree on its direction that chance is an unlikely cause (a
two-sided sign test): with 15 rounds and no ties, at least 12 must agree. One
slow round, for example when another program ran, then does not hide a change.
But about 1 row in 20 shows a change by chance, so trust a small change only
when it repeats, for example in a second run or in similar captures.

To check how much the machine varies, compare the base with a copy of itself
in another file. With the same file on both sides, the check cannot show the
differences between two programs.

The measure functions do not wait for the recorded time (--no-measure-delay),
so only Yoga's own work is timed. compare_instructions.py counts the measure
calls.

Usage:
  compare_time.py --base <benchmark> --head <benchmark> --captures <dir>
      [--rounds N] [--repetitions N] [--cpu N]
"""

import argparse
import math
import os
import re
import statistics
import subprocess
import sys
from collections import defaultdict
from pathlib import Path
from typing import Dict, List, Tuple

TIME_PATTERN = re.compile(r"^(\S+) (layout|relayout): median: ([\d.]+) ms", re.M)

LABELS = {"layout": "First layout", "relayout": "Relayouts"}

# Highest probability that the rounds agree this much by chance, for a change
# to count
SIGNIFICANCE = 0.05


def sign_test(agreeing: int, rounds: int) -> float:
    """Probability that at least `agreeing` of `rounds` rounds point in the same
    direction, either direction, when the builds are equally fast."""
    if rounds == 0:
        return 1.0
    tail = sum(math.comb(rounds, k) for k in range(agreeing, rounds + 1))
    return min(1.0, 2 * tail / 2**rounds)


def benchmark_command(benchmark: str, path: str, repetitions: int, cpu) -> List[str]:
    command = [
        benchmark,
        "--repetitions",
        str(repetitions),
        "--relayout",
        "--no-measure-delay",
        path,
    ]
    if cpu is not None:
        command = ["taskset", "--cpu-list", str(cpu), *command]
    return command


def run_benchmark(
    benchmark: str, captures: str, repetitions: int, cpu
) -> Dict[Tuple[str, str], float]:
    """Returns the median time in milliseconds of each capture and phase."""
    result = subprocess.run(
        benchmark_command(benchmark, captures, repetitions, cpu),
        check=True,
        capture_output=True,
        text=True,
    )
    times = {
        (capture, phase): float(ms)
        for capture, phase, ms in TIME_PATTERN.findall(result.stdout)
    }
    if not times:
        raise RuntimeError(f"No times in the output of {benchmark}")
    return times


def check_options(benchmark: str, captures: str, cpu) -> None:
    """Exits with a message when the program is older than the options."""
    path = Path(captures)
    capture = next(iter(sorted(path.glob("*.json"))), path) if path.is_dir() else path
    result = subprocess.run(
        benchmark_command(benchmark, str(capture), 1, cpu),
        capture_output=True,
        text=True,
    )
    if result.returncode == 0:
        return
    if "Unexpected argument" in result.stderr:
        sys.exit(
            f"{benchmark} does not support --relayout and --no-measure-delay. "
            "Build it with the benchmark program of this script's revision."
        )
    raise RuntimeError(
        f"{benchmark} failed with exit code {result.returncode}:\n{result.stderr}"
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True, help="benchmark built from base")
    parser.add_argument("--head", required=True, help="benchmark built from PR")
    parser.add_argument("--captures", required=True, help="directory of captures")
    parser.add_argument("--rounds", type=int, default=15)
    parser.add_argument(
        "--repetitions",
        type=int,
        default=100,
        help="layouts of each capture per run; each run reports their median",
    )
    parser.add_argument(
        "--cpu", type=int, help="run on this CPU only (Linux, with taskset)"
    )
    parser.add_argument(
        "--threshold",
        type=float,
        default=2.0,
        help="percent slowdown that is marked when it is clear",
    )
    args = parser.parse_args()
    # A program name without a directory would be looked up in PATH
    args.base = os.path.abspath(args.base)
    args.head = os.path.abspath(args.head)

    check_options(args.base, args.captures, args.cpu)
    check_options(args.head, args.captures, args.cpu)

    ratios: Dict[Tuple[str, str], List[float]] = defaultdict(list)
    base_times: Dict[Tuple[str, str], List[float]] = defaultdict(list)
    head_times: Dict[Tuple[str, str], List[float]] = defaultdict(list)
    for round_index in range(args.rounds):
        # Alternate the order so that neither build always runs first
        if round_index % 2 == 0:
            base = run_benchmark(args.base, args.captures, args.repetitions, args.cpu)
            head = run_benchmark(args.head, args.captures, args.repetitions, args.cpu)
        else:
            head = run_benchmark(args.head, args.captures, args.repetitions, args.cpu)
            base = run_benchmark(args.base, args.captures, args.repetitions, args.cpu)
        for key in sorted(base.keys() & head.keys()):
            base_times[key].append(base[key])
            head_times[key].append(head[key])
            if base[key] > 0:
                ratios[key].append(head[key] / base[key])

    rows = []
    for key in sorted(ratios):
        capture, phase = key
        key_ratios = ratios[key]
        change = (statistics.median(key_ratios) - 1) * 100
        slower = sum(1 for ratio in key_ratios if ratio > 1)
        faster = sum(1 for ratio in key_ratios if ratio < 1)
        tied = len(key_ratios) - slower - faster
        # The sign test leaves out ties
        if slower > faster and sign_test(slower, slower + faster) < SIGNIFICANCE:
            verdict = "slower"
            if change > args.threshold:
                verdict += " ⚠️"
        elif faster > slower and sign_test(faster, slower + faster) < SIGNIFICANCE:
            verdict = "faster"
        else:
            verdict = "no clear change"
        base_ms = statistics.median(base_times[key])
        head_ms = statistics.median(head_times[key])
        rows.append(
            f"| {capture} | {LABELS[phase]} | {base_ms * 1000:,.1f} "
            f"| {head_ms * 1000:,.1f} | {change:+.2f}% "
            f"| {faster} / {slower} / {tied} | {verdict} |"
        )

    print(
        "\n".join(
            [
                "Wall time of `YGNodeCalculateLayout` for each capture with the "
                "errata it was recorded with, without the time of the measure "
                f"functions. The builds ran in turns for {args.rounds} rounds of "
                f"{args.repetitions} layouts each. A change is marked faster or "
                "slower only when so many rounds agree that chance is unlikely "
                f"(sign test, p < {SIGNIFICANCE:g}).",
                "",
                "| Capture | Phase | Base (µs) | PR (µs) | Change "
                "| Rounds faster / slower / tied | Result |",
                "| --- | --- | ---: | ---: | ---: | ---: | --- |",
                *rows,
                "",
                f"Clear slowdowns above +{args.threshold:g}% are marked with ⚠️. "
                "About 1 row in 20 shows a change by chance, so run the script "
                "again before you trust a small change.",
            ]
        )
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
