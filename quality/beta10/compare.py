"""Fresh-profile continuous input. --beta12 requires separate a/ and b/ workers."""
import argparse
import csv
import hashlib
import math
import os
import runpy
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
PAIR = runpy.run_path(str(HERE.parent / "run-paired.py"))
CONTEXT = runpy.run_path(str(HERE.parent / "beta7/compare.py"))


def frozen(name, digest):
    data = (HERE / name).read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Changed samples in {name}")
    return data.decode("utf8")


def sentences(beta11=False):
    if beta11:
        return frozen("../beta11/sentences.tsv", "9a5649bb52a3ce55d32865ac5471f5ec0b1d2816d591cd013e6709d5e1770b87")
    return frozen("sentences.tsv", "0a75489b55333beffa868d7fd4bb8e8aaed14b82ac5fd8630c0423eff7e2da23")


def queries(beta11=False, beta12=False):
    if beta12:
        phrases = frozen("../beta12/phrases.tsv", "727a6158e01aa6cc602bbf56ab77c8c10254e11fca48f23168f137e516eb4fa6")
        long = frozen("../beta12/sentences.tsv", "7b6f1adb105a3d00301aa171a18bdecefacb6a8d120d484b154e490fd785e0f1")
    elif beta11:
        phrases = frozen("../beta11/phrases.tsv", "943fb0cc8861c07ef59e519a47ff5ffc263b1c5c6f0cf22aaa9a37b568d22437")
        long = sentences(True)
    else:
        phrases = frozen("phrases.tsv", "7d40bc8b9d810edcdb7e08a8097c7e9341411965a3a183097c6fbffa73c9b50c")
        long = sentences()
    yield from PAIR["queries"](phrases + "\n" + long)
    old = frozen("../beta9/natural.tsv", "088f2af6a7a03ad4ffefb91be9b03769b2bd152648d64c7e384e9a205a7c08e1")
    for row in old.splitlines():
        _, first, left, second, right = row.split("\t")
        code = (first + second).replace(" ", "").translate(PAIR["T9"])
        yield PAIR["Query"]("prior", "full", left + right, code)


def executable(args, version, tool):
    folder = args.exe / version if args.beta12 or args.separate_workers else args.exe
    return folder / (tool + ".exe")


def worker(args, version, trial, tool, action, items):
    wd = args.work / f"{version}-{trial}-{tool}"
    (wd / "paired-profile").mkdir(parents=True)
    return PAIR["run_worker"](executable(args, version, tool), getattr(args, version), wd, action, items)


def quality(args, out):
    if args.mode == "replica":
        data = frozen("../beta11/replica.tsv", "dcf2c99b7e2c0a703a332227a13012e71f51aa1527c4d9196f62dd0a9e89af18")
        tasks = list(PAIR["queries"](data))
    else:
        tasks = list(queries(args.beta11, args.beta12))
    inspect = args.beta11 or args.beta12
    groups = defaultdict(list)
    ranks, moves = {}, {}
    for i, q in enumerate(tasks):
        if q.mode == "full":
            groups[q.group].append(i)
            if q.group != "prior":
                groups["full"].append(i)
        else:
            groups[q.mode].append(i)
    for v in ("a", "b"):
        rows = worker(args, v, "quality", "paired", "measure", tasks)
        for q, (rank, confirmed, typed, _) in zip(tasks, rows, strict=True):
            if not typed or confirmed != int(rank == 1):
                raise RuntimeError(f"Commit failed for {q}")
        ranks[v] = [r[0] for r in rows]
        ids = groups["full"]
        mode = "readings" if inspect else "measure"
        presses = worker(args, v, "keys", "practice", mode, [tasks[i] for i in ids])
        moves[v] = dict(zip(ids, presses, strict=True))
        for i, (rank, digits, down, right, confirm, accepted, error, *readings) in moves[v].items():
            target = ranks[v][i]
            if (error or len(readings) != (2 if inspect else 0)
                    or digits != len(tasks[i].code) or rank != (target if target <= 8 else 0)
                    or confirm != accepted or accepted != int(rank > 0)):
                raise RuntimeError(f"Key replay failed for {tasks[i]}")
        print("checked", v, len(rows), len(presses), flush=True)

    if inspect:
        with (args.work / "readings.tsv").open("x", encoding="utf8", newline="") as f:
            details = csv.writer(f, delimiter="\t", lineterminator="\n")
            details.writerow("group n full_a full_b prefix_a prefix_b gained_prefix lost_prefix".split())
            for group in ("daily", "tech", "sentence", "full"):
                ids = groups[group]
                complete = [sum(m[i][7] for i in ids) for m in moves.values()]
                a, b = ({i for i in ids if m[i][8]} for m in moves.values())
                details.writerow([group, len(ids), *complete, len(a), len(b), len(b-a), len(a-b)])

    with (args.work / "ranks.tsv").open("x", encoding="utf8", newline="") as f:
        detail = csv.writer(f, delimiter="\t", lineterminator="\n")
        for q, a, b in zip(tasks, *ranks.values(), strict=True):
            detail.writerow([*q, a, b])
    out.writerow("group n top1_a top1_b gain1 loss1 top8_a top8_b gain8 loss8 "
                 "top64_a top64_b gain64 loss64 nav_a nav_b success_keys_a success_keys_b "
                 "all_keys_a all_keys_b".split())
    for group, ids in groups.items():
        result = [group, len(ids)]
        for k in (1, 8, 64):
            a, b = ({i for i in ids if 0 < r[i] <= k} for r in ranks.values())
            result.extend([len(a), len(b), len(b-a), len(a-b)])
        for kind in ("nav", "success", "all"):
            for replay in moves.values():
                if group in ("initial", "mixed", "prior"):
                    result.append("-")
                elif kind == "nav":
                    result.append(sum(sum(replay[i][2:4]) for i in ids))
                else:
                    result.append(sum(sum(replay[i][1:5]) for i in ids if kind == "all" or replay[i][5]))
        out.writerow(result)


