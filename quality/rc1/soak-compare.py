r"""Isolate session creation in an x64 MSVC developer prompt.

  python soak-compare.py NEW_WORK --build PREPARED_CHECKOUT
  python soak-compare.py EXISTING_WORK

PREPARED_CHECKOUT contains src, deps/rime/dist/include and run. Neither worker
confirms or learns. The private session changes the locking and profile options
as well as session lifetime. It is a diagnostic control only.
"""
import argparse
import csv
import math
import os
import runpy
import subprocess
from collections import defaultdict
from pathlib import Path

QA = Path(__file__).resolve().parents[1]
MODES = ("shared", "retained")


def run(build, work, compare, items):
    runtime = build / "run"
    if not (runtime / "user/build/nine_key_probe.schema.yaml").is_file() or runtime in work.parents:
        raise ValueError("Expected a deployed test build and a separate working directory")
    # Patch the test caller only. Both workers link the identical engine object.
    worker = QA / "paired.cpp"
    source = worker.read_text(encoding="utf8")
    flag = 'paired-profile", true'
    if source.count(flag) != 1:
        raise ValueError("Review paired.cpp before changing the session policy")
    work.mkdir(parents=True)
    (work / "retained.cpp").write_text(source.replace(flag, 'paired-profile", false'), encoding="utf8")
    cl = ["cl.exe", "/nologo", "/W4", "/O2", "/EHsc", "/utf-8", "/DUNICODE", "/D_UNICODE", "/DNOMINMAX",
          "/I", build / "src", "/I", build / "deps/rime/dist/include"]
    with (work / "build.log").open("xb") as log:
        for mode, sources in zip(MODES, ([worker, build / "src/rime_engine.cpp"], ["retained.cpp", "rime_engine.obj"])):
            subprocess.run([*cl, *sources, "/link", f"/out:{mode}.exe", "user32.lib", "psapi.lib"],
                           cwd=work, stdout=log, stderr=log, check=True)
    with (work / "durations.tsv").open("x", encoding="ascii", newline="") as report:
        writer = csv.writer(report, delimiter="\t", lineterminator="\n")
        writer.writerow(("case", "digit", "shared", "key_us", "menu_us", "reading_us"))
        for block in range(8):
            ids = [(i * 89) % 224 for i in range(block * 28, (block + 1) * 28)]
            for mode in (MODES if block % 2 == 0 else MODES[::-1]):
                wd = work / f"{mode}-{block}"
                (wd / "paired-profile").mkdir(parents=True)
                rows = compare["PAIR"]["run_worker"](work / (mode + ".exe"), runtime, wd, "stages",
                                                     [items[i] for i in ids])
                for i, row in zip(ids, rows, strict=True):
                    if len(row) != 3 * len(items[i].code):
                        raise RuntimeError("Missing stage timing")
                    for at in range(0, len(row), 3):
                        writer.writerow((i, at // 3 + 1, mode, *row[at:at + 3]))


def summarize(work, items):
    data = defaultdict(list)
    seen = set()
    with (work / "durations.tsv").open(encoding="ascii") as stream:
        rows = csv.reader(stream, delimiter="\t")
        next(rows)
        for case, digit, mode, key, menu, reading in rows:
            i, pos = int(case), int(digit)
            if mode not in MODES or not 0 <= i < len(items) or not 1 <= pos <= len(items[i].code):
                raise ValueError("Unexpected measurement")
            code = items[i].code
            if (i, pos, mode) in seen:
                raise ValueError("Duplicated measurement")
            seen.add((i, pos, mode))
            value = int(key) + int(menu) + int(reading)
            data[mode, "first" if pos == 1 else "rest"].append(value)
            if pos > 1:
                if code[pos-2:pos] == "44":
                    data[mode, "rest_44"].append(value)
                elif pos == 9 and code[pos-1] in "579":
                    data[mode, "rest_9th_579"].append(value)
                else:
                    data[mode, "rest_other"].append(value)
    if len(seen) != 2 * sum(len(q.code) for q in items):
        raise ValueError("Incomplete replay")
    print("mode\tphase\tn\tp50_us\tp95_us\tp99_us\tmax_us\tover20ms\tover50ms")
    for (mode, phase), values in sorted(data.items()):
        v = sorted(values)
        print(mode, phase, len(v), *(v[math.ceil(len(v)*p) - 1] for p in (.5, .95, .99, 1)),
              sum(x > 20000 for x in v), sum(x > 50000 for x in v), sep="\t")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("work", "--build"):
        parser.add_argument(name, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for name in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / name).resolve()
                if any(p and (p == reserved or reserved in p.parents) for p in (args.work, args.build)):
                    parser.error("Use a disposable build and test directory only")
    comparison = runpy.run_path(str(QA / "beta10/compare.py"))
    cases = [q for q in comparison["queries"](False, True) if q.mode == "full" and q.group != "prior"]
    if args.build:
        run(args.build, args.work, comparison, cases)
    summarize(args.work, cases)
