"""Pair RC.1 soak traces by completed iteration, including the action before each first key."""
import argparse
import contextlib
import csv
import math
from collections import defaultdict
from pathlib import Path
import runpy

SOAK = runpy.run_path(str(Path(__file__).resolve().parents[1] / "rc1/soak.py"))


def read(path, cases):
    # Check the complete trace and log first, even if the other run ended sooner.
    with contextlib.redirect_stdout(None):
        SOAK["report"](path, cases)
    actions, rounds = [], []
    with (path / "trace.tsv").open(encoding="ascii") as stream:
        for phase, *values in csv.reader(stream, delimiter="\t"):
            if phase == "sample":
                continue
            i, row, *data = map(int, values)
            if phase == "digit":
                pos, engine, menu, reading = data
                if pos == 1:
                    rounds.append((row, [], []))
                rounds[i][1].append(engine + menu + reading)
            else:
                rounds[i][2].append((phase, data[0]))
                if phase not in ("reject", "edit"):
                    actions.append(phase)
    return rounds, actions


def compare(a, b, cases, stats):
    left, right = read(a, cases), read(b, cases)
    for i, (first, second) in enumerate(zip(left[0], right[0])):
        if (first[0] != second[0] or [x for x, _ in first[2]] != [x for x, _ in second[2]]):
            raise RuntimeError(f"Action mismatch at iteration {i}")
        previous = left[1][i-1] if i else "startup"
        for name, (row, keys, steps) in zip("ab", (first, second)):
            code = cases[row].code
            stats[name, "first"].append(keys[0])
            stats[name, "after_" + previous].append(keys[0])
            stats[name, "rest"].extend(keys[1:])
            stats[name, "total_keys"].append(sum(keys))
            for j, us in enumerate(keys[1:], 2):
                stats[name, "44" if code[j-2:j] == "44" else "other"].append(us)
            for action, us in steps:
                stats[name, action].append(us)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pairs", nargs="+", type=Path, help="A1 B1 [A2 B2 ...]")
    args = parser.parse_args()
    if len(args.pairs) % 2:
        parser.error("Expected complete pairs")
    data = defaultdict(list)
    for a, b in zip(args.pairs[::2], args.pairs[1::2], strict=True):
        compare(a, b, SOAK["samples"](), data)
    print("side\tphase\tn\tp50_us\tp95_us\tp99_us\tmax_us\tover20ms\tover50ms")
    for key, times in sorted(data.items()):
        t = sorted(times)
        print(*key, len(t), *(t[math.ceil(p * len(t)) - 1] for p in (.5, .95, .99, 1)),
              sum(v > 20000 for v in t), sum(v > 50000 for v in t), sep="\t")