def edges(args, out):
    data = frozen("../beta11/edges.tsv", "a9f6d0cda4cfed7d9c5ef4917441710377c77bbf644b3eaafe29d5048ffcfca4")
    ctx = argparse.Namespace(work=args.work, exe=args.exe / "context.exe")
    out.writerow("group n top1_a top1_b gain1 loss1 top8_a top8_b top64_a top64_b changed_first".split())
    for group in ("request", "control"):
        cases = []
        for row in data.splitlines():
            label, pin, target = row.split("\t")
            if label == group:
                code = pin.replace(" ", "").translate(PAIR["T9"])
                cases.append(CONTEXT["Case"](label, "-", "-", code, target))
        a, b = (CONTEXT["run"](ctx, getattr(args, v), group + "-" + v, cases) for v in "ab")
        scores = []
        for k in (1, 8, 64):
            left, right = ({i for i, r in enumerate(rows) if 0 < r.rank <= k} for rows in (a, b))
            scores.extend([len(left), len(right)])
            if k == 1:
                scores.extend([len(right-left), len(left-right)])
        out.writerow([group, len(cases), *scores, sum(x.menu[:1] != y.menu[:1] for x, y in zip(a, b, strict=True))])


def diagnosis(args, out):
    # Post-acceptance diagnostic only. Never mix hints from annotations
    # or more than one selection into the continuous typing metric.
    probe = runpy.run_path(str(HERE.parent / "sentence-probe.py"))
    tasks = []
    for i, row in enumerate(sentences(args.beta11).splitlines()):
        _, pin, text = row.split("\t")
        parts = pin.split()
        codes = [s.translate(PAIR["T9"]) for s in parts]
        tasks.extend([(i, "direct", "".join(codes), text),
                      (i, "boundary", "'".join(codes), text),
                      (i, "exact", "'".join(parts).upper(), text)])
        for size in (4, 6):
            for j in range(0, len(parts), size):
                tasks.append((i, f"split{size}", "".join(codes[j:j+size]), text[j:j+size]))
    probe["stage"](args.b, args.work)
    version = "beta11" if args.beta11 else "beta10"
    rows = probe["invoke"](args.exe / "sentence-probe.exe", args.work, version, [t[1:] for t in tasks])
    ranks = defaultdict(dict)
    for (i, mode, _, _), row in zip(tasks, rows, strict=True):
        rank = int(row.split("\t")[0]) or 257
        ranks[mode][i] = max(ranks[mode].get(i, 0), rank)
    out.writerow("method n top1 top8 top64 gain1 loss1 gain64 loss64".split())
    for mode, group in ranks.items():
        hits = [{i for i, r in group.items() if r <= k} for k in (1, 8, 64)]
        changes = []
        for k, current in ((1, hits[0]), (64, hits[2])):
            direct = {i for i, r in ranks["direct"].items() if r <= k}
            changes.extend([len(current-direct), len(direct-current)])
        out.writerow([mode, len(group), *map(len, hits), *changes])


