#!/usr/bin/env python3
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.

"""
Compares the wall time of two builds of the benchmark for each capture.

Time varies from run to run, more so on shared CI machines, so the script runs
the two builds in turns for several rounds, in the order base, PR, PR, base,
and so on, so that a slow period affects both. Each round gives the ratio of
the PR's median time to the base's. The result is the median of these ratios.
A change counts only when enough rounds agree on its direction that chance is
an unlikely cause (a two-sided sign test): with 15 rounds, at least 12 must
agree. One slow round, for example when another program ran, then does not
hide a change.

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
from typing import Dict, List, Tuple

TIME_PATTERN = re.compile(r"^(\S+) (layout|relayout): median: ([\d.]+) ms", re.M)

LABELS = {"layout": "First layout", "relayout": "Relayouts"}

# Highest probability that the rounds agree this much by chance, for a change
# to count
SIGNIFICANCE = 0.05


def sign_test(agreeing: int, rounds: int) -> float:
    """Probability that at least `agreeing` of `rounds` rounds point in the same
    direction, either direction, when the builds are equally fast."""
    tail = sum(math.comb(rounds, k) for k in range(agreeing, rounds + 1))
    return min(1.0, 2 * tail / 2**rounds)


def run_benchmark(
    benchmark: str, captures: str, repetitions: int, cpu
) -> Dict[Tuple[str, str], float]:
    """Returns the median time in milliseconds of each capture and phase."""
    command = [
        benchmark,
        "--repetitions",
        str(repetitions),
        "--relayout",
        "--no-measure-delay",
        captures,
    ]
    if cpu is not None:
        command = ["taskset", "--cpu-list", str(cpu), *command]
    result = subprocess.run(command, check=True, capture_output=True, text=True)
    times = {
        (capture, phase): float(ms)
        for capture, phase, ms in TIME_PATTERN.findall(result.stdout)
    }
    if not times:
        raise RuntimeError(f"No times in the output of {benchmark}")
    return times


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True, help="benchmark built from base")
    parser.add_argument("--head", required=True, help="benchmark built from PR")
    parser.add_argument("--captures", required=True, help="directory of captures")
    parser.add_argument("--compiler", help="compiler of both builds")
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
        help="percent slowdown that counts as a regression",
    )
    args = parser.parse_args()

    heading = "# Layout time"
    if args.compiler:
        heading += f" ({args.compiler})"

    try:
        run_benchmark(args.base, args.captures, 1, args.cpu)
    except subprocess.CalledProcessError:
        report = "\n".join(
            [
                heading,
                "",
                "The base benchmark program does not support "
                "`--no-measure-delay`, so the times were not compared.",
                "",
            ]
        )
        print(report)
        write_summary(report)
        return 0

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
    regressions = []
    for key in sorted(ratios):
        capture, phase = key
        key_ratios = ratios[key]
        rounds = len(key_ratios)
        change = (statistics.median(key_ratios) - 1) * 100
        slower = sum(1 for ratio in key_ratios if ratio > 1)
        faster = sum(1 for ratio in key_ratios if ratio < 1)
        if sign_test(slower, rounds) < SIGNIFICANCE and slower > faster:
            verdict = "slower"
            if change > args.threshold:
                verdict += " ⚠️"
                regressions.append(
                    f"{LABELS[phase]} of {capture}: {change:+.2f}% "
                    f"(slower in {slower} of {rounds} rounds)"
                )
        elif sign_test(faster, rounds) < SIGNIFICANCE and faster > slower:
            verdict = "faster"
        else:
            verdict = "no clear change"
        base_ms = statistics.median(base_times[key])
        head_ms = statistics.median(head_times[key])
        rows.append(
            f"| {capture} | {LABELS[phase]} | {base_ms * 1000:,.1f} "
            f"| {head_ms * 1000:,.1f} | {change:+.2f}% "
            f"| {faster} of {rounds} | {verdict} |"
        )

    report = "\n".join(
        [
            heading,
            "",
            "Wall time of `YGNodeCalculateLayout` for each capture with the "
            "errata it was recorded with, without the time of the measure "
            f"functions. The builds ran in turns for {args.rounds} rounds of "
            f"{args.repetitions} layouts each. A change is marked faster or "
            "slower only when so many rounds agree that chance is unlikely "
            f"(sign test, p < {SIGNIFICANCE:g}). Times vary between machines, "
            "so compare the change, not the times.",
            "",
            "| Capture | Phase | Base (µs) | PR (µs) | Change "
            "| PR faster in | Result |",
            "| --- | --- | ---: | ---: | ---: | ---: | --- |",
            *rows,
            "",
            f"Clear slowdowns above +{args.threshold:g}% are marked with ⚠️.",
            "",
        ]
    )
    print(report)
    write_summary(report)

    suffix = f" ({args.compiler})" if args.compiler else ""
    for regression in regressions:
        print(f"::warning title=Layout time{suffix}::{regression}")
    return 0


def write_summary(report: str) -> None:
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a") as f:
            f.write(report)


if __name__ == "__main__":
    sys.exit(main())
