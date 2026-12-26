"""Three processes, one new profile. Use a separately built multi.exe and a prepared public runtime."""
import argparse
import csv
import math
import os
from pathlib import Path
import queue
import runpy
import subprocess
import threading
import time
from collections import defaultdict

SAMPLES = runpy.run_path(str(Path(__file__).resolve().parents[2] / "rc1/soak.py"))["samples"]


class Worker:
    def __init__(self, args, slot, generation):
        self.slot, self.generation = slot, generation
        self.responses = queue.Queue()
        with (args.work / f"rime-{slot}-{generation}.log").open("xb") as log:
            self.child = subprocess.Popen(
                [args.exe, args.runtime], cwd=args.work, stdin=subprocess.PIPE,
                stdout=subprocess.PIPE, stderr=log, env={**os.environ, "NINEKEY_TEST_MULTI": "1"})
        # A blocked worker must not hang this run or leave a process holding the test profile.
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()
        try:
            self.reply("ready")
        except BaseException:
            self.close()
            raise

    def read(self):
        for line in self.child.stdout:
            self.responses.put(line)
        self.responses.put(b"")

    def reply(self, name):
        try:
            fields = self.responses.get(timeout=30).split()
        except queue.Empty as exc:
            raise TimeoutError(f"Worker {self.slot} timed out at {name}") from exc
        if not fields or fields[0] != name.encode("ascii"):
            raise RuntimeError(f"Worker {self.slot} failed at {name}, inspect its local log")
        return tuple(map(int, fields[1:]))

    def send(self, command):
        self.child.stdin.write((command + "\n").encode("utf-8"))
        self.child.stdin.flush()

    def ask(self, command):
        self.send(command)
        return self.reply(command.split(" ", 1)[0])

    def finish(self, crash=False, force=False):
        if force and crash:
            if self.child.poll() is not None:
                raise RuntimeError("Worker exited before interruption")
            # Only the synthetic child we own, while holding the lease.
            self.child.kill()
            expected = 1  # Windows subprocess.kill uses TerminateProcess.
        else:
            self.send("crash" if crash else "quit")
            expected = 42 if crash else 0
        if self.child.wait(timeout=30) != expected:
            raise RuntimeError(f"Unexpected exit from worker {self.slot}")
        self.close()

    def close(self):
        if self.child.poll() is None:
            self.child.kill()
            self.child.wait(timeout=10)
        self.reader.join(timeout=10)
        self.child.stdin.close()
        self.child.stdout.close()


