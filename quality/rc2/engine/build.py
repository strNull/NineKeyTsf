"""Offline lab only. Build matched x64 DLLs in a fresh folder. Never install or register them."""
import argparse
import hashlib
import os
import shutil
import subprocess
import tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
BOOST = "5c1d40cb8e19adbf740a4ec2da35b3e58f3f5804b1dce44deb53df72193cbc6c"
DEPS = "07723ebc2936dc0e711ed82551c3590348ebcd70cdf80ac76f3e747b5ddb09cc"
INDEX = "73bf956bc395f393d67e911f866bdb476d316f87c3e0620717ab4355f7e5ef59"
GUARD = {
    "db_impl.cc": "4c6e6b156d9087d50732aaf70df4b8c5c58f961f6c47788eacc3e4aa9abedc71",
    "log_reader.cc": "0929381d872c938f8197ceaf1afb219f9026699c65f1baaf7bdb6c9166df3c42",
    "log_reader.h": "e5e152df0810268fd3e0961424538b723f2071c65973a0bf910ac6bfe76baa08",
    "version_set.h": "4978d81d9b6fee3353eb2f4163365724029a29993f3a165d28bada6c93ee176b",
    "version_set.cc": "ea44df10575cf07a5e549ae12a71a3c3a5f2a8b00590acf68db7dace1a723508",
}


def verify_source(path, checksum):
    if hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n")).hexdigest() != checksum:
        raise ValueError(f"Patch missing or unexpected source: {path.name}")


def require(path, checksum):
    with path.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != checksum:
            raise ValueError(f"Checksum mismatch: {path.name}")
    return path


def extract_boost(archive, work):
    # Windows Server's system tar stalled on a selective .tar.bz2 extract.
    # Only regular, verified headers are needed, in one sequential pass.
    print("RC_BUILD extracting Boost headers", flush=True)
    with tarfile.open(archive, "r|bz2") as source:
        for entry in source:
            if entry.isfile() and entry.name.startswith("boost_1_92_0/boost/"):
                source.extract(entry, path=work, filter="data")
    if not (work / "boost_1_92_0/boost/version.hpp").is_file():
        raise RuntimeError("Missing Boost headers")


