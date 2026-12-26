"""Measure conflicts between initial codes and full Wanxiang spellings.

Use the paired.exe, prepared run, completed paired and practice directories
from the same version. Creates disposable profiles. No installation or TSF.
"""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import runpy

quality = Path(__file__).resolve().parent
practice = runpy.run_path(str(quality / "practice.py"))
paired = practice["paired"]
Query = paired["Query"]


def conflicts(dictionaries, samples):
    codes = {q.code for q in samples if q.mode == "initial"}
    matches = {}
    for table in ("jichu", "zi"):
        with (dictionaries / (table + ".dict.yaml")).open(encoding="utf-8-sig") as f:
            for row in f:
                fields = row.rstrip("\r\n").split("\t")
                if len(fields) != 3:
                    continue
                word, pinyin, weight = fields
                code = pinyin.replace(" ", "").translate(paired["T9"])
                if code in codes and (code not in matches or int(weight) > matches[code][0]):
                    matches[code] = (int(weight), word)
    return [Query("conflict", "full", word, d) for d, (_, word) in sorted(matches.items())]


def ordinary():
    for file in ("corpus.tsv", "holdout.tsv"):
        for row in (quality / file).read_text(encoding="utf-8-sig").splitlines():
            fields = row.split("\t")
            if row.startswith("#") or len(fields) != 3:
                continue
            _, pinyin, word = fields
            yield Query("ordinary", "full", word, pinyin.replace(" ", "").translate(paired["T9"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "run", "paired_work", "practice_work", "dictionaries", "work"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--skip-ordinary", action="store_true")
    args = parser.parse_args()
    paths = [p.resolve() for p in vars(args).values() if isinstance(p, Path)]
    exe, run, source, trained, dictionaries, work = paths
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for name in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / name).resolve()
                if any(p == reserved or reserved in p.parents for p in paths):
                    parser.error("Use isolated builds and synthetic paired profiles only")
    if work.exists() or set(work.parents).intersection(paths[:-1]):
        parser.error("Use a new, separate work directory")
    text = (quality / "beta3-holdout.tsv").read_text(encoding="utf-8-sig")
    digest = hashlib.sha256(text.encode()).hexdigest()
    for root in (source, trained):
        if (root / "corpus.sha256").read_text(encoding="ascii").strip() != digest:
            parser.error("Expected matching Beta.3 synthetic inputs")
        with (root / "summary.tsv").open(encoding="utf-8") as f:
            rows = list(csv.DictReader(f, delimiter="\t"))
        if not rows or rows[-1]["action"] != "measure" or (
                rows[-1].get("passes") != "3" if root == source else len(rows) != 10):
            parser.error("Expected paired --passes 1 3 and a completed non-cold practice run")
    targets = conflicts(dictionaries, paired["queries"](text))
    if not targets:
        parser.error("No conflicting spellings")
    work.mkdir(parents=True)
    with (work / "summary.tsv").open("w", encoding="utf-8", newline="") as out:
        writer = csv.writer(out, delimiter="\t", lineterminator="\n")
        writer.writerow(("stage", "operation", "group", "n", "confirmed", "top1", "top8", "top64"))

        def record(stage, op, group, rows):
            if not rows or any(not r[2] for r in rows):
                raise RuntimeError("Missing results or failed input")
            writer.writerow((stage, op, group, len(rows), sum(r[1] for r in rows),
                             *(sum(0 < r[0] <= k for r in rows) for k in (1, 8, 64))))

        for stage, seed in (("cold", None), ("passive", source / "learning"), ("active", trained)):
            folder = work / stage
            dest = folder / "paired-profile"
            if seed is None:
                dest.mkdir(parents=True)
            else:
                practice["copy_profile"](seed / "paired-profile", dest)
            tasks = list(targets)
            if stage == "passive" and not args.skip_ordinary:
                tasks.extend(ordinary())
            result = paired["run_worker"](exe, run, folder, "measure", tasks)
            record(stage, "before", "conflict", result[:len(targets)])
            if len(tasks) > len(targets):
                record(stage, "before", "ordinary", result[len(targets):])
            if seed:
                for op, action in (("correct", "train"), ("restart", "measure")):
                    record(stage, op, "conflict", paired["run_worker"](exe, run, folder, action, targets))


if __name__ == "__main__":
    main()
