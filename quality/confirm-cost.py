r"""Time successful first-choice confirmations independently of digit decoding.

Build B's paired.cpp against each engine as shown in run-paired.py. Run:
  python confirm-cost.py A/paired.exe B/paired.exe RUN_A RUN_B NEW_WORK

Use only isolated prepared builds. The fixed sample takes every fourth
Beta.11 phrase and every second Beta.11 sentence, starting with row 1.
Each eight-item block starts with a fresh profile. Both versions must
write identical targets in the same order, or the comparison fails.
"""
import argparse
import csv
import math
import os
import runpy
from collections import defaultdict
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("exe_a", "exe_b", "run_a", "run_b", "work"):
        parser.add_argument(name, type=lambda name: Path(name).resolve())
    args = parser.parse_args()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for name in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / name).resolve()
                if any(p == reserved or reserved in p.parents for p in vars(args).values()):
                    parser.error("Use disposable builds and profiles only")
    for v in "ab":
        exe, run = getattr(args, "exe_" + v), getattr(args, "run_" + v)
        if (not exe.is_file() or not (run / "user/build/nine_key_probe.schema.yaml").is_file()
                or args.work in run.parents or run in args.work.parents):
            parser.error("Use prepared builds and a separate work directory")
    if args.work.exists() or args.exe_a == args.exe_b:
        parser.error("Use distinct paired.exe builds and a new work directory")
    compare = runpy.run_path(str(Path(__file__).parent / "beta10/compare.py"))
    tasks = [q for q in compare["queries"](True) if q.mode == "full" and q.group != "prior"]
    samples = {"phrase": [q for q in tasks if q.group != "sentence"][::4],
               "sentence": [q for q in tasks if q.group == "sentence"][::2]}
    args.work.mkdir(parents=True)
    costs = defaultdict(list)
    for action in ("confirm", "confirm-train"):
        for group, items in samples.items():
            for offset in range(0, len(items), 8):
                block = items[offset:offset + 8]
                expected = None
                for trial in range(2):
                    for v in ("ab" if (offset // 8 + trial) % 2 == 0 else "ba"):
                        wd = args.work / f"{action}-{group}-{offset}-{trial}-{v}"
                        (wd / "paired-profile").mkdir(parents=True)
                        rows = compare["PAIR"]["run_worker"](getattr(args, "exe_" + v),
                            getattr(args, "run_" + v), wd, action, block)
                        written = [ok for ok, _, _ in rows]
                        if expected is not None and expected != written:
                            raise RuntimeError(f"Different confirmed targets in {wd}")
                        expected = written
                        for ok, offer, total in rows:
                            if ok:
                                costs[action, group, v, "offer"].append(offer)
                                costs[action, group, v, "total"].append(total)
            print(action, group, len(items) * 2, flush=True)

    with (args.work / "confirm.tsv").open("x", encoding="utf8", newline="") as stream:
        out = csv.writer(stream, delimiter="\t", lineterminator="\n")
        out.writerow("mode group version stage attempts n p50_us p95_us max_us".split())
        for key, values in sorted(costs.items()):
            values.sort()
            n = len(values)
            out.writerow([*key, len(samples[key[1]]) * 2, n, values[(n-1)//2],
                          values[math.ceil(n * .95)-1], values[-1]])


if __name__ == "__main__":
    main()
