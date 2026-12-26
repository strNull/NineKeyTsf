"""Time independent engine replays serially in ABBA order, without installing either build."""
import argparse
import csv
import math
import os
import runpy
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

QUALITY = Path(__file__).resolve().parents[1]


def percentile(values, p):
    return sorted(values)[math.ceil(len(values)*p/100)-1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("paired", "perf", "baseline", "current", "work"):
        parser.add_argument(name, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in vars(args).values()):
                    parser.error("Use isolated builds only")
    runs = {"A": args.baseline, "B": args.current}
    if args.work.exists() or args.current == args.baseline or any(
            run in args.work.parents or not (run/"user/build/nine_key_probe.schema.yaml").is_file()
            for run in runs.values()):
        parser.error("Use two prepared builds and a new, separate work directory")
    args.work.mkdir(parents=True)
    paired = runpy.run_path(str(QUALITY/"run-paired.py"))
    old = (QUALITY/"beta4/holdout.tsv").read_text(encoding="utf-8")
    sentences = [q for q in paired["queries"](old) if q.group == "sentence"]
    measures = defaultdict(list)
    for i, tag in enumerate("ABBA"):
        block = args.work/f"{i}-{tag}"
        block.mkdir()
        subprocess.run([sys.executable, "-X", "utf8", QUALITY/"perf3.py", args.perf, runs[tag],
                        block/"short", "--rounds", "3", "--runtime-only"], check=True)
        with (block/"short/details.tsv").open(encoding="utf-8") as f:
            for row in csv.DictReader(f, delimiter="\t"):
                mode = row["scenario"]
                if mode in ("fresh", "learned"):
                    for col in ("init_us", "key1_us", "decode_us", "peak_ws_bytes", "private_bytes"):
                        measures[tag, mode, col].append(int(row[col]))
        for trial in range(3):
            wd = block/f"long-{trial}"
            (wd/"paired-profile").mkdir(parents=True)
            timings = paired["run_worker"](args.paired, runs[tag], wd, "timing", sentences)
            for index, (q, times) in enumerate(zip(sentences, timings, strict=True)):
                if len(times) != len(q.code):
                    raise RuntimeError("Missing per-key measurements")
                if index == 0:
                    # First possible terms lookup in this new worker process.
                    measures[tag, "long", "first_key3_menu_us"].append(times[2])
                measures[tag, "long", "decode_us"].append(sum(times))
                measures[tag, "long", "key1_menu_us"].append(times[0])
                measures[tag, "long", "next_key_menu_us"].extend(times[1:])
        print(f"Finished block {i+1} ({tag})", flush=True)
    with (args.work/"timing.tsv").open("x", encoding="utf-8", newline="") as f:
        out = csv.writer(f, delimiter="\t", lineterminator="\n")
        out.writerow("variant scenario metric n p50 p95 max".split())
        for key, values in measures.items():
            out.writerow([*key, len(values), percentile(values, 50), percentile(values, 95), max(values)])


if __name__ == "__main__":
    main()
