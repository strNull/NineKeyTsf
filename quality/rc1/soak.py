r"""Replay the frozen Beta.12 phrases and sentences against a prepared, isolated x64 build.

In an empty build directory using x64 MSVC, set SRC, RIME_INCLUDE and RC1 before running:
  cl /nologo /W4 /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /I SRC /I RIME_INCLUDE RC1\soak.cpp SRC\rime_engine.cpp /link user32.lib psapi.lib
  python RC1\soak.py NEW_WORK --exe soak.exe --run PREPARED_RUN --seconds 620
  python RC1\soak.py EXISTING_WORK

Only stdout contains the aggregate report. Keep the trace, profiles and logs local.
The timing loop runs one thread, with no intentional pauses or external application writes.
"""
import argparse
import csv
import math
import os
import re
import runpy
import subprocess
import time
from collections import defaultdict
from pathlib import Path


def samples():
    qa = Path(__file__).resolve().parents[1]
    compare = runpy.run_path(str(qa / "beta10/compare.py"))
    return [q for q in compare["queries"](False, True) if q.mode == "full" and q.group != "prior"]


def restart(exe, run, work):
    # Simulate a child exiting without closing its active Rime session. This
    # harness only signals its own disposable subprocess, never an application.
    with (work / "restart.log").open("xb") as log:
        ready = work / "ready.txt"
        with ready.open("xb") as signal, subprocess.Popen(
            [exe, run, "hold"], cwd=work, stdin=subprocess.PIPE, stdout=signal, stderr=log
        ) as owner:
            try:
                until = time.monotonic() + 30
                while not ready.stat().st_size:
                    if time.monotonic() > until or owner.poll() is not None:
                        raise RuntimeError("The isolated learning lease was not acquired")
                    time.sleep(.05)
                if ready.read_bytes().strip() != b"held":
                    raise RuntimeError("Invalid startup signal")
                subprocess.run([exe, run, "blocked"], cwd=work, stderr=log, timeout=30, check=True)
                owner.communicate(b"x\n", timeout=30)
                if owner.returncode != 42:
                    raise RuntimeError("Unexpected recovery worker status")
            finally:
                if owner.poll() is None:
                    owner.kill()
        subprocess.run([exe, run, "restart"], cwd=work, stderr=log, timeout=30, check=True)
    print("PASS isolated contention, process exit and learned preference after restart")


def report(work, cases):
    # All row numbers refer to synthetic queries. Never emit phrases or key sequences.
    data = defaultdict(list)
    repeated = defaultdict(list)
    snapshots = []
    finished = digits = changed = 0
    with (work / "trace.tsv").open(encoding="ascii") as stream:
        for phase, *values in csv.reader(stream, delimiter="\t"):
            iteration, *rest = map(int, values)
            if iteration != finished:
                raise RuntimeError("Missing or duplicated combination")
            if phase == "sample":
                snapshots.append((iteration, *rest))
                continue
            row, *rest = rest
            if row != (iteration * 89) % len(cases):
                raise RuntimeError("Unexpected replay order")
            code = cases[row].code
            if phase == "digit":
                pos, key, menu, reading = rest
                digits += 1
                if pos != digits:
                    raise RuntimeError("Missing digit")
                total = key + menu + reading
                group = "first" if pos == 1 else "rest"
                for name, value in zip(("", "_engine", "_menu", "_reading"), (total, key, menu, reading)):
                    data[group + name].append(value)
                if pos > 1:
                    repeated[row, pos].append(total)
                    if code[pos-2:pos] == "44":
                        data["rest_44"].append(total)
                    elif pos == 9 and code[pos - 1] in "579":
                        data["rest_9th_579"].append(total)
                    else:
                        data["rest_other"].append(total)
            elif phase == "changed":
                changed += 1
            else:
                if digits != len(code) or len(rest) != 1:
                    raise RuntimeError("Truncated combination")
                data[phase].append(rest[0])
                if phase not in ("edit", "reject"):
                    digits = 0
                    finished += 1
    if not finished or snapshots[-1][0] != finished or digits:
        raise RuntimeError("Missing end-of-run sample")
    with (work / "rime.log").open(encoding="utf8", errors="replace") as log:
        for line in log:
            if line.startswith(("E ", "F ")) or "soak failure" in line or "stack traceback" in line:
                raise RuntimeError("Review errors in the local log")
            match = re.search(r"prescription='lua_translator@\*nine_key\*decode'.*?cost_us=(\d+)", line)
            if match:
                data["session_translator_init"].append(int(match[1]))
    print("phase\tn\tp50_us\tp95_us\tp99_us\tmax_us\tover20ms\tover50ms")
    for key, times in sorted(data.items()):
        t = sorted(times)
        print(key, len(t), *(t[math.ceil(p * len(t)) - 1] for p in (.5, .95, .99, 1)),
              sum(v > 20000 for v in t), sum(v > 50000 for v in t), sep="\t")
    print("completed\telapsed_us\tws_bytes\tprivate_bytes\tpeak_ws_bytes\thandles\tthreads")
    for point in snapshots:
        print(*point, sep="\t")
    stable = [(row, pos, len(times), min(times), max(times)) for (row, pos), times in repeated.items()
              if len(times) >= 3 and min(times) > 20000]
    print("zero_based_query\tposition\trepeats\tmin_us\tmax_us")
    for row in sorted(stable):
        print(*row, sep="\t")
    if changed:
        raise RuntimeError(f"Post-rejection menu or preedit changed {changed} times")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for field in ("work", "--exe", "--run"):
        parser.add_argument(field, type=lambda s: Path(s).resolve())
    parser.add_argument("--seconds", type=int, default=620)
    parser.add_argument("--learn-visible", action="store_true",
                        help="Always select and learn visible targets, cancel misses, skip fault injection")
    a = parser.parse_args()
    if a.learn_visible and not a.exe:
        parser.error("--learn-visible requires a new run with --exe and --run")
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for name in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / name).resolve()
                if any(p and (p == reserved or reserved in p.parents) for p in (a.work, a.exe, a.run)):
                    parser.error("Use an isolated test build and disposable directory")
    cases = samples()
    if a.exe or a.run:
        if (not a.exe or not a.run or not a.exe.is_file() or a.run in a.work.parents or
                not (a.run / "user/build/nine_key_probe.schema.yaml").is_file() or a.work.exists()
                or not 1 <= a.seconds <= 86400):
            parser.error("Use a prepared test build, separate new work directory and 1–86400 seconds")
        a.work.mkdir(parents=True)
        restart(a.exe, a.run, a.work)
        (a.work / "queries.tsv").write_text("".join(f"{q.code}\t{q.target}\n" for q in cases), encoding="utf8")
        with (a.work / "trace.tsv").open("xb") as trace, (a.work / "rime.log").open("xb") as log:
            options = ["--learn-visible"] if a.learn_visible else []
            subprocess.run([a.exe, a.run, str(a.seconds), *options], cwd=a.work, stdout=trace,
                           stderr=log, timeout=a.seconds + 60, check=True)
    report(a.work, cases)


if __name__ == "__main__":
    main()
