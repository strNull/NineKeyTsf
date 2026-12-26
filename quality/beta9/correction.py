"""Repeat or reverse an explicit choice under a misleading synthetic hint.

Each old homophone pair is screened in both directions. A/B are intended
words for hints A/B respectively. Both selections are made under hint B.
Each run starts a process, reusing only that case's synthetic test profile.
The suppress columns compare the current first choice under hint B with the
unassisted choice for the same profile. No veto is recorded or applied.
"""
import argparse
import csv
import os
import runpy
import subprocess
from collections import defaultdict
from pathlib import Path

OLD = runpy.run_path(str(Path(__file__).resolve().parents[1] / "beta7/compare.py"))


def test(args):
    cases = OLD["samples"]("challenge")
    stages = defaultdict(list)
    for i, a in enumerate(cases):
        b = cases[i ^ 1]
        if a.code != b.code or a.target == b.target:
            raise ValueError("Expected distinct same-code alternatives")

        def run(profile, action="probe"):
            wd = args.work / str(i) / profile
            (wd / "profile").mkdir(exist_ok=True, parents=True)
            with (wd / "rime.log").open("ab") as log:
                output = subprocess.check_output(
                    [args.exe, args.runtime, a.code, a.left, a.target, b.left, b.target, action],
                    cwd=wd, stderr=log, timeout=60)
            ranks = tuple(map(int, output.split()))
            if len(ranks) != 6 or any(r < 0 or r > 8 for r in ranks):
                raise ValueError("Expected three first-page rank pairs")
            return ranks

        before = run("screen")
        # Hint B promoted B over the unassisted first word. A remains selectable.
        if not (before[1] == 1 and before[5] != 1 and before[0] > 1):
            continue
        stages["before"].append(before)
        for mode in ("private", "learn"):
            for phase, action in (("now", mode), ("restart", "probe")):
                ranks = run(mode, action)
                if mode == "private" and ranks != before:
                    raise RuntimeError("A private selection changed the two tested ranks")
                stages[mode + "_" + phase].append(ranks)
        for phase, action in (("now", "reverse"), ("restart", "probe")):
            stages["reverse_" + phase].append(run("learn", action))
    if not stages:
        raise RuntimeError("No eligible cases")
    with (args.work / "correction.tsv").open("x", encoding="utf8", newline="") as f:
        out = csv.writer(f, delimiter="\t", lineterminator="\n")
        out.writerow(("stage screened n hintB_A hintB_B hintA_A hintA_B empty_A empty_B "
                      "both_natural suppress_gain_A suppress_loss_A").split())
        for stage, rows in stages.items():
            out.writerow([stage, len(cases), len(rows),
                          *(col.count(1) for col in zip(*rows, strict=True)),
                          sum(r[1] == r[2] == 1 for r in rows),
                          sum(r[0] != 1 and r[4] == 1 for r in rows),
                          sum(r[0] == 1 and r[4] != 1 for r in rows)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "runtime", "work"):
        parser.add_argument(name, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in vars(args).values()):
                    parser.error("Use disposable test builds only")
    if (args.work.exists() or args.runtime in args.work.parents or
            not (args.runtime / "user/build/nine_key_probe.schema.yaml").is_file()):
        parser.error("Use a prepared build and a new work directory")
    args.work.mkdir(parents=True)
    test(args)
