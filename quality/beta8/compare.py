"""Compare adjacent builds with identical synthetic prefixes and isolated profiles."""
import argparse
import csv
import hashlib
import math
import os
import runpy
from pathlib import Path

ROOT = Path(__file__).resolve().parent
OLD = runpy.run_path(str(ROOT.parent / "beta7/compare.py"))
HASHES = {
    "natural": "0d076f84e4790eb51225caa7ddf85789a46267f4031a11769f1379cd0bd99a44",
    "switch": "304962eabb24710e4c207393a6fb3a0585b808362c637179810d48d4a190d840",
}
VERSIONS = ("beta7", "beta8")
SAMPLES = ROOT


def cases_for(name):
    if name in OLD["HASHES"]:
        return OLD["samples"](name)
    data = (SAMPLES / (name + ".tsv")).read_bytes()
    if hashlib.sha256(data).hexdigest() != HASHES[name]:
        raise ValueError("Changed samples")
    cases = []
    for line in data.decode("utf-8").splitlines():
        group, prior, left, code, target = line.split("\t")
        cases.append(OLD["Case"](group, prior.replace(" ", "").translate(OLD["T9"]), left,
                                 code.replace(" ", "").translate(OLD["T9"]), target))
    return cases


def run(args, version, key, cases, shift=None, chain=False):
    before = version == VERSIONS[0]
    app = argparse.Namespace(exe=args.a_exe if before else args.b_exe, work=args.work)
    return OLD["run"](app, args.a if before else args.b, f"{key}-{version}", cases, shift, chain)


def subsets(name, cases):
    indices = range(len(cases))
    yield "all", indices
    if name == "switch":
        yield "ordinary", [i for i in indices if i % 60 < 50]
        yield "adversarial", [i for i in indices if i % 60 >= 50]
    elif name == "natural":
        for group in ("daily", "tech"):
            yield group, [i for i, case in enumerate(cases) if case.group == group]


