"""Timing controls. Only the disposable copy of the compiled test schema changes.

python diagnose.py PAIRED_EXE PREPARED_RUN NEW_WORK
No commits or training. The controls intentionally change candidate behavior.
The archived no_sentence row toggled a table_translator option ignored by
script_translator in librime 1.19.0. Do not use it to attribute sentence cost.
"""
import argparse
import csv
import math
import os
import re
import runpy
import shutil
from collections import defaultdict
from pathlib import Path

QA = Path(__file__).resolve().parents[1]
CONTROLS = ("rc", "no_more", "no_grammar", "no_user_dict")
SCHEMA = "user/build/nine_key_probe.schema.yaml"


def configuration(text, mode):
    before, primary = text.rsplit("\ntranslator:\n", 1)
    if mode == "no_more":
        before = before.replace('    - "lua_filter@*nine_key*more"\n', "")
    elif mode == "no_grammar":
        before, n = re.subn(r"(?m)^grammar:\n(?:  [^\n]+\n)+", "", before)
        if n != 1:
            raise RuntimeError("Check grammar block")
    elif mode == "no_user_dict":
        primary = primary.replace("enable_user_dict: true", "enable_user_dict: false")
    result = before + "\ntranslator:\n" + primary
    if (mode == "rc") != (result == text):
        raise RuntimeError("Unexpected schema format")
    return result


def run(exe, prepared, work):
    compare = runpy.run_path(str(QA / "beta10/compare.py"))
    cases = [q for q in compare["queries"](False, True) if q.mode == "full" and q.group != "prior"]
    if len(cases) != 224:
        raise RuntimeError("Expected frozen Beta.12 set")
    work.mkdir()
    scratch = work / "runtime"
    for rel in ("rime.dll", "shared/lua/nine_key.lua", "shared/nine_key_terms.tsv",
                "shared/wanxiang-lts-zh-hans.gram", "shared/opencc/t2s.json",
                "shared/opencc/TSCharacters.ocd2", "shared/opencc/TSPhrases.ocd2",
                "user/build/default.yaml", "user/build/luna_pinyin.reverse.bin",
                "user/build/luna_pinyin.table.bin", "user/build/nine_key_probe.prism.bin"):
        src, dst = prepared / rel, scratch / rel
        if not src.resolve().is_relative_to(prepared):
            raise ValueError("Unexpected input outside build")
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    text = (prepared / SCHEMA).read_text(encoding="utf-8-sig")
    configs = {m: configuration(text, m).encode("utf8") for m in CONTROLS}
    values = defaultdict(list)
    # Interleave each control on the same block. Only one worker at a time
    # can use this copy of the runtime. The previous process exits first.
    for block in range(8):
        batch = [cases[(i * 89) % 224] for i in range(block * 28, block * 28 + 28)]
        for mode in (CONTROLS if block % 2 == 0 else CONTROLS[::-1]):
            folder = work / f"{block}-{mode}"
            (folder / "paired-profile").mkdir(parents=True)
            (scratch / SCHEMA).write_bytes(configs[mode])
            rows = compare["PAIR"]["run_worker"](exe, scratch, folder, "stages", batch)
            log = (folder / "rime.log").read_text(encoding="utf8", errors="replace")
            if re.search(r"(?m)^[EF] |stack traceback", log):
                raise RuntimeError(f"Check runtime log for {mode}")
            grammar = "use grammar: wanxiang-lts-zh-hans" in log
            if grammar == (mode == "no_grammar"):
                raise RuntimeError(f"Unexpected grammar state for {mode}")
            for item, row in zip(batch, rows, strict=True):
                if len(row) != 3 * len(item.code):
                    raise RuntimeError("Invalid stage count")
                for i in range(len(item.code)):
                    group = "first" if i == 0 else "rest_44" if item.code[i-1:i+1] == "44" else "other"
                    values[mode, group].append(sum(row[3*i:3*i+3]))
            print("checked", block, mode, flush=True)
    with (work / "diagnosis.tsv").open("x", encoding="utf8", newline="") as out:
        write = csv.writer(out, delimiter="\t", lineterminator="\n").writerow
        write("mode segment n p50_us p95_us p99_us max_us over20ms over50ms".split())
        for (mode, group), times in values.items():
            t = sorted(times)
            write([mode, group, len(t), *(t[math.ceil(len(t)*p)-1] for p in (.5, .95, .99, 1)),
                   sum(v > 20000 for v in t), sum(v > 50000 for v in t)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("exe", "prepared", "work"):
        parser.add_argument(key, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for name in ("NineKeyTsf", "NineKeyTsfBeta"):
                if any(path.is_relative_to((Path(os.environ[key]) / name).resolve()) for path in vars(args).values()):
                    parser.error("Use only an isolated public build")
    if (args.work.exists() or args.work.is_relative_to(args.prepared) or not args.exe.is_file()
            or not (args.prepared / SCHEMA).is_file()):
        parser.error("Expected a public build and a new, separate directory")
    run(**vars(args))
