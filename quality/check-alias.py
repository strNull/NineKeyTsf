r"""Offline regression test, run with disposable profiles only.

Build from an x64 MSVC developer prompt in a scratch directory:
  cl /nologo /EHsc /O2 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /I SRC /I RIME_INCLUDE QUALITY\alias-test.cpp SRC\rime_engine.cpp /link user32.lib
  python QUALITY\check-alias.py alias-test.exe RUN NEW_WORK [--baseline | --beta3 | --supplement | --rerank | --context | --confidence | --continuous | --paths | --learning]

RUN is an isolated prepared runtime as in run-paired.py. Use --baseline only
for beta.1, where all three short forms remain off the first page even after
successful full spelling commits. Use --beta3 for the pre-guard behavior.
Use --supplement to also verify Beta.5 sentence selection across processes.
Use --rerank for both Beta.5 and Beta.6 checks with a Beta.6 runtime.
Use --context to additionally verify Beta.7 context isolation and correction.
Use --confidence to include the Beta.9 guard for strong original choices.
Use --continuous for Beta.10 terminal initials, full er and numeric replay.
Use --paths for Beta.11 sentence recall, reading preview and explicit overrides.
Use --learning for Beta.12 partial spelling corrections and all earlier checks.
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
    versions.add_argument("--context", action="store_true")
    versions.add_argument("--confidence", action="store_true")
    versions.add_argument("--continuous", action="store_true")
    versions.add_argument("--paths", action="store_true")
    versions.add_argument("--learning", action="store_true")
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
    paths = args.paths or args.learning
    continuous = args.continuous or paths
    context = args.context or args.confidence or continuous
    rerank = args.rerank or context
    if args.supplement or rerank:
        schema = (run / "user/build/nine_key_probe.schema.yaml").read_text(encoding="utf-8-sig")
        for name in (("nine_key_more", "nine_key_context") if context else ("nine_key_more",)):
            section = re.search(rf"(?m)^{name}:\n((?:  [^\n]+(?:\n|$))+)", schema)
            if not section or re.findall(r"(?m)^  enable_user_dict: (.+)$", section[1]) != ["false"]:
                parser.error(f"Expected a read-only {name} in the compiled schema")
    work.mkdir(parents=True)

    def invoke(folder, action):
        print(f"{folder.name}: {action}", flush=True)
        with (folder / "rime.log").open("ab") as log:
            subprocess.run([exe, run, action], cwd=folder, check=True, stderr=log, timeout=90)

    if args.learning:
        for variant in ("initial", "partial"):
            folder = work / variant
            (folder / "profile").mkdir(parents=True)
            for action in ("train", "select", "explicit"):
                invoke(folder, action)
            for action in ("reject", "private", "interrupt"):
                invoke(folder, variant + "_" + action)
                invoke(folder, "explicit")
            # One accidental re-selection must not undo the correction.
            invoke(folder, variant + "_train")
            for action in ("corrected", "select", "corrected", "select", "explicit"):
                invoke(folder, action)

    if paths:
        for action, followup in (("cold", "cold"), ("train", "learned"), ("correct", "corrected"),
                                 ("fixed", None)):
            folder = work / ("paths_" + action)
            (folder / "profile").mkdir(parents=True)
            if action == "fixed":
                (folder / "profile/nine_key_phrases.txt").write_text(
                    "固定短语\t2439264535426482\t1\n", encoding="utf-8")
            invoke(folder, "paths_" + action)
            if followup:
                invoke(folder, "paths_" + followup)

    if continuous:
        tail = work / "terminal"
        (tail / "profile").mkdir(parents=True)
        invoke(tail, "terminal_train")
        invoke(tail, "terminal_restart")
        fixed = work / "terminal_custom"
        (fixed / "profile").mkdir(parents=True)
        (fixed / "profile/nine_key_phrases.txt").write_text(
            "固定短语\t326982623744582645\t1\n", encoding="utf-8")
        invoke(fixed, "terminal_custom")

    if context:
        inferred = work / "context_inferred"
        (inferred / "profile").mkdir(parents=True)
        invoke(inferred, "context_infer")
        invoke(inferred, "context_guard")
        actions = ["reject", "private", "interrupt", "train", "correct", "retry",
                   "custom", "limit", "pages", "reset", "long"]
        if args.confidence or continuous:
            actions.append("confidence")
        for action in actions:
            folder = work / ("context_" + action)
            profile = folder / "profile"
            profile.mkdir(parents=True)
            if action == "custom":
                (profile / "nine_key_phrases.txt").write_text("固定短语\t74944\t1\n", encoding="utf-8")
            invoke(folder, folder.name)
            if action not in ("custom", "limit", "pages"):
                result = {"train": "learned", "correct": "corrected", "retry": "corrected"}.get(action, "cold")
                invoke(folder, "context_" + result)
            if (profile / "nine_key_context.userdb").exists():
                raise RuntimeError("The context translator created a user database")

    for action in ("reject", "private", "interrupt", "train"):
        if rerank:
            ranked = work / ("rerank_" + action)
            (ranked / "profile").mkdir(parents=True)
            invoke(ranked, ranked.name)
            invoke(ranked, "rerank_learned" if action == "train" else "rerank_cold")
            if action == "train":
                corrected = work / "rerank_correct"
                (corrected / "profile").mkdir(parents=True)
                invoke(corrected, corrected.name)
                invoke(corrected, "rerank_corrected")
        if args.supplement or rerank:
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
