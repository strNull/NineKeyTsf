"""Check frozen menus first, then time equivalent fresh-profile sessions separately."""
import argparse
import csv
import math
import os
import re
import runpy
import subprocess
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASE = runpy.run_path(str(HERE.parent / "beta10/compare.py"))
PAIR = BASE["PAIR"]


def samples():
    original = list(BASE["queries"](False, True))
    full = [q for q in original if q.group != "prior" and q.mode == "full"]
    corpus = BASE["frozen"]("../rc2/boundary/corpus.tsv",
                            "9162fcdbdec64b5fba3e243d2a1836efb04e6405c7b3952c6959a6cd5d163ed1")
    extra = list(PAIR["queries"](corpus))
    if (len(original), len(full), len(extra)) != (664, 224, 240):
        raise RuntimeError("Unexpected sample count")
    return {"boundary": extra, "all": original, "full": full}


def write_table(path, fields, rows):
    with path.open("x", encoding="utf8", newline="") as f:
        writer = csv.writer(f, delimiter="\t", lineterminator="\n")
        writer.writerow(fields.split())
        writer.writerows(rows)


def worker(args, side, tag, action, tasks):
    wd = args.work / (side + "-" + tag)
    (wd / "paired-profile").mkdir(parents=True)
    exe, run = args.exe / side / "audit.exe", getattr(args, side)
    if action == "snapshot":
        (wd / "queries.tsv").write_text("".join(f"{q.code}\t{q.target}\n" for q in tasks), encoding="utf8")
        with (wd / "rime.log").open("wb") as err, (wd / "menus.tsv").open("xb") as out:
            subprocess.run([exe, run, action], cwd=wd, stdout=out, stderr=err, check=True)
        rows = wd / "menus.tsv"
    else:
        rows = PAIR["run_worker"](exe, run, wd, action, tasks)
    log = (wd / "rime.log").read_text(encoding="utf8", errors="replace")
    if re.search(r"(?m)^[EF] |stack traceback", log) or "use grammar: wanxiang-lts-zh-hans" not in log:
        raise RuntimeError(f"Check engine log in {wd}")
    return rows


def differences(left, right):
    a, b = left.split("\t"), right.split("\t")
    if len(a) != 6 or len(b) != 6 or a[0] != b[0]:
        raise RuntimeError("Malformed snapshot")
    return [a[2].split(",", 1)[0] != b[2].split(",", 1)[0],
            *(x != y for x, y in zip(a[1:], b[1:], strict=True))]


def check(args, items):
    files = [worker(args, v, "menus", "snapshot", items) for v in "ab"]
    ranks = [worker(args, v, "ranks", "measure", items) for v in "ab"]
    changes, counts, hits = [], defaultdict(lambda: [0] * 7), defaultdict(lambda: [0] * 8)
    with files[0].open(encoding="ascii") as left, files[1].open(encoding="ascii") as right:
        for n, q in enumerate(items, 1):
            for pos in range(1, len(q.code) + 1):
                lines = [f.readline().rstrip("\n") for f in (left, right)]
                if not all(line.startswith(f"{pos}\t") for line in lines):
                    raise RuntimeError("Incomplete snapshot")
                diff = differences(*lines)
                for key in (["keys", "ends"] if pos == len(q.code) else ["keys"]):
                    counts[key][0] += 1
                    for j, changed in enumerate(diff, 1):
                        counts[key][j] += changed
                if any(diff):
                    changes.append([n, pos, *map(int, diff)])
            scores = []
            for rows in ranks:
                rank, confirmed, typed, _ = rows[n - 1]
                if not typed or confirmed != int(rank == 1) or not 0 <= rank <= 64:
                    raise RuntimeError(f"Commit mismatch at {n}")
                scores.append(rank)
            for key in (q.mode, "total"):
                h = hits[key]
                h[0] += 1
                h[1] += scores[0] != scores[1]
                for j, r in enumerate(scores):
                    for k, cutoff in enumerate((1, 8, 64)):
                        h[2 + 3*j + k] += 0 < r <= cutoff
        if left.read() or right.read():
            raise RuntimeError("Excess snapshots")
    fields = " top1 state menu readings expanded pages"
    write_table(args.work / "changes.tsv", "row pos" + fields, changes)
    write_table(args.work / "diff.tsv", "scope n" + fields, [[g, *v] for g, v in counts.items()])
    write_table(args.work / "hits.tsv", "mode n rank_changes a1 a8 a64 b1 b8 b64",
                [[g, *v] for g, v in hits.items()])
    print("changed snapshots", len(changes), "changed ranks", hits["total"][1])
    if changes or hits["total"][1]:
        raise SystemExit(1)


def timing(args, items):
    values = defaultdict(list)
    for block in range(8):
        # Same order, fresh profiles on each side. Alternate who goes first.
        part = [items[i * 89 % len(items)] for i in range(block * len(items) // 8,
                                                          (block + 1) * len(items) // 8)]
        for v in ("ab" if not block % 2 else "ba"):
            rows = worker(args, v, str(block), "stages", part)
            for q, row in zip(part, rows, strict=True):
                if len(row) != 3 * len(q.code):
                    raise RuntimeError("Invalid key timing")
                for i in range(len(q.code)):
                    t = sum(row[3*i:3*i+3])
                    prefix = q.code[:i+1]
                    segment = "first" if not i else ("44" if prefix.endswith("44") else "other")
                    values[v, segment].append(t)
                    if i:
                        values[v, "rest"].append(t)
                    if i >= 9 and re.search("[34568]44$", prefix):
                        values[v, "narrow"].append(t)
    rows = []
    for key, times in sorted(values.items()):
        t = sorted(times)
        rows.append([*key, len(t), *(t[math.ceil(len(t)*p)-1] for p in (.5, .95, .99, 1)),
                     sum(v > 20000 for v in t), sum(v > 50000 for v in t)])
    write_table(args.work / "timing.tsv", "side segment n p50_us p95_us p99_us max_us over20ms over50ms", rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "time"))
    parser.add_argument("sample", choices=("boundary", "all", "full"))
    for key in ("exe", "a", "b", "work"):
        parser.add_argument(key, type=lambda p: Path(p).resolve())
    args = parser.parse_args()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432", "APPDATA"):
        if key in os.environ:
            for name in ("NineKeyTsf", "NineKeyTsfBeta"):
                if any(p.is_relative_to((Path(os.environ[key]) / name).resolve())
                       for p in (args.exe, args.a, args.b, args.work)):
                    parser.error("Use isolated public builds only")
    if any(args.work.is_relative_to(run) or not (run / "user/build/nine_key_probe.schema.yaml").is_file()
           for run in (args.a, args.b)):
        parser.error("Expected deployed builds and separate workspace")
    args.work.mkdir()
    (check if args.action == "check" else timing)(args, samples()[args.sample])
