"""Compare learned sentence shortcuts on synthetic test sets, retaining failures."""
import argparse
import csv
import os
import runpy
from pathlib import Path

quality = Path(__file__).resolve().parent
practice = runpy.run_path(str(quality / "practice.py"))
paired = practice["paired"]


def cases(files, history):
    seen = set()
    for path in files:
        for row in path.read_text(encoding="utf-8-sig").splitlines():
            if not row or row.startswith("#"):
                continue
            group, pinyin, word, *_ = row.split("\t")
            if word in seen:
                continue
            if history:
                if not 7 <= len(word) <= 12:
                    continue
            elif group != "sentence":
                continue
            seen.add(word)
            # Reuse the same two shortcut spellings used for short phrases.
            for query in paired["queries"](f"daily\t{pinyin}\t{word}"):
                yield query._replace(group="7-12" if len(word) <= 12 else "13+")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("paired", "practice", "run", "work"):
        parser.add_argument(arg, type=lambda p: Path(p).resolve())
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--history", action="store_true",
                        help="All unique 7-12 character expressions from older test files")
    source.add_argument("--cohort", choices=("beta4", "beta5", "beta6"), default="beta4")
    args = parser.parse_args()
    for var in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if var in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[var]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in
                       (args.run, args.work, args.paired, args.practice)):
                    parser.error("Use only isolated builds and test profiles")
    if args.work.exists() or args.run in args.work.parents or not (
            args.run / "user/build/nine_key_probe.schema.yaml").is_file():
        parser.error("Use a new work directory outside the prepared runtime")
    names = ["corpus", "holdout", "beta2-holdout", "beta3-holdout", "lexicon-holdout",
             "personal", "beta4-design/holdout"] if args.history else [args.cohort + "/holdout"]
    queries = list(cases([quality / (name+".tsv") for name in names], args.history))
    full = [q for q in queries if q.mode == "full"]
    short = [q for q in queries if q.mode != "full"]
    if not full or len(short) != 2*len(full):
        raise RuntimeError("Missing sentence test cases")
    args.work.mkdir(parents=True)
    with (args.work/"summary.tsv").open("x", encoding="utf-8", newline="") as f:
        writer = csv.writer(f, delimiter="\t", lineterminator="\n")
        writer.writerow("stage group mode n top1 top8 top64 writes nav success_keys all_keys".split())
        def replay(stage, tests, seed=None, train=False, keys=False):
            wd = args.work/stage
            profile = wd/"paired-profile"
            if seed is None:
                profile.mkdir(parents=True)
            else:
                practice["copy_profile"](seed, profile)
            exe = args.practice if keys else args.paired
            raw = paired["run_worker"](exe, args.run, wd, "train" if train else "measure", tests)
            with (wd/"details.tsv").open("x", encoding="utf-8", newline="") as detail:
                data = csv.writer(detail, delimiter="\t", lineterminator="\n")
                labels = practice["Replay"]._fields if keys else ("rank", "confirmed", "typed", "us")
                data.writerow([*paired["Query"]._fields, *labels])
                for q, r in zip(tests, raw, strict=True):
                    data.writerow([*q, *r])
                    if keys:
                        rec = practice["Replay"](*r)
                        if rec.error or rec.accepted != rec.confirm or rec.accepted != (1 <= rec.rank <= 8):
                            raise RuntimeError(f"Selection failed during {stage}")
                    elif not r[2] or bool(r[1]) != (r[0] > 0 if train else r[0] == 1):
                        raise RuntimeError(f"Confirmation failed during {stage}")
            for group in ("7-12", "13+", "all"):
                for mode in ("full", "initial", "mixed", "short"):
                    sub = [r for q, r in zip(tests, raw) if group in (q.group, "all")
                           and (mode == q.mode or (mode == "short" and q.mode != "full"))]
                    if not sub:
                        continue
                    counts = [sum(0 < row[0] <= k for row in sub) for k in (1, 8, 64)]
                    if keys:
                        results = [practice["Replay"](*r) for r in sub]
                        counts[2] = "NA"
                        totals = [sum(r.accepted for r in results), sum(r.down+r.right for r in results),
                                  sum(r.keys for r in results if r.accepted), sum(r.keys for r in results)]
                    else:
                        totals = [sum(r[1] for r in sub), "NA", "NA", "NA"]
                    writer.writerow([stage, group, mode, len(sub), *counts, *totals])
                    if group == "all" and mode in ("full", "short"):
                        print(stage, mode, len(sub), *counts, *totals, flush=True)
            f.flush()
            return profile

        replay("cold", short)
        seed = replay("full-once", full, train=True)
        replay("inferred", short, seed)
        active = replay("practice", short, seed, train=True, keys=True)
        replay("restart", short, active, keys=True)
        replay("full-check", full, active)


if __name__ == "__main__":
    main()
