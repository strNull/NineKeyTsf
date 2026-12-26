r"""Profile the isolated Rime console worker. No TSF registration or live data.

Build perf3.cpp against the corresponding engine in a scratch x64 MSVC shell.
  cl /nologo /W4 /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /I SRC /I RIME_INCLUDE QUALITY\perf3.cpp SRC\rime_engine.cpp /link user32.lib psapi.lib
  python QUALITY\perf3.py perf3.exe RUN NEW_WORK --rounds 3

RUN is a prepared build, like run-paired.py. NEW_WORK must not exist. The
worker opens a new synthetic profile per scenario and refreshes the menu
after every key. Each measure process confirms 10 full spellings without
learning and cancels 20 short spellings. Each train process commits all 10
full spellings with learning, from an empty profile. The first measurement
is included. Timings exclude drawing and IPC. Memory is sampled at the
last key. Peak working set is the process high water mark at that point.
Control variants copy only prebuilt resources to NEW_WORK, omit the static
index, then also remove the filter. The base-only variant retains the
trained Rime pinyin dictionary, with all supplementary profile files absent.
Use --runtime-only to skip controls and avoid the resource copies.
"""
import argparse
import csv
import io
import math
import os
import shutil
import subprocess
from collections import defaultdict
from pathlib import Path


def controls(run, work):
    # Never change the supplied build. Worker profiles live elsewhere.
    result = {}
    for name in ("no-terms", "no-filter"):
        root = work / ("run-" + name)
        for item in ("rime.dll", "shared/wanxiang-lts-zh-hans.gram",
                     "user/build/default.yaml", "user/build/luna_pinyin.reverse.bin",
                     "user/build/luna_pinyin.table.bin", "user/build/nine_key_probe.prism.bin",
                     "user/build/nine_key_probe.schema.yaml"):
            dest = root / item
            dest.parent.mkdir(exist_ok=True, parents=True)
            shutil.copy2(run / item, dest)
        shutil.copytree(run / "shared/opencc", root / "shared/opencc")
        if name == "no-filter":
            schema = root / "user/build/nine_key_probe.schema.yaml"
            text = schema.read_text(encoding="utf-8")
            entry = '    - "lua_filter@*nine_key"\n'
            if text.count(entry) != 1:
                raise ValueError("Expected one nine_key filter in the prepared schema")
            extra = '    - "lua_filter@*nine_key*more"\n'
            schema.write_text(text.replace(entry, "").replace(extra, ""), encoding="utf-8")
        else:
            shutil.copytree(run / "shared/lua", root / "shared/lua")
        result[name] = root
    return result


def probe(exe, run, folder, train):
    with (folder / "rime.log").open("wb") as log:
        result = subprocess.run([exe, run, "train" if train else "measure"], cwd=folder,
                                stdout=subprocess.PIPE, stderr=log, check=True, timeout=180)
    rows = list(csv.DictReader(io.StringIO(result.stdout.decode("ascii")), delimiter="\t"))
    if len(rows) != (10 if train else 30):
        raise RuntimeError(f"Unexpected sample count at {folder}")
    for index, row in enumerate(rows):
        mode = row.pop("mode")
        values = {k: int(v) for k, v in row.items()}
        yield dict(index=index, mode=mode, **values)


def stats(scenario, rows):
    def percentile(values, fraction=.5):
        return sorted(values)[math.ceil(len(values) * fraction) - 1] if values else ""

    values = dict(scenario=scenario, n=len(rows))
    for field in ("init_us", "key1_us", "key2_us", "key3_us", "rest_us", "menus_us",
                  "decode_us", "confirm_us", "clear_us"):
        if field == "menus_us":
            sample = [r["menu1_us"] + r["menu2_us"] + r["menu3_us"] + r["menu_rest_us"] for r in rows]
        elif field in ("confirm_us", "clear_us"):
            sample = [r["finish_us"] for r in rows if (r["mode"] == "full") == (field == "confirm_us")]
        else:
            sample = [r[field] for r in rows if field != "init_us" or r["index"] == 0]
        for p in (50, 95):
            values[f"{field}_p{p}"] = percentile(sample, p / 100)
    values["peak_ws_bytes"] = max(r["peak_ws_bytes"] for r in rows)
    values["max_sampled_private_bytes"] = max(r["private_bytes"] for r in rows)
    return values


def write(path, rows):
    with path.open("w", encoding="utf-8", newline="") as stream:
        table = csv.DictWriter(stream, fieldnames=list(rows[0]), delimiter="\t", lineterminator="\n")
        table.writeheader()
        table.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("exe", "run", "work"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--runtime-only", action="store_true")
    args = parser.parse_args()
    exe, run, work = (p.resolve() for p in (args.exe, args.run, args.work))
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for name in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / name).resolve()
                if any(p == reserved or reserved in p.parents for p in (exe, run, work)):
                    parser.error("Use isolated build and test directories")
    if args.rounds < 1 or work.exists() or run in work.parents:
        parser.error("Use positive rounds and a new work directory outside RUN")
    if not all(p.is_file() for p in (exe, run / "rime.dll", run / "user/build/nine_key_probe.schema.yaml")):
        parser.error("Build the worker and deploy the prepared runtime first")
    work.mkdir(parents=True)
    variants = {"fresh": run, "learned": run}
    if not args.runtime_only:
        variants.update({"base-only": run, **controls(run, work)})
    groups = defaultdict(list)
    for i in range(args.rounds):
        train = work / f"{i}-train"
        seed = train / "perf-profile"
        seed.mkdir(parents=True)
        groups["train"].extend(dict(trial=i, **row) for row in probe(exe, run, train, True))
        names = list(variants)
        if i % 2:
            names.reverse()
        for name in names:
            folder = work / f"{i}-{name}"
            profile = folder / "perf-profile"
            if name == "learned":
                shutil.copytree(seed, profile)
            else:
                profile.mkdir(parents=True)
                if name != "fresh":
                    shutil.copytree(seed / "luna_pinyin.userdb", profile / "luna_pinyin.userdb")
            groups[name].extend(dict(trial=i, **row) for row in probe(exe, variants[name], folder, False))
        print(f"Completed trial {i + 1} of {args.rounds}", flush=True)
    write(work / "details.tsv", [dict(scenario=s, **r) for s, rows in groups.items() for r in rows])
    summary = [stats(s, rows) for s, rows in groups.items()]
    write(work / "summary.tsv", summary)
    for r in summary:
        print(f"{r['scenario']:10} n={r['n']} key1={r['key1_us_p50']} key3={r['key3_us_p50']} "
              f"decode p50/p95={r['decode_us_p50']}/{r['decode_us_p95']} us "
              f"peak WS={r['peak_ws_bytes']/2**20:.1f} MiB")


if __name__ == "__main__":
    main()
