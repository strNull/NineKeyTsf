r"""Compare identical spellings and cross-process learning on prepared builds.

Build in a scratch directory for each version in an MSVC x64 developer shell.
Use the same paired.cpp file with the headers and implementation for that build.

  cl /nologo /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /I SRC /I RIME_INCLUDE paired.cpp SRC\rime_engine.cpp /link user32.lib
  python run-paired.py paired.exe RUN CORPUS.tsv NEW_WORK --passes 1 3 5

RUN contains rime.dll and deployed shared/ and user/build/ data. Only the fresh
work directory holds writable profiles. Do not use private text as test data.
CORPUS is UTF-8 TSV with group, space-separated lowercase syllables and text.
tech and daily receive full, initial and mixed spellings (first two syllables
full and then initials). sentence receives full spelling only, never trained.

Rank 0 means no exact target in the first 64. Measurement confirms only the
default first item, without learning. Training explicitly selects a full
spelling match within the first 64. Both require a single exact write and no
pending composition. All queries count, including failed training attempts.
Times include the complete sequence through first-page lookup, excluding rank
search, confirmation, TSF and paint. nav_keys_top8 is a sum over top-eight hits.
"""
import argparse
import csv
import hashlib
import math
import os
import re
import subprocess
from collections import defaultdict
from pathlib import Path
from typing import NamedTuple


T9 = str.maketrans("abcdefghijklmnopqrstuvwxyz", "22233344455566677778889999")


class Query(NamedTuple):
    group: str
    mode: str
    target: str
    code: str


def queries(corpus):
    seen = set()
    for line_no, row in enumerate(corpus.splitlines(), 1):
        if not row or row.startswith("#"):
            continue
        fields = row.split("\t")
        if len(fields) != 3:
            raise ValueError(f"Expected group, pinyin and text on line {line_no}")
        group, pinyin, text = fields
        parts = pinyin.split(" ")
        if (group not in ("tech", "daily", "sentence") or text in seen or
                not re.fullmatch("[a-z]+( [a-z]+)*", pinyin) or
                not re.fullmatch("[\u3400-\u4dbf\u4e00-\u9fff]+", text) or
                len(text) != len(parts) or len(pinyin) > 512):
            raise ValueError(f"Malformed or duplicate sample on line {line_no}")
        seen.add(text)
        yield Query(group, "full", text, "".join(parts).translate(T9))
        if group != "sentence":
            initials = [p[0] for p in parts]
            yield Query(group, "initial", text, "".join(initials).translate(T9))
            yield Query(group, "mixed", text, "".join(parts[:2] + initials[2:]).translate(T9))
    if not seen:
        raise ValueError("Empty corpus")


def run_worker(exe, run, folder, action, requests):
    (folder / "queries.tsv").write_text(
        "".join(f"{q.code}\t{q.target}\n" for q in requests), encoding="utf-8")
    with (folder / "rime.log").open("ab") as errors:
        result = subprocess.run([exe, run, action], cwd=folder, check=True,
                                stdout=subprocess.PIPE, stderr=errors)
    lines = result.stdout.splitlines()
    if len(lines) != len(requests):
        raise RuntimeError(f"{action} returned {len(lines)} of {len(requests)} results")
    return [tuple(map(int, line.split(b"\t"))) for line in lines]


def record(action, passes, requests, results, details, summary):
    groups = defaultdict(list)
    for q, row in zip(requests, results):
        details.writerow((action, passes, *q, *row))
        groups[q.group, q.mode].append(row)
    for (group, mode), rows in groups.items():
        ranks, confirmed, typed, elapsed = zip(*rows)
        count = len(rows)
        nav = sum((r - 1) // 4 + (r - 1) % 4 for r in ranks if 1 <= r <= 8)
        times = sorted(elapsed)
        summary.writerow((action, passes, group, mode, count, sum(confirmed),
                          sum(r == 1 for r in ranks), sum(1 <= r <= 4 for r in ranks),
                          sum(1 <= r <= 8 for r in ranks), sum(r > 0 for r in ranks),
                          nav, count - sum(typed), times[math.ceil(count * .50) - 1],
                          times[math.ceil(count * .95) - 1]))
        print(f"{action} passes={passes} {group}/{mode} confirmed={sum(confirmed)}/{count} "
              f"top8={sum(1 <= r <= 8 for r in ranks)} key_errors={count - sum(typed)}",
              flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("exe", "run", "corpus", "work"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--passes", type=int, nargs="*", default=[1, 3],
                        help="Increasing cumulative full-spelling training passes. Empty means cold only.")
    args = parser.parse_args()
    if args.passes != sorted(set(args.passes)) or any(p <= 0 for p in args.passes):
        parser.error("Passes must be strictly increasing positive integers")
    exe, run, corpus, work = (p.resolve() for p in (args.exe, args.run, args.corpus, args.work))
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in (exe, run, corpus, work)):
                    parser.error("Use an isolated prepared build and fresh work directory")
    if work == run or run in work.parents or work in run.parents or work.exists():
        parser.error("Work must be a new directory separate from the prepared build")
    schema = run / "user/build/nine_key_probe.schema.yaml"
    if not all(p.is_file() for p in (exe, run / "rime.dll", schema, corpus)):
        parser.error("Missing worker, prepared runtime or corpus")

    text = corpus.read_text(encoding="utf-8-sig")
    tests = list(queries(text))
    training = [q for q in tests if q.mode == "full" and q.group != "sentence"]
    if args.passes and not training:
        parser.error("Training requires at least one tech or daily sample")
    work.mkdir(parents=True)
    digest = hashlib.sha256(text.encode("utf-8")).hexdigest()
    print(f"Corpus SHA-256 (UTF-8 LF) {digest}", flush=True)
    (work / "corpus.sha256").write_text(digest + "\n", encoding="ascii")
    with (work / "details.tsv").open("w", encoding="utf-8", newline="") as data, \
            (work / "summary.tsv").open("w", encoding="utf-8", newline="") as stats:
        details = csv.writer(data, delimiter="\t", lineterminator="\n")
        summary = csv.writer(stats, delimiter="\t", lineterminator="\n")
        details.writerow(("action", "passes", *Query._fields, "rank", "confirmed", "typed", "decode_us"))
        summary.writerow(("action", "passes", "group", "mode", "n", "confirmed", "top1", "top4",
                          "top8", "top64", "nav_keys_top8", "key_errors", "p50_us", "p95_us"))
        cold, learning = work / "cold", work / "learning"
        for folder in (cold, learning):
            (folder / "paired-profile").mkdir(parents=True)
        completed = 0
        for checkpoint in [0] + args.passes:
            while completed < checkpoint:
                result = run_worker(exe, run, learning, "train", training)
                completed += 1
                record("train", completed, training, result, details, summary)
            result = run_worker(exe, run, learning if completed else cold, "measure", tests)
            record("measure", completed, tests, result, details, summary)
            data.flush()
            stats.flush()


if __name__ == "__main__":
    main()