def build(cache, work, jobs):
    archives = {}
    for source in (HERE / "sources.tsv").read_text(encoding="utf8").splitlines():
        dest, _, rev, digest = source.split("\t")
        archives[dest] = require(cache / (rev + ".tar.gz"), digest)
    boost = require(cache / "boost_1_92_0.tar.bz2", BOOST)
    deps = require(cache / "deps.7z", DEPS)
    work.mkdir()
    (work / "tmp").mkdir()
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("GIT_")}
    env.update(CC="cl", CXX="cl", CL="/utf-8", TEMP=str(work / "tmp"),
               TMP=str(work / "tmp"), BOOST_ROOT=str(work / "boost_1_92_0"),
               GIT_CEILING_DIRECTORIES=str(work))

    def run(*cmd, cwd=work, timeout=240):
        print("RC_BUILD", *cmd[:4], flush=True)
        subprocess.run(cmd, check=True, cwd=cwd, env=env, stdin=subprocess.DEVNULL, timeout=timeout)

    tar = Path(os.environ["SystemRoot"]) / "System32/tar.exe"
    for dest, archive in archives.items():
        (work / dest).mkdir(exist_ok=True)
        run(tar, "-xf", archive, "-C", dest, "--strip-components=1")
    extract_boost(boost, work)
    (work / "deps").mkdir()
    run("cmake", "-E", "tar", "xf", deps, cwd=work / "deps")

    def compile_target(source, *options, target=None):
        out = source + "-build"
        run("cmake", "-S", source, "-B", out, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded",
            "-DBUILD_SHARED_LIBS=" + ("ON" if target == "rime" else "OFF"), *options)
        run("cmake", "--build", out, "--parallel", str(jobs),
            *(["--target", target] if target else []), timeout=1200 if target == "rime" else 480)

    def leveldb(source):
        compile_target(source, "-DLEVELDB_BUILD_TESTS=OFF", "-DLEVELDB_BUILD_BENCHMARKS=OFF",
                       "-DLEVELDB_INSTALL=OFF", target="leveldb")

    def engine(name, db="leveldb"):
        linked = (work / (db + "-build/leveldb.lib")).as_posix()
        compile_target("engine", "-DBUILD_STATIC=ON", "-DBUILD_TEST=OFF", "-DENABLE_LOGGING=ON",
                       f"-DCMAKE_PREFIX_PATH:PATH={work / 'deps'}", f"-DCMAKE_INSTALL_PREFIX:PATH={work / 'dist'}",
                       f"-DBOOST_ROOT:PATH={env['BOOST_ROOT']}", "-DBoost_NO_SYSTEM_PATHS=ON",
                       f"-DMarisa_LIBRARY:FILEPATH={work / 'marisa-trie-build/marisa.lib'}",
                       f"-DYamlCpp_LIBRARY:FILEPATH={work / 'yaml-cpp-build/yaml-cpp.lib'}",
                       f"-DLevelDb_LIBRARY:FILEPATH={linked}", target="rime")
        config = (work / "engine-build/CMakeCache.txt").read_text(encoding="utf8").splitlines()
        if f"LevelDb_LIBRARY:FILEPATH={linked}" not in config:
            raise RuntimeError("Unexpected LevelDB library")
        folder = work / name
        folder.mkdir()
        shutil.copyfile(work / "engine-build/bin/rime.dll", folder / "rime.dll")
        with (folder / "rime.dll").open("rb") as f:
            print(name, hashlib.file_digest(f, "sha256").hexdigest(), flush=True)

    compile_target("marisa-trie", "-DCMAKE_POSITION_INDEPENDENT_CODE=ON", "-DBUILD_TESTING=OFF",
                   "-DENABLE_TOOLS=OFF")
    compile_target("yaml-cpp", "-DMSVC_SHARED_RT=OFF", "-DYAML_MSVC_SHARED_RT=OFF",
                   "-DYAML_CPP_BUILD_CONTRIB=OFF", "-DYAML_CPP_BUILD_TESTS=OFF",
                   "-DYAML_CPP_BUILD_TOOLS=OFF", "-DYAML_CPP_FORMAT_SOURCE=OFF")
    leveldb("leveldb")
    engine("base")
    run("git", "apply", "--no-index", HERE / "index.patch", cwd=work / "engine")
    verify_source(work / "engine/src/rime/dict/table.cc", INDEX)
    engine("index")
    run("git", "apply", "--no-index", HERE / "exit.patch", cwd=work / "engine")
    verify_source(work / "engine/src/rime/service.cc",
                  "9363511381f06f38c7ae44f89fbef95e2c8f2d0650f1922f93ffece4095b3478")

    # Never enable reuse against stock LevelDB. Compile the recovery guard
    # first and require that the linked library really comes from this build.
    shutil.copytree(work / "leveldb", work / "guard")
    run("git", "apply", "--no-index", HERE.parent / "dbcheck/leveldb-replay-guard.patch", cwd=work / "guard")
    run("git", "apply", "--no-index", HERE / "empty.patch", cwd=work / "guard")
    for file, digest in GUARD.items():
        verify_source(work / "guard/db" / file, digest)
    leveldb("guard")
    probe = work / "dbcheck.exe"
    run("cl", "/nologo", "/W4", "/WX", "/O2", "/MT", "/EHsc", "/std:c++17", "/DNDEBUG",
        "/Iguard/include", HERE.parent / "dbcheck/dbcheck.cpp", "guard-build/leveldb.lib")
    run(probe)
    run(probe, "--empty-edges")
    run(probe, "--block")
    source = work / "engine/src/rime/dict/level_db.cc"
    text = source.read_text(encoding="utf8")
    anchor = "    options.write_buffer_size = 2 << 20;"
    if text.count(anchor) != 1:
        raise RuntimeError("Unexpected LevelDB wrapper")
    source.write_text(text.replace(anchor, anchor + "\n    options.reuse_logs = true;"),
                      encoding="utf8", newline="\n")
    engine("candidate", "guard")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cache", type=lambda p: Path(p).resolve())
    parser.add_argument("work", type=lambda p: Path(p).resolve())
    parser.add_argument("--jobs", type=int, choices=range(1, 17), default=2)
    args = parser.parse_args()
    if os.environ.get("VSCMD_ARG_TGT_ARCH") != "x64" or not shutil.which("cl"):
        parser.error("Run in an x64 MSVC developer shell")
    if args.work.exists() or args.work.is_relative_to(args.cache) or args.work.is_relative_to(HERE.parents[2]):
        parser.error("Choose a new directory outside the cache and source repository")
    build(**vars(args))