def score(out, name, cases, mode, version, empty, a, rows):
    for group, ids in subsets(name, cases):
        ranks = [rows[i].rank for i in ids]
        nav = sum((r - 1) // 4 + (r - 1) % 4 for r in ranks if 0 < r <= 8)
        written = sum(rows[i].written for i in ids)
        digits = sum(len(cases[i].code) for i in ids if rows[i].written)
        deltas = []
        for ref in (empty, a):
            deltas.extend((sum(ref[i].rank != 1 and rows[i].rank == 1 for i in ids),
                           sum(ref[i].rank == 1 and rows[i].rank != 1 for i in ids)))
        out.writerow([name, group, mode, version, len(ids), ranks.count(1), written,
                      sum(r > 0 for r in ranks), *deltas, nav, digits + written + nav])


def quality(args, out):
    out.writerow(("set group context version n top1 top8 top64 gains_vs_empty losses_vs_empty "
                  f"gains_vs_{VERSIONS[0]} losses_vs_{VERSIONS[0]} nav success_keys").split())
    for name in (OLD["HASHES"] if args.mode == "legacy" else HASHES):
        cases = cases_for(name)
        conditions = [("empty", None), ("given", 0)]
        if name != "switch":
            conditions.extend((f"shift{s}", s) for s in (17, 37, 53))
        if name == "challenge":
            conditions.append(("swap", "swap"))
        for mode, shift in conditions:
            for version in VERSIONS:
                rows = run(args, version, f"{name}-{mode}", cases, shift)
                if version == VERSIONS[0]:
                    baseline = rows
                    if shift is None:
                        empty = rows
                for old, new in zip(empty, rows, strict=True):
                    if sorted(old.menu) != sorted(new.menu) or (
                            old.rank != new.rank and not (0 < old.rank <= 8 and 0 < new.rank <= 8)):
                        raise RuntimeError(f"Recall changed in {name}/{mode}/{version}")
                    if shift is None and (old.menu != new.menu or old.rank != new.rank):
                        raise RuntimeError(f"Unassisted order changed in {name}")
                score(out, name, cases, mode, version, empty, baseline, rows)


def chains(args, out):
    out.writerow(("set group version n prev1 prev64 both1 both8 both64 "
                  f"gains_vs_{VERSIONS[0]} losses_vs_{VERSIONS[0]}").split())
    for name in HASHES:
        cases = cases_for(name)
        for version in VERSIONS:
            rows = [run(args, version, f"{name}-{i}", [case], 0, chain=True)[0]
                    for i, case in enumerate(cases)]
            if version == VERSIONS[0]:
                baseline = rows
            if any(a.prior != b.prior for a, b in zip(baseline, rows, strict=True)):
                raise RuntimeError("Unexpected change to first turn")
            for group, ids in subsets(name, cases):
                pairs = [(baseline[i].prior == baseline[i].rank == 1,
                          rows[i].prior == rows[i].rank == 1) for i in ids]
                out.writerow([name, group, version, len(ids), sum(rows[i].prior == 1 for i in ids),
                              sum(rows[i].prior > 0 for i in ids),
                              *(sum(0 < rows[i].prior <= n and 0 < rows[i].rank <= n
                                    for i in ids) for n in (1, 8, 64)),
                              pairs.count((False, True)), pairs.count((True, False))])


def learned(args, out):
    """Exercise the same input against a synthetic profile after one training pass."""
    out.writerow("set version n trained top1_empty top1_given top1_shift17 lost_given lost_shift17".split())
    for name in HASHES:
        cases = cases_for(name)
        n = len(cases)
        # The worker learns only its first turn. Subsequent probes start with
        # '-' in that column so they make no edits to the learned profile.
        train = [c._replace(prev=c.code, left=c.target) for c in cases]
        empty = [c._replace(prev="-", left="-") for c in cases]
        given = [c._replace(prev="-") for c in cases]
        shifted = [c._replace(left=cases[(i + 17) % n].left) for i, c in enumerate(given)]
        for version in VERSIONS:
            rows = run(args, version, name, train + empty + given + shifted, 0, chain=True)
            control, same, other = rows[n:2*n], rows[2*n:3*n], rows[3*n:]
            out.writerow([name, version, n, sum(r.prior > 0 for r in rows[:n]),
                          *(sum(r.rank == 1 for r in group) for group in (control, same, other)),
                          *(sum(a.rank == 1 and b.rank != 1 for a, b in zip(control, group, strict=True))
                            for group in (same, other))])


def joined(args, out):
    """Compare one uninterrupted code to the same two turns from chains."""
    out.writerow(("group version n prev_only_missed next_only_missed both_missed "
                  "split1 joined1 split_only joined_only split8 joined8 joined64 "
                  "common8 split_keys joined_keys").split())
    cases = cases_for("natural")
    whole = [c._replace(code=c.prev+c.code, target=c.left+c.target) for c in cases]

    def cost(rank):
        return 1 + (rank-1)//4 + (rank-1)%4

    for version in VERSIONS:
        split = []
        for i, c in enumerate(cases):
            folder = args.split / f"natural-{i}-{version}"
            query = (folder / "queries.tsv").read_text(encoding="utf8").split()
            if query != [c.prev, c.left, c.code, c.target]:
                raise ValueError("Mismatched chains input")
            row, = (folder / "results.tsv").read_text(encoding="utf-8-sig").splitlines()
            split.append(tuple(map(int, row.split("\t")[:2])))
        rows = run(args, version, "joined", whole)
        if version == VERSIONS[0]:
            original = rows
        if any((x.rank, x.menu) != (y.rank, y.menu) for x, y in zip(original, rows, strict=True)):
            raise RuntimeError("Unassisted order changed in joined input")
        for group, ids in subsets("natural", cases):
            turns = [(split[i][0], split[i][1], rows[i].rank, len(whole[i].code)) for i in ids]
            ok = [(a == b == 1, r == 1) for a, b, r, _ in turns]
            page = [(a, b, r, n) for a, b, r, n in turns if 0 < a <= 8 and 0 < b <= 8 and 0 < r <= 8]
            out.writerow([group, version, len(ids),
                          sum(a != 1 and b == 1 for a, b, _, _ in turns),
                          sum(a == 1 and b != 1 for a, b, _, _ in turns),
                          sum(a != 1 and b != 1 for a, b, _, _ in turns),
                          sum(a for a, _ in ok), sum(b for _, b in ok),
                          ok.count((True, False)), ok.count((False, True)),
                          sum(0 < a <= 8 and 0 < b <= 8 for a, b, _, _ in turns),
                          sum(0 < r <= 8 for _, _, r, _ in turns), sum(r > 0 for _, _, r, _ in turns),
                          len(page), sum(n + cost(a) + cost(b) for a, b, _, n in page),
                          sum(n + cost(r) for _, _, r, n in page)])


def timing(args, out):
    out.writerow("version context n p50_us p95_us max_us peak_ws_bytes max_private_bytes".split())
    cases = cases_for("natural") + cases_for("switch")
    blocks = [(version, shift) for shift in (None, 0) for version in VERSIONS]
    records = {key: [] for key in blocks}
    if args.mode == "sentences":
        # Repeat the legacy length workload in small, counterbalanced blocks.
        # The synthetic prefixes are for timing only, not accuracy scoring.
        paired = runpy.run_path(str(ROOT.parent / "run-paired.py"))
        old = (ROOT.parent / "beta4/holdout.tsv").read_text(encoding="utf-8")
        items = [q for q in paired["queries"](old) if q.group == "sentence"]
        sentences = [cases[i]._replace(code=q.code, target=q.target) for i, q in enumerate(items)]
        for trial in range(3):
            for start in range(0, len(sentences), 6):
                chunk = sentences[start:start+6]
                order = blocks[::-1] if (trial + start//6 + args.reverse) % 2 == 0 else blocks
                for version, shift in order:
                    name = f"{trial}-{start}-{'empty' if shift is None else 'given'}"
                    records[version, shift].extend(run(args, version, name, chunk, shift))
    else:
        for i, key in enumerate(blocks + blocks[::-1]):
            version, shift = key
            records[key].extend(run(args, version, str(i), cases, shift))
    for (version, shift), rows in records.items():
        times = sorted(r.us for r in rows)
        out.writerow([version, "empty" if shift is None else "given", len(rows),
                      times[(len(times) - 1) // 2], times[math.ceil(len(times) * .95) - 1],
                      times[-1], max(r.peak for r in rows), max(r.private for r in rows)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    operation = {"quality": quality, "legacy": quality, "chains": chains, "learned": learned,
                 "timing": timing, "sentences": timing, "joined": joined}
    parser.add_argument("mode", choices=operation)
    parser.add_argument("--beta9", action="store_true", help="compare Beta.8 with Beta.9")
    parser.add_argument("--prior", action="store_true", help="reuse Beta.8 samples with --beta9")
    parser.add_argument("--split", type=Path, help="completed chains directory for joined")
    parser.add_argument("--reverse", action="store_true", help="reverse every sentences block")
    for field in ("a_exe", "b_exe", "a", "b", "work"):
        parser.add_argument(field, type=lambda path: Path(path).resolve())
    args = parser.parse_args()
    if args.reverse and args.mode != "sentences":
        parser.error("--reverse applies to sentences only")
    if args.mode == "joined":
        if not args.split or not (args.split / "chains.tsv").is_file():
            parser.error("joined needs --split pointing at a completed chains directory")
        args.split = args.split.resolve()
    if args.prior and (not args.beta9 or args.mode == "legacy"):
        parser.error("--prior requires --beta9 and a non-legacy mode")
    if args.beta9:
        VERSIONS = ("beta8", "beta9")
        if not args.prior and args.mode != "legacy":
            SAMPLES = ROOT.parent / "beta9"
            HASHES = {
                "natural": "088f2af6a7a03ad4ffefb91be9b03769b2bd152648d64c7e384e9a205a7c08e1",
                "switch": "669e954f82e0761001e3f3d7f66e3d56ad98d047e143033b55986fcfdb2c573b",
            }
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(path == reserved or reserved in path.parents for path in vars(args).values()
                       if isinstance(path, Path)):
                    parser.error("Use disposable test builds only")
    if args.work.exists() or args.a == args.b or any(
            runtime in args.work.parents or not (runtime / "user/build/nine_key_probe.schema.yaml").is_file()
            for runtime in (args.a, args.b)):
        parser.error("Use two prepared builds and a new, separate work directory")
    args.work.mkdir(parents=True)
    with (args.work / (args.mode + ".tsv")).open("x", encoding="utf8", newline="") as report:
        operation[args.mode](args, csv.writer(report, delimiter="\t", lineterminator="\n"))
