"""Split slow long-input keys by engine call on a disposable synthetic profile."""
import argparse
import csv
import math
import os
import runpy
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PAIR = runpy.run_path(str(ROOT / "run-paired.py"))


def profile(args):
    text = (ROOT / "beta4/holdout.tsv").read_text(encoding="utf-8")
    cases = [q for q in PAIR["queries"](text) if q.group == "sentence"]
    requests = cases * 3
    (args.work / "paired-profile").mkdir(parents=True)
    results = PAIR["run_worker"](args.exe, args.runtime, args.work, "stages", requests)
    groups = {k: [] for k in ("all", "first", "rest", "rest_579", "rest_other")}
    for case, row in zip(requests, results, strict=True):
        if len(row) != len(case.code) * 3:
            raise ValueError("Missing stage measurements")
        for i, key in enumerate(case.code):
            times = row[3*i:3*i+3]
            groups["all"].append(times)
            groups["first" if i == 0 else "rest"].append(times)
            if i:
                groups["rest_579" if key in "579" else "rest_other"].append(times)
    with (args.work / "stages.tsv").open("x", encoding="utf8", newline="") as f:
        out = csv.writer(f, delimiter="\t", lineterminator="\n")
        out.writerow("group stage n total_us median_us p95_us over_20ms".split())
        for group, rows in groups.items():
            for name, col in zip(("Key", "LoadCandidates", "LoadReadings"), zip(*rows), strict=True):
                s = sorted(col)
                n = len(s)
                out.writerow([group, name, n, sum(s), s[(n-1)//2], s[math.ceil(n*.95)-1],
                              sum(t > 20000 for t in s)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("exe", "runtime", "work"):
        parser.add_argument(arg, type=lambda path: Path(path).resolve())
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
    profile(args)
