"""Exercise a live userdb across repeated child exits. Use only isolated public test builds."""
import argparse
from contextlib import closing
import os
from pathlib import Path
import runpy
import time

probe = runpy.run_path(str(Path(__file__).with_name("run.py")))
Worker = probe["Worker"]


def preference(app, action):
    rank, _ = app.ask("begin 64\t拟")
    if not rank or (action != "learn" and rank != 1):
        raise RuntimeError(f"Preference check failed on {app.slot} at {action}")
    if action != "hold":
        app.ask(action)


def run(args):
    cases = probe["SAMPLES"]()
    if len(cases) != 224:
        raise ValueError("Expected the frozen Beta.12 full-code set")
    args.work.mkdir(parents=True, exist_ok=False)
    (args.work / "multi-profile").mkdir()
    with (args.work / "exits.tsv").open("x", encoding="ascii") as log, \
            closing(Worker(args, "A", 0)) as a, closing(Worker(args, "B", 0)) as b:
        print("trial\tmode\texit_us", file=log, flush=True)
        for _ in range(12):
            preference(a, "learn")
        preference(b, "private")
        for i in range(args.rounds):
            with closing(Worker(args, "C", i)) as c:
                # Repeat the failing write/reopen sequence, including the gaps between triples.
                for j in range(3):
                    case = cases[((5 * i + j) * 89) % len(cases)]
                    rank, _ = c.ask(f"begin {case.code}\t{case.target}")
                    c.ask("learn" if rank else "cancel")
                preference(c, "hold")
                a.ask("blocked")
                start = time.perf_counter_ns()
                if args.mode == "clean":
                    c.ask("cancel")
                try:
                    c.finish(crash=args.mode != "clean", force=args.mode == "force")
                except Exception:
                    print(f"FAIL mode={args.mode} trial={i}", flush=True)
                    raise
                elapsed = (time.perf_counter_ns() - start) // 1000
                preference(a, "private")
                preference(b, "private")
                print(i, args.mode, elapsed, sep="\t", file=log, flush=True)
        a.finish()
        b.finish()
    for path in args.work.glob("rime-*.log"):
        with path.open(encoding="utf-8", errors="replace") as stream:
            for line in stream:
                if line.startswith(("E ", "F ")) or "stack traceback" in line or "multi failure" in line:
                    raise RuntimeError(f"Inspect {path.name}")
    print(f"PASS mode={args.mode} rounds={args.rounds} readbacks={2 * args.rounds}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "runtime", "work"):
        parser.add_argument(name, type=lambda path: Path(path).resolve())
    parser.add_argument("--rounds", type=int, default=50)
    parser.add_argument("--mode", choices=("crash", "clean", "force"), default="crash",
                        help="held _Exit(42), cancel then quit, or held TerminateProcess")
    args = parser.parse_args()
    if os.name != "nt" or not 1 <= args.rounds <= 1000:
        parser.error("Use Windows and 1 to 1000 rounds")
    for var in ("LOCALAPPDATA", "APPDATA", "ProgramFiles", "ProgramW6432", "ProgramFiles(x86)"):
        if var in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[var]) / app).resolve()
                if any(p.is_relative_to(reserved) for p in (args.exe, args.runtime, args.work)):
                    parser.error("Do not use installed or personal data paths")
    if (args.work.exists() or args.work.is_relative_to(args.runtime) or not args.exe.is_file()
            or not (args.runtime / "rime.dll").is_file()
            or not (args.runtime / "user/build/nine_key_probe.schema.yaml").is_file()):
        parser.error("Expected a test probe, prepared runtime and a new isolated work directory")
    run(args)
