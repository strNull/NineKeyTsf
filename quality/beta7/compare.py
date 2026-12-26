"""Independent cold, contextual and deliberately misplaced synthetic input tests."""
import argparse
import csv
import hashlib
import math
import os
import runpy
import subprocess
from collections import namedtuple
from pathlib import Path

ROOT = Path(__file__).resolve().parent
T9 = runpy.run_path(str(ROOT.parent / "run-paired.py"))["T9"]
HASHES = {
    "holdout": "239b23d7bf5c03df06aee27d7c9236d4006c439cfe128ac0e88bbd1f409b6a38",
    "challenge": "0acd2441e3d83755c68d901872e91ebbdbed828f4203aa6b876bb1280a68ac92",
}
Case = namedtuple("Case", "group prev left code target")
Row = namedtuple("Row", "prior rank written us peak private menu")


def samples(name):
    data = (ROOT / (name + ".tsv")).read_bytes()
    if hashlib.sha256(data).hexdigest() != HASHES[name]:
        raise ValueError("Changed samples")
    result = []
    for line in data.decode("utf-8").splitlines():
        group, prev, left, code, target = line.split("\t")
        result.append(Case(group, prev.replace(" ", "").translate(T9), left,
                           code.replace(" ", "").translate(T9), target))
    return result


def run(args, runtime, name, cases, shift=None, chain=False):
    wd = args.work / name
    (wd / "profile").mkdir(parents=True)
    with (wd / "queries.tsv").open("x", encoding="utf-8") as out:
        for i, case in enumerate(cases):
            left = "-"
            if shift is not None:
                other = (i ^ 1) if shift == "swap" else (i + shift) % len(cases)
                left = cases[other].left
            print(case.prev if chain else "-", left, case.code, case.target, sep="\t", file=out)
    with (wd / "rime.log").open("xb") as log:
        subprocess.run([args.exe, runtime], cwd=wd, stderr=log, check=True, timeout=240)
    result = []
    for line in (wd / "results.tsv").read_text(encoding="utf-8-sig").splitlines():
        *numbers, menu = line.split("\t")
        result.append(Row(*map(int, numbers), menu.split("|")[:-1]))
    for row, case in zip(result, cases, strict=True):
        if len(row.menu) != len(set(row.menu)):
            raise RuntimeError("Duplicate first-page text")
        if row.written != int(0 < row.rank <= 8) or (
                row.written and row.menu[row.rank - 1] != case.target):
            raise RuntimeError("Unexpected commit or selection")
    print(name, len(result), flush=True)
    return result


def compare(out, name, mode, cases, baseline, rows):
    for group in ("all", "daily", "tech"):
        ids = [i for i, c in enumerate(cases) if group in ("all", c.group)]
        ranks = [rows[i].rank for i in ids]
        nav = sum((r-1)//4 + (r-1)%4 for r in ranks if 0 < r <= 8)
        written = sum(rows[i].written for i in ids)
        pairs = sum(rows[i].rank == rows[i+1].rank == 1 for i in range(0, len(cases), 2)
                    ) if name == "challenge" and group == "all" else "-"
        out.writerow([name, mode, group, len(ids), ranks.count(1), written, sum(r > 0 for r in ranks),
                      sum(baseline[i].rank != 1 and rows[i].rank == 1 for i in ids),
                      sum(baseline[i].rank == 1 and rows[i].rank != 1 for i in ids),
                      sum(baseline[i].menu[:1] != rows[i].menu[:1] for i in ids), nav,
                      sum(len(cases[i].code) for i in ids if rows[i].written) + nav + written, pairs])


def experiment(args):
    with (args.work / "scores.tsv").open("x", encoding="utf8", newline="") as f:
        out = csv.writer(f, delimiter="\t", lineterminator="\n")
        out.writerow("set mode group n top1 top8 top64 gains losses changed nav success_keys both".split())
        for name in HASHES:
            cases = samples(name)
            base = run(args, args.baseline, name + "-base", cases)
            compare(out, name, "beta6", cases, base, base)
            conditions = [("empty", None), ("correct", 0), ("shift17", 17),
                          ("shift37", 37), ("shift53", 53)]
            if name == "challenge":
                conditions.append(("swap", "swap"))
            for mode, shift in conditions:
                rows = run(args, args.current, name + "-" + mode, cases, shift)
                for a, b in zip(base, rows, strict=True):
                    if sorted(a.menu) != sorted(b.menu) or (a.rank > 0) != (b.rank > 0):
                        raise RuntimeError(f"{name} {mode} recall changed")
                    if a.rank > 8 and a.rank != b.rank:
                        raise RuntimeError("Rank changed beyond the first page")
                    if mode == "empty" and (a.menu != b.menu or a.rank != b.rank):
                        raise RuntimeError("Unexpected change without context")
                compare(out, name, mode, cases, base, rows)
                f.flush()


def chains(args):
    with (args.work / "chains.tsv").open("x", encoding="utf8", newline="") as f:
        out = csv.writer(f, delimiter="\t", lineterminator="\n")
        out.writerow("set mode n prev64 prev1 both1 both8 both64".split())
        for name in HASHES:
            cases = samples(name)
            for mode, runtime in (("beta6", args.baseline), ("beta7", args.current)):
                rows = [run(args, runtime, f"{name}-{mode}-{i}", [case], 0, chain=True)[0]
                        for i, case in enumerate(cases)]
                out.writerow([name, mode, len(rows), sum(r.prior > 0 for r in rows),
                              sum(r.prior == 1 for r in rows),
                              *(sum(0 < r.prior <= n and 0 < r.rank <= n for r in rows) for n in (1, 8, 64))])
                f.flush()


def timings(args):
    # Each condition sees the same 200 target codes in a fresh process per block.
    cases = samples("holdout") + samples("challenge")
    groups = {"base": [], "empty": [], "correct": []}
    for i, mode in enumerate(("base", "empty", "correct", "correct", "empty", "base")):
        runtime = args.baseline if mode == "base" else args.current
        groups[mode].extend(run(args, runtime, f"{i}-{mode}", cases, 0 if mode == "correct" else None))
    with (args.work / "timing.tsv").open("x", encoding="utf8", newline="") as f:
        out = csv.writer(f, delimiter="\t", lineterminator="\n")
        out.writerow("mode n median_us p95_us max_us peak_bytes max_private_bytes".split())
        for mode, rows in groups.items():
            times = sorted(r.us for r in rows)
            out.writerow([mode, len(times), times[(len(times)-1)//2], times[math.ceil(.95*len(times))-1],
                          times[-1], max(r.peak for r in rows), max(r.private for r in rows)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("scores", "chains", "timing"))
    for name in ("exe", "baseline", "current", "work"):
        parser.add_argument(name, type=lambda path: Path(path).resolve())
    args = parser.parse_args()
    for var in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if var in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[var]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in
                       (args.exe, args.baseline, args.current, args.work)):
                    parser.error("Use isolated test builds only")
    if args.work.exists() or args.baseline == args.current or any(
            run in args.work.parents or not (run/"user/build/nine_key_probe.schema.yaml").is_file()
            for run in (args.baseline, args.current)):
        parser.error("Expected separate prepared builds and a fresh work directory")
    args.work.mkdir(parents=True)
    {"scores": experiment, "chains": chains, "timing": timings}[args.mode](args)