def timing(args, out):
    samples = [q for q in queries(args.beta11, args.beta12) if q.mode == "full" and q.group != "prior"]
    old = (HERE.parent / "beta4/holdout.tsv").read_text(encoding="utf8")
    legacy = [q for q in PAIR["queries"](old) if q.group == "sentence"]
    short = [q for q in samples if q.group != "sentence"]
    long = [q for q in samples if q.group == "sentence"]
    durations = defaultdict(list)
    memory = defaultdict(list)
    menus = {}
    for dataset, items in (("phrase", short), ("sentence", long), ("legacy", legacy)):
        for trial in (0, 1):
            size = 40 if dataset == "phrase" else (8 if (args.beta11 or args.beta12) and dataset == "sentence" else 6)
            for start in range(0, len(items), size):
                chunk = items[start:start+size]
                block = f"{dataset}-{trial}-{start}"
                order = "ba" if (trial + start // size) % 2 else "ab"
                for v in order:
                    if dataset != "legacy":
                        ctx = argparse.Namespace(work=args.work, exe=executable(args, v, "context"))
                        cases = [CONTEXT["Case"](q.group, "-", "-", q.code, q.target) for q in chunk]
                        rows = CONTEXT["run"](ctx, getattr(args, v), f"{block}-{v}", cases)
                        for q, row in zip(chunk, rows, strict=True):
                            if menus.setdefault((q, v), row.menu) != row.menu:
                                raise RuntimeError(f"Unstable first page for {q}")
                            durations[dataset, "total", v].append(row.us)
                            memory[dataset, v].append((row.peak, row.private))
                    if dataset != "phrase":
                        rows = worker(args, v, block, "paired", "stages", chunk)
                        for q, row in zip(chunk, rows, strict=True):
                            if len(row) != len(q.code) * 3:
                                raise RuntimeError("Missing stage measurements")
                            durations[dataset, "stages_total", v].append(sum(row))
                            for i, key in enumerate(q.code):
                                cost = sum(row[3*i:3*i+3])
                                durations[dataset, "first" if i == 0 else "rest", v].append(cost)
                                if i:
                                    category = "rest_579" if key in "579" else "rest_other"
                                    durations[dataset, category, v].append(cost)
                                    durations[dataset, "engine", v].append(row[3*i])
    out.writerow("group scope version n p50_us p95_us max_us over_20ms peak_ws_bytes max_private_bytes".split())
    for (group, scope, v), values in sorted(durations.items()):
        s = sorted(values)
        mem = [max(x) for x in zip(*memory[group, v])] if scope == "total" else ["-", "-"]
        out.writerow([group, scope, v, len(s), s[(len(s)-1)//2], s[math.ceil(len(s)*.95)-1],
                      s[-1], sum(t > 20000 for t in s), *mem])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    operations = {"quality": quality, "timing": timing, "diagnosis": diagnosis,
                  "edges": edges, "replica": quality}
    parser.add_argument("mode", choices=operations)
    versions = parser.add_mutually_exclusive_group()
    versions.add_argument("--beta11", action="store_true", help="use the Beta.11 corpus and reading counts")
    versions.add_argument("--beta12", action="store_true", help="use the Beta.12 corpus and version-specific workers")
    parser.add_argument("--separate-workers", action="store_true", help="use a/ and b/ executables on older sets")
    for key in ("exe", "a", "b", "work"):
        parser.add_argument(key, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    if (args.beta12 or args.separate_workers) and args.mode not in ("quality", "timing"):
        parser.error("separate workers support quality and timing only")
    if args.mode in ("edges", "replica") and not args.beta11:
        parser.error(f"{args.mode} requires --beta11")
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in (args.exe, args.a, args.b, args.work)):
                    parser.error("Use disposable test builds only")
    if args.work.exists() or args.a == args.b or any(
            runtime in args.work.parents or not (runtime / "user/build/nine_key_probe.schema.yaml").is_file()
            for runtime in (args.a, args.b)):
        parser.error("Use two prepared builds and a new, separate work directory")
    args.work.mkdir(parents=True)
    with (args.work / (args.mode + ".tsv")).open("x", encoding="utf8", newline="") as f:
        operations[args.mode](args, csv.writer(f, delimiter="\t", lineterminator="\n"))
