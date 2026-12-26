"""Ablate sentence decoding on the beta.2 snapshot and old public corpora.

Run from an x64 MSVC shell with a prepared beta.2 runtime:
  cl /nologo /W4 /EHsc /O2 /utf-8 /DNOMINMAX /I RIME_INCLUDE sentence-probe.cpp
  python -X utf8 sentence-probe.py sentence-probe.exe RUN NEW_WORK
All schema changes and Rime profiles are confined to NEW_WORK.
"""
import argparse
import csv
import math
import os
import shutil
import subprocess
from collections import defaultdict
from pathlib import Path


T9 = str.maketrans("abcdefghijklmnopqrstuvwxyz", "22233344455566677778889999")
GROUPS = {"beta2-holdout": "sentence", "holdout": "长句", "corpus": "长句"}


def inputs(quality, full):
    for group, label in GROUPS.items():
        for row in (quality / (group + ".tsv")).read_text(encoding="utf-8-sig").splitlines():
            if not row.startswith(label + "\t"):
                continue
            _, pinyin, target = row.split("\t")
            parts = pinyin.split()
            if len(parts) != len(target):
                raise ValueError(row)
            digits = [p.translate(T9) for p in parts]
            yield group, target, "direct", "".join(digits), target
            if full:
                yield group, target, "keys", "".join(digits), target
                yield group, target, "prefix", "".join(digits), target
                yield group, target, "boundary", "'".join(digits), target
                yield group, target, "exact", "'".join(parts).upper(), target
                for n in (4, 6):
                    for i in range(0, len(parts), n):
                        yield group, target, f"split{n}", "".join(digits[i:i+n]), target[i:i+n]


def stage(run, work):
    shared, compiled = work / "shared", work / "compiled"
    (shared / "lua").mkdir(parents=True)
    compiled.mkdir()
    shutil.copyfile(run / "rime.dll", work / "rime.dll")
    shutil.copytree(run / "shared/opencc", shared / "opencc")
    for name in ("lua/nine_key.lua", "nine_key_terms.tsv", "wanxiang-lts-zh-hans.gram"):
        shutil.copyfile(run / "shared" / name, shared / name)
    for name in ("default.yaml", "luna_pinyin.reverse.bin", "luna_pinyin.table.bin",
                 "nine_key_probe.prism.bin", "nine_key_probe.schema.yaml"):
        shutil.copyfile(run / "user/build" / name, compiled / name)
    return compiled / "nine_key_probe.schema.yaml"


def invoke(exe, work, variant, requests):
    payload = "".join(f"{mode}\t{code}\t{part}\n" for mode, code, part in requests)
    with (work / (variant + ".log")).open("wb") as log:
        proc = subprocess.run([exe], cwd=work, check=True, stderr=log,
                              stdout=subprocess.PIPE, input=payload.encode("utf-8"), timeout=600)
    (work / "profile").rename(work / ("profile-" + variant))
    rows = proc.stdout.decode("utf-8").splitlines()
    if len(rows) != len(requests):
        raise RuntimeError("Unexpected response count")
    return rows


def experiment(exe, work, quality, variant, detail, summary):
    tests = list(inputs(quality, variant == "base"))
    rows = invoke(exe, work, variant, [t[2:] for t in tests])
    grouped = defaultdict(lambda: defaultdict(list))
    for test, line in zip(tests, rows):
        group, target, mode, code, part = test
        values = line.split("\t")
        rank, count, same_bytes, micros, first, reading = values
        detail.writerow((variant, *test, *values))
        grouped[group, mode][target].append((int(rank), int(micros)))
    for (group, mode), sentences in grouped.items():
        ranks = [max(r if r else 257 for r, _ in s) for s in sentences.values()]
        times = sorted(sum(t for _, t in s) for s in sentences.values())
        row = (variant, group, mode, len(ranks), sum(map(len, sentences.values())),
               *(sum(r <= n for r in ranks) for n in (1, 8, 64, 256)),
               *(times[math.ceil(p * len(times)) - 1] for p in (.5, .95)))
        summary.writerow(row)
        print(*row, flush=True)


def pool(exe, work, variant, codes):
    if not codes:
        return {}
    rows = invoke(exe, work, variant, [("pool", code, "_") for code in sorted(codes)])
    result = {}
    for code, row in zip(sorted(codes), rows):
        us, total, *items = row.split("\t")
        result[code] = int(us), int(total), list(zip(items[::2], items[1::2]))
    return result