def run(args):
    cases = SAMPLES()
    if len(cases) != 224:
        raise ValueError("Expected the frozen Beta.12 full-code set")
    args.work.mkdir(parents=True)
    (args.work / "multi-profile").mkdir()
    workers = []
    timings = defaultdict(list)
    rounds = digits = crashes = probes = 0

    def action(app, name):
        duration, = app.ask(name)
        timings[name].append(duration)

    def preference(app, mode):
        nonlocal probes
        rank, _ = app.ask("begin 64\t拟")
        if not rank or (mode == "cold" and rank == 1) or (mode in ("check", "hold") and rank != 1):
            raise RuntimeError(f"Unexpected preference at {mode} on worker {app.slot}")
        if mode == "hold":
            return
        if mode == "check":
            probes += 1
        app.ask({"check": "private", "learn": "learn", "cold": "cancel"}[mode])

    def interrupt():
        nonlocal crashes
        a, b, c = workers
        preference(c, "hold")
        action(a, "blocked")
        c.finish(crash=True, force=args.force_exit)
        crashes += 1
        preference(a, "check")  # Immediately try again in the same previously denied process.
        preference(b, "check")
        workers[2] = Worker(args, "C", crashes)
        preference(workers[2], "check")

    def sample():
        for w in workers:
            working, private, peak, handles = w.ask("sample")
            stats.writerow([round(time.monotonic() - start, 3), rounds, w.slot, w.generation,
                            working, private, peak, handles])
        stream.flush()

    try:
        for slot in "ABC":
            workers.append(Worker(args, slot, 0))
        # Warm all three readers before publishing a change. This catches stale caches.
        for w in workers:
            preference(w, "cold")
        for _ in range(12):
            preference(workers[0], "learn")
        for w in workers[1:]:
            preference(w, "check")
        interrupt()
        with (args.work / "resources.tsv").open("x", encoding="ascii", newline="") as stream:
            stats = csv.writer(stream, delimiter="\t", lineterminator="\n")
            stats.writerow("elapsed_s rounds slot generation ws_bytes private_bytes peak_ws_bytes handles".split())
            start = time.monotonic()
            next_sample, next_crash = start + 30, start + args.interrupt
            sample()
            while rounds < 3 or time.monotonic() < start + args.seconds:
                active, waiting = workers[rounds % 3], workers[(rounds + 1) % 3]
                case = cases[(rounds * 89) % len(cases)]
                rank, first = active.ask(f"begin {case.code}\t{case.target}")
                timings["first"].append(first)
                digits += len(case.code)
                action(waiting, "blocked")
                if not rank or rounds % 7 == 1:
                    action(active, "cancel")
                else:
                    if rounds % 7 == 0:
                        action(active, "reject")
                        action(waiting, "blocked")
                    action(active, "private" if rounds % 2 else "learn")
                rounds += 1
                now = time.monotonic()
                if now >= next_crash:
                    interrupt()
                    next_crash = now + args.interrupt
                if now >= next_sample:
                    sample()
                    print(f"progress elapsed={now-start:.1f}s rounds={rounds}", flush=True)
                    next_sample = now + 30
                if args.pause_ms:
                    time.sleep(args.pause_ms / 1000)
            sample()
            elapsed = time.monotonic() - start
        for w in workers:
            preference(w, "check")
            w.finish()
    finally:
        for w in workers:
            w.close()

    for log in args.work.glob("rime-*.log"):
        with log.open(encoding="utf8", errors="replace") as stream:
            for line in stream:
                if line.startswith(("E ", "F ")) or "stack traceback" in line or "multi failure" in line:
                    raise RuntimeError(f"Inspect {log.name}")
    with (args.work / "timing.tsv").open("x", encoding="ascii", newline="") as stream:
        out = csv.writer(stream, delimiter="\t", lineterminator="\n")
        out.writerow("phase n p50_us p95_us p99_us max_us over50ms".split())
        for name, values in sorted(timings.items()):
            values.sort()
            out.writerow([name, len(values), *(values[math.ceil(len(values) * p) - 1] for p in (.5, .95, .99, 1)),
                          sum(t > 50000 for t in values)])
    summary = dict(elapsed_s=round(elapsed, 3), rounds=rounds, digits=digits, crashes=crashes,
                   preference_checks=probes, pause_ms=args.pause_ms, interrupt_s=args.interrupt,
                   method="terminate" if args.force_exit else "crt_exit")
    with (args.work / "summary.tsv").open("x", encoding="ascii", newline="") as stream:
        out = csv.writer(stream, delimiter="\t", lineterminator="\n")
        out.writerow(summary)
        out.writerow(summary.values())
    print("PASS", *(f"{k}={v}" for k, v in summary.items()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("exe", "runtime", "work"):
        parser.add_argument(key, type=lambda path: Path(path).resolve())
    parser.add_argument("--seconds", type=int, default=30)
    parser.add_argument("--interrupt", type=int, default=900, help="seconds between simulated exits of C")
    parser.add_argument("--pause-ms", type=int, default=0, help="extra idle time after each test composition")
    parser.add_argument("--force-exit", action="store_true", help="terminate the held child from the harness")
    args = parser.parse_args()
    if args.force_exit and os.name != "nt":
        parser.error("Forced exit is only supported on Windows")
    for var in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432", "ProgramFiles(x86)"):
        if var in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[var]) / app).resolve()
                if any(p.is_relative_to(reserved) for p in (args.exe, args.runtime, args.work)):
                    parser.error("Use only an isolated test build and a fresh profile")
    if (args.work.exists() or args.work.is_relative_to(args.runtime) or not args.exe.is_file() or
            not (args.runtime / "user/build/nine_key_probe.schema.yaml").is_file() or
            not 1 <= args.seconds <= 86400 or not 1 <= args.interrupt <= 86400 or
            not 0 <= args.pause_ms <= 10000):
        parser.error("Expected a test build, new directory and valid durations")
    run(args)
