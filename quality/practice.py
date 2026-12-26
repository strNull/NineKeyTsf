r"""Right-hand, first-screen engine replay using synthetic paired data only.

Build like paired.cpp, substituting practice.cpp. Run from any directory:
  python practice.py practice.exe RUN PAIRED_WORK NEW_WORK CORPUS.tsv

PAIRED_WORK must be the completed run-paired.py result with three full
spelling passes. The first process practices every initial/mixed query once,
learning only confirmed first-screen selections. A new process then repeats
the same sequence with learning disabled. This is an online exercise: an
earlier selection may already help or hinder a later one in the first pass.
With --cold or --cold-full, check the same corpus digest, start with an empty
profile and only measure shortcuts or full spellings respectively. A completed
cold run-paired.py result suffices. Never copy trained data in either mode.

No hardware, TSF messages or document I/O. 'observed_keys' includes the
digits of uncompleted inputs. 'success_keys' and its mean count completed
items only. 'no_nav_pct' divides successes without navigation by all attempts.
Local details include synthetic target text and physical keypad labels.
"""
import argparse
import csv
import hashlib
import os
import runpy
import shutil
import stat
from collections import defaultdict
from pathlib import Path
from typing import NamedTuple


paired = runpy.run_path(str(Path(__file__).with_name("run-paired.py")))
KEYPAD = str.maketrans("23456789", "89456123")


class Replay(NamedTuple):
    rank: int
    digits: int
    down: int
    right: int
    confirm: int
    accepted: int
    error: int

    @property
    def keys(self):
        return self.digits + self.down + self.right + self.confirm


def summary(rows):
    n = len(rows)
    ok = [r for r in rows if r.accepted]
    no_nav = sum(r.down + r.right == 0 for r in ok)
    success_keys = sum(r.keys for r in ok)
    nav = sum(r.down + r.right for r in ok)
    return (n, sum(r.rank > 0 for r in rows), sum(not r.rank and not r.error for r in rows),
            len(ok), no_nav, round(100 * no_nav / n, 2), sum(r.digits for r in rows),
            sum(r.down for r in rows), sum(r.right for r in rows), sum(r.confirm for r in rows),
            sum(r.keys for r in rows), success_keys, round(success_keys / len(ok), 3) if ok else "",
            round(nav / len(ok), 3) if ok else "", sum(r.error for r in rows))


def copy_profile(seed, dest):
    # Never follow a junction, shortcut to an installed profile or a linked DB file.
    def check(path):
        info = path.lstat()
        if (getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
                or (stat.S_ISREG(info.st_mode) and info.st_nlink > 1)):
            raise ValueError("Refusing linked profile content")

    for root in (seed.parent, seed):
        check(root)
    dest.mkdir(parents=True)
    for name in ("luna_pinyin.userdb", "nine_key_alias.userdb"):
        db = seed / name
        if name == "nine_key_alias.userdb" and not db.exists():
            continue
        check(db)
        for child in db.rglob("*"):
            check(child)
        shutil.copytree(db, dest / name)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("exe", "run", "paired_work", "work", "corpus"):
        parser.add_argument(name, type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--cold", action="store_true")
    modes.add_argument("--cold-full", action="store_true")
    args = parser.parse_args()
    cold = args.cold or args.cold_full
    exe, run, source, work, corpus = (p.resolve() for p in
                                     (args.exe, args.run, args.paired_work, args.work, args.corpus))
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                path = (Path(os.environ[key]) / app).resolve()
                if any(p == path or path in p.parents for p in (exe, run, source, work, corpus)):
                    parser.error("Use isolated builds and synthetic paired profiles only")
    if work.exists() or run in work.parents or source in work.parents or run == source:
        parser.error("Use a fresh work directory separate from RUN and PAIRED_WORK")
    if not all(p.is_file() for p in (exe, run / "rime.dll", run / "user/build/nine_key_probe.schema.yaml")):
        parser.error("Missing worker or deployed runtime")

    text = corpus.read_text(encoding="utf-8-sig")
    digest = hashlib.sha256(text.encode("utf-8")).hexdigest()
    if (source / "corpus.sha256").read_text(encoding="ascii").strip() != digest:
        parser.error("Corpus digest mismatch")
    queries = [q for q in paired["queries"](text) if (q.mode == "full") == args.cold_full]
    with (source / "summary.tsv").open(encoding="utf-8") as f:
        stages = list(csv.DictReader(f, delimiter="\t"))
    if not queries or not stages or stages[-1]["action"] != "measure" or (
            not cold and stages[-1]["passes"] != "3"):
        parser.error("Expected completed paired data and matching samples (three passes for learning)")

    if cold:
        (work / "paired-profile").mkdir(parents=True)
    else:
        copy_profile(source / "learning/paired-profile", work / "paired-profile")
    (work / "corpus.sha256").write_text(digest + "\n", encoding="ascii")
    with (work / "details.tsv").open("w", encoding="utf-8", newline="") as detail, \
            (work / "summary.tsv").open("w", encoding="utf-8", newline="") as stats:
        data = csv.writer(detail, delimiter="\t", lineterminator="\n")
        report = csv.writer(stats, delimiter="\t", lineterminator="\n")
        data.writerow(("action", *paired["Query"]._fields, "keypad", *Replay._fields))
        report.writerow(("action", "group", "mode", "n", "top8", "outside", "confirmed", "no_nav",
                         "no_nav_pct", "digits", "down", "right", "confirm_keys", "observed_keys",
                         "success_keys", "mean_success_keys", "mean_success_nav", "errors"))
        for action in (("measure",) if cold else ("train", "measure")):
            results = paired["run_worker"](exe, run, work, action, queries)
            groups = defaultdict(list)
            for q, values in zip(queries, results):
                row = Replay(*values)
                keys = q.code[:row.digits].translate(KEYPAD) + "+" * row.down + "*" * row.right + "0" * row.confirm
                data.writerow((action, *q, keys, *row))
                groups[q.group, q.mode].append(row)
                groups["all", "all"].append(row)
            for (group, mode), rows in groups.items():
                report.writerow((action, group, mode, *summary(rows)))
            totals = summary(groups["all", "all"])
            print(f"{action} confirmed={totals[3]}/{totals[0]} no_nav={totals[4]} "
                  f"outside={totals[2]} errors={totals[-1]}", flush=True)
            if totals[-1]:
                raise RuntimeError("Replay failed. Inspect error rows before comparing results.")


if __name__ == "__main__":
    main()
