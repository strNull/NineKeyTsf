r"""Offline regression test, run with disposable profiles only.

Build from an x64 MSVC developer prompt in a scratch directory:
  cl /nologo /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /I SRC /I RIME_INCLUDE QUALITY\alias-test.cpp SRC\rime_engine.cpp /link user32.lib
  python QUALITY\check-alias.py alias-test.exe RUN NEW_WORK [--baseline | --beta3 | --supplement | --rerank]

RUN is an isolated prepared runtime as in run-paired.py. Use --baseline only
for beta.1, where all three short forms remain off the first page even after
successful full spelling commits. Use --beta3 for the pre-guard behavior.
Use --supplement to also verify Beta.5 sentence selection across processes.
Use --rerank for both Beta.5 and Beta.6 checks with a Beta.6 runtime.
This fixture is not an accuracy corpus.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("exe", "run", "work"):
        parser.add_argument(name, type=Path)
    versions = parser.add_mutually_exclusive_group()
    versions.add_argument("--baseline", action="store_true")
    versions.add_argument("--beta3", action="store_true")
    versions.add_argument("--supplement", action="store_true")
    versions.add_argument("--rerank", action="store_true")
    args = parser.parse_args()
    exe, run, work = (p.resolve() for p in (args.exe, args.run, args.work))
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432"):
        if key in os.environ:
            for app in ("NineKeyTsf", "NineKeyTsfBeta"):
                reserved = (Path(os.environ[key]) / app).resolve()
                if any(p == reserved or reserved in p.parents for p in (exe, run, work)):
                    parser.error("Use isolated build and test directories")
    if work == run or run in work.parents or work in run.parents or work.exists():
        parser.error("Work must be a new directory separate from the prepared build")
    if not all(p.is_file() for p in (exe, run / "rime.dll", run / "user/build/nine_key_probe.schema.yaml")):
        parser.error("Missing worker or prepared runtime")
    if args.supplement or args.rerank:
        schema = (run / "user/build/nine_key_probe.schema.yaml").read_text(encoding="utf-8-sig")
        section = re.search(r"(?m)^nine_key_more:\n((?:  [^\n]+(?:\n|$))+)", schema)
        if not section or re.findall(r"(?m)^  enable_user_dict: (.+)$", section[1]) != ["false"]:
            parser.error("Expected a read-only nine_key_more in the compiled schema")
    work.mkdir(parents=True)

    def invoke(folder, action):
        print(f"{folder.name}: {action}", flush=True)
        with (folder / "rime.log").open("ab") as log:
            subprocess.run([exe, run, action], cwd=folder, check=True, stderr=log, timeout=90)

    for action in ("reject", "private", "interrupt", "train"):
        if args.rerank:
            ranked = work / ("rerank_" + action)
            (ranked / "profile").mkdir(parents=True)
            invoke(ranked, ranked.name)
            invoke(ranked, "rerank_learned" if action == "train" else "rerank_cold")
            if action == "train":
                corrected = work / "rerank_correct"
                (corrected / "profile").mkdir(parents=True)
                invoke(corrected, corrected.name)
                invoke(corrected, "rerank_corrected")
        if args.supplement or args.rerank:
            extra = work / ("supplement_" + action)
            (extra / "profile").mkdir(parents=True)
            invoke(extra, extra.name)
            invoke(extra, "supplement_learned" if action == "train" else "supplement_cold")
            if (extra / "profile/nine_key_more.userdb").exists():
                raise RuntimeError("The supplementary translator created a user database")
        folder = work / action
        profile = folder / "profile"
        profile.mkdir(parents=True)
        invoke(folder, action)
        # Always cross a process boundary, including for the negative controls.
        invoke(folder, "learned" if action == "train" and not args.baseline else "cold")
        if (profile / "nine_key_alias.userdb").exists():
            raise RuntimeError(f"Unexpected Beta.2 alias storage after {action}")
        if action == "train":
            if not args.baseline:
                invoke(folder, "select")
                invoke(folder, "explicit")
                invoke(folder, "correct")
                invoke(folder, "corrected")
                if not args.beta3:
                    for action_after_correction in ("private_short", "rejected_short", "reenter_short"):
                        invoke(folder, action_after_correction)
                        invoke(folder, "corrected")
                    invoke(folder, "select")
                    invoke(folder, "corrected")
                invoke(folder, "select")
                invoke(folder, "explicit")
                invoke(folder, "correct_locked")
                invoke(folder, "corrected")
                if not args.beta3:
                    invoke(folder, "select")
                    invoke(folder, "corrected")
                    invoke(folder, "select")
                    invoke(folder, "explicit")
            with (profile / "nine_key_phrases.txt").open("x", encoding="utf-8") as phrases:
                phrases.write("固定短语\t2526\t1\n")
            invoke(folder, "custom")
    print("Alias regression checks passed")


if __name__ == "__main__":
    main()
