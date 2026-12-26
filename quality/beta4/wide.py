"""Build the multi-sentence control from a prepared build, never the installed IME."""
import argparse
import os
import shutil
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    run, work = args.run.resolve(), args.work.resolve()
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in (run, work)):
                    parser.error("Use an isolated build, never an installed copy")
    if work.exists() or run in work.parents:
        parser.error("Choose a new path outside run")
    schema = Path("user/build/nine_key_probe.schema.yaml")
    text = (run / schema).read_text(encoding="utf-8")
    anchor = "  max_homophones: 8\n"
    if (text.count(anchor) != 1 or "max_sentences:" in text or "sentence_cutoff_threshold:" in text
            or not text.rstrip().endswith("spelling_hints: 120")):
        parser.error("Expected the original compiled Beta.4 schema")
    work.mkdir(parents=True)
    for item in ("rime.dll", "shared/wanxiang-lts-zh-hans.gram", "shared/nine_key_terms.tsv",
                 "shared/lua/nine_key.lua", "user/build/default.yaml", "user/build/luna_pinyin.reverse.bin",
                 "user/build/luna_pinyin.table.bin", "user/build/nine_key_probe.prism.bin"):
        target = work / item
        target.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(run / item, target)
    shutil.copytree(run / "shared/opencc", work / "shared/opencc")
    text = text.replace(anchor, anchor + "  max_sentences: 5\n")
    (work / schema).write_text(text.rstrip() + "\n  sentence_cutoff_threshold: 1\n",
                               encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
