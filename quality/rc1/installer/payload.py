"""Check ONLY a disposable public runtime. Never execute an installer or register a TIP.

python -X utf8 quality/rc1/installer/payload.py PATH_TO_RUN NEW_DIRECTORY [--stable-dll PATH]
Use a trusted build of TipSetupActions.exe. The optional DLL must be a local stable build.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import time

HELPER = "TipSetupActions.exe"
TIP = "NineKeyTip-ui.dll"
SETUP = Path(__file__).resolve().parents[3] / "installer/setup_actions.cpp"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main(run, work, stable):
    if os.name != "nt" or not __debug__:
        raise RuntimeError("Use normal Python on Windows")
    for path in (run, work, stable):
        if path is None:
            continue
        if not re.match(r"^[a-zA-Z]:\\", str(path)):
            raise ValueError("Use local paths")
        for folder in ("LOCALAPPDATA", "ProgramFiles", "ProgramW6432", "ProgramFiles(x86)"):
            if folder in os.environ and path.is_relative_to(Path(os.environ[folder]).resolve()):
                raise ValueError("Use isolated build folders")
    if work == run or work in run.parents or run in work.parents or len(str(work)) > 140:
        raise ValueError("Use a new short directory separate from the public build")

    # Only take the files explicitly checked in the production helper.
    resources = set()
    for raw in re.findall(r'L"(shared\\\\[^"]+|user\\\\build\\\\[^"]+|rime\.dll)"',
                          SETUP.read_text(encoding="utf-8-sig")):
        path = Path(raw.replace("\\\\", "\\"))
        if ".." in path.parts or path.is_absolute():
            raise ValueError(raw)
        resources.add(path)
    assert len(resources) == 21
    work.mkdir()
    for rel in resources | {Path(HELPER), Path(TIP)}:
        src, dst = run / rel, work / rel
        assert src.is_file() and src.resolve().is_relative_to(run)
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
        assert digest(src) == digest(dst)

    def check(label, expected):
        start = time.perf_counter()
        status = subprocess.run([work / HELPER, "/check"], cwd=work, timeout=45,
                                creationflags=subprocess.CREATE_NO_WINDOW).returncode
        print(f"{label}\t{status}\t{time.perf_counter() - start:.3f}s", flush=True)
        assert status == expected, f"{label} expected {expected}, got {status}"

    check("intact", 0)
    for rel in (Path("shared/wanxiang-lts-zh-hans.gram"), Path("shared/wx_dicts/zi.dict.yaml")):
        with (work / rel).open("r+b") as stream:
            byte = stream.read(1)[0]
            stream.seek(0)
            stream.write(bytes([byte ^ 1]))
        check("changed-byte " + rel.name, 1)
        with (work / rel).open("r+b") as stream:
            stream.write(bytes([byte]))
    for rel in ("shared/lua/nine_key.lua", "user/build/nine_key_probe.prism.bin",
                "shared/wanxiang-lts-zh-hans.gram", TIP):
        path = work / rel
        saved = path.rename(path.with_suffix(".held"))
        check("missing " + rel, 1)
        saved.rename(path)
    for rel in ("shared/nine_key_terms.tsv", "user/build/luna_pinyin.table.bin"):
        path = work / rel
        with path.open("wb"):
            pass
        check("empty " + rel, 1)
        shutil.copyfile(run / rel, path)
    if stable:
        shutil.copyfile(stable, work / TIP)
        check("different COM class", 1)
        shutil.copyfile(run / TIP, work / TIP)
    check("restored", 0)
    assert not list(work.rglob("*.userdb"))
    assert not list(work.rglob("efficiency-v1.bin"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("run", "work", "--stable-dll"):
        parser.add_argument(name, type=lambda value: Path(value).resolve())
    args = parser.parse_args()
    main(args.run, args.work, args.stable_dll)
