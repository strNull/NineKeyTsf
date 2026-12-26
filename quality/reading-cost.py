"""Replay only synthetic corpus files in a new, isolated work directory."""
import argparse
import csv
import math
import os
import runpy
import subprocess
from pathlib import Path

paired = runpy.run_path(str(Path(__file__).with_name("run-paired.py")))
fields = "first final visits switches arrows locks first_browse_us full_reading written error".split()


def summary(rows):
    def count(name):
        return sum(row[name] for row in rows)
    def cost(key):
        # One entry (.), traversal, one lock per chosen reading, then +/* and 0.
        return sum(row["visits"] + row[key] + row["locks"] +
                   (1 + (row["final"] - 1) // 4 + (row["final"] - 1) % 4 if row["final"] else 0)
                   for row in rows)
    timings = sorted(row["first_browse_us"] for row in rows if row["visits"])
    return {
        "n": len(rows), "direct": sum(row["first"] == 1 for row in rows),
        "top8": sum(row["first"] > 0 for row in rows), "written": count("written"),
        "visits": count("visits"), "locks": count("locks"), "switches": count("switches"),
        "arrows": count("arrows"), "digits": count("digits"),
        "keys_pg": count("digits") + cost("switches"), "keys_pad": count("digits") + cost("arrows"),
        "p50_us": timings[(len(timings)-1)//2] if timings else 0,
        "p95_us": timings[math.ceil(.95*len(timings))-1] if timings else 0,
        "errors": count("error")
    }


def write(path, rows):
    with path.open("x", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]), delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("worker", "run", "corpus", "work"):
        parser.add_argument(arg, type=lambda p: Path(p).resolve())
    parser.add_argument("--legacy", action="store_true", help="Beta.3 empty reading menu behavior")
    parser.add_argument("--train", action="store_true", help="Learn confirmed short phrases in a fresh test profile")
    args = parser.parse_args()
    wd = args.work
    for var in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if var in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[var])/app).resolve()
                if any(path == reserved or reserved in path.parents for path in vars(args).values()
                       if isinstance(path, Path)):
                    parser.error("Use an isolated test build and synthetic data")
    if wd.exists() or args.run in wd.parents or not (args.run/"user/build/nine_key_probe.schema.yaml").is_file():
        parser.error("Use a new work directory outside the prepared runtime")
    corpus = args.corpus.read_text(encoding="utf-8-sig")
    queries = [q for q in paired["queries"](corpus) if q.mode == "full" and
               (not args.train or q.group != "sentence")]
    readings = {row.split("\t")[2]: row.split("\t")[1] for row in corpus.splitlines()
                if row and not row.startswith("#")}
    (wd/"paired-profile").mkdir(parents=True)
    (wd/"queries.tsv").write_text("".join(f"{q.code}\t{readings[q.target]}\t{q.target}\n" for q in queries),
                                  encoding="utf-8")
    cmd = [args.worker, args.run, "train" if args.train else "measure"]
    if args.legacy:
        cmd.append("--legacy")
    with (wd/"rime.log").open("xb") as log:
        result = subprocess.run(cmd, cwd=wd, check=True, stdout=subprocess.PIPE, stderr=log, timeout=600)
    detail = []
    for q, line in zip(queries, result.stdout.splitlines(), strict=True):
        row = dict(zip(fields, map(int, line.split()), strict=True))
        detail.append({"group": q.group, "target": q.target, "digits": len(q.code), **row})
    write(wd/"details.tsv", detail)
    groups = []
    for group in ("daily", "tech", "sentence", "all"):
        rows = [row for row in detail if group == "all" or row["group"] == group]
        if rows:
            groups.append({"group": group, **summary(rows)})
    write(wd/"summary.tsv", groups)
    print(groups[-1])
    if groups[-1]["errors"]:
        raise RuntimeError("Unexpected input, preview or commit failure")


if __name__ == "__main__":
    main()