def cuts(code, first, reading):
    # Derive offsets only from the decoder's own first reading, never the target.
    syllables = reading.split()
    if len(syllables) != len(first) or "".join(syllables).translate(T9) != code:
        return {}
    offsets = {0: 0}
    offset = 0
    for i, syllable in enumerate(syllables, 1):
        offset += len(syllable)
        offsets[offset] = i
    return offsets


def expand(code, menus):
    if not menus[code][2]:
        return [], [], 0, 0
    first, reading = menus[code][2][0]
    offsets = cuts(code, first, reading)
    suffix = {first: None}
    infill = []
    first_us = total_us = 0
    for pos, start in offsets.items():
        rest = code[pos:]
        if not rest:
            continue
        us, total, items = menus[rest]
        if pos:
            first_us += us
            total_us += total
        for order, (word, spelling) in enumerate(items):
            digits = spelling.replace(" ", "").translate(T9)
            end = offsets.get(pos + len(digits))
            if not digits or end is None or not rest.startswith(digits):
                continue
            candidate = first[:start] + word + first[end:]
            if order == 0 and end == len(first):
                suffix[candidate] = None
            infill.append((order, pos, candidate))
    merged = dict(suffix)
    for _, _, candidate in sorted(infill):
        merged[candidate] = None
    return list(suffix), list(merged), first_us, total_us


def replay_suffixes(exe, work, quality):
    tests = list(inputs(quality, False))
    codes = {t[3] for t in tests}
    menus = pool(exe, work, "original", codes)
    suffixes = {c[i:] for c in codes if menus[c][2]
                for i in cuts(c, *menus[c][2][0]) if i < len(c)}
    menus.update(pool(exe, work, "suffixes", suffixes - codes))
    with (work / "suffix.tsv").open("w", encoding="utf8", newline="") as f:
        writer = csv.writer(f, delimiter="\t", lineterminator="\n")
        writer.writerow(("group", "target", "suffix_rank", "merged_rank", "suffix_count",
                         "merged_count", "extra_first_menu_us", "extra_64_us"))
        for group, target, _, code, _ in tests:
            suffix, merged, us, total = expand(code, menus)
            ranks = [lst.index(target) + 1 if target in lst else 0 for lst in (suffix, merged)]
            writer.writerow((group, target, *ranks, len(suffix), len(merged), us, total))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "run", "work"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--quality", type=Path, default=Path(__file__).parent)
    args = parser.parse_args()
    exe, run, work = args.exe.resolve(), args.run.resolve(), args.work.resolve()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(reserved == p or reserved in p.parents for p in (exe, run, work, args.quality.resolve())):
                    parser.error("Use isolated build and test directories")
    if work.exists() or run in work.parents:
        parser.error("Specify a new work directory outside the prepared runtime")
    work.mkdir(parents=True)
    config = stage(run, work)
    base = config.read_text(encoding="utf8")
    variants = {
        "base": base,
        "no-grammar": base[:base.index("\ngrammar:")] + base[base.index("\nmenu:"):],
        "homophones32": base.replace("max_homophones: 8", "max_homophones: 32"),
        "no-sentence": base.replace("enable_sentence: true", "enable_sentence: false"),
    }
    if len(set(variants.values())) != len(variants):
        parser.error("Expected beta.2 compiled schema")
    with (work / "details.tsv").open("w", encoding="utf8", newline="") as d, \
            (work / "summary.tsv").open("w", encoding="utf8", newline="") as s:
        detail = csv.writer(d, delimiter="\t", lineterminator="\n")
        summary = csv.writer(s, delimiter="\t", lineterminator="\n")
        detail.writerow(("variant", "group", "target", "mode", "code", "part", "rank",
                         "count", "same_bytes64", "us", "first", "reading"))
        summary.writerow(("variant", "group", "mode", "n", "parts", "top1", "top8",
                          "top64", "top256", "p50_us", "p95_us"))
        for name, schema in variants.items():
            config.write_text(schema, encoding="utf8")
            experiment(exe, work, args.quality, name, detail, summary)
            d.flush()
            s.flush()
    config.write_text(base, encoding="utf8")
    replay_suffixes(exe, work, args.quality)


if __name__ == "__main__":
    main()
