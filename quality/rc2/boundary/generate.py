"""Build or verify the frozen RC boundary corpus, without invoking an engine."""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import runpy


HERE = Path(__file__).resolve().parent
queries = runpy.run_path(str(HERE.parents[1] / "run-paired.py"))["queries"]
COUNTS = {
    "mixed44": 40, "mixed_ambiguous44": 8, "mixed_short44": 6, "mixed_other": 6,
    "full_chi": 15, "full_shi": 15, "full_zhi": 15, "full_other": 15,
}


def check_boundary(name, code, pinyin):
    if name.endswith("_other"):
        return len(code) >= 10 and not code.endswith("44")
    if not code.endswith("44"):
        return False
    if name.startswith("full_"):
        return len(code) >= 10 and pinyin.split()[-1] == name[5:]
    if pinyin.split()[-1][0] not in "gh":
        return False
    if name == "mixed_short44":
        return len(code) < 10
    return len(code) >= 10 and code[-3] in ("34568" if name == "mixed44" else "279")


def build():
    source = (HERE / "samples.txt").read_text(encoding="utf-8")
    corpus, labels = [], {}
    stratum = None
    for line in source.splitlines():
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]") and line[1:-1] in COUNTS:
            stratum = line[1:-1]
            continue
        group, target, pinyin = line.split(" ", 2)
        if not stratum or stratum.startswith("full_") != (group == "sentence"):
            raise ValueError(line)
        corpus.append(f"{group}\t{pinyin}\t{target}\n")
        labels[target] = stratum, pinyin

    # Delegate expansion to the same parser as the paired replay.
    data = "".join(corpus)
    expanded = list(queries(data))
    cases = ["case_id\tstratum\tgroup\tmode\ttarget\tcode\tpinyin\n"]
    counts = Counter()
    for q in expanded:
        name, pinyin = labels[q.target]
        if q.mode != ("full" if name.startswith("full_") else "mixed"):
            continue
        if not check_boundary(name, q.code, pinyin):
            raise ValueError(f"{name}: {q.target} {q.code}")
        counts[name] += 1
        cases.append(f"B{len(cases):03}\t{name}\t{q.group}\t{q.mode}\t{q.target}\t{q.code}\t{pinyin}\n")
    if counts != COUNTS or len(expanded) != 240:
        raise ValueError(f"Unexpected coverage: {counts}, {len(expanded)} queries")
    files = {"samples.txt": source, "corpus.tsv": data, "cases.tsv": "".join(cases)}
    files["SHA256SUMS"] = "".join(
        f"{hashlib.sha256(text.encode('utf-8')).hexdigest()}  {name}\n"
        for name, text in files.items())
    return files


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="Regenerate the two TSVs and manifest")
    args = parser.parse_args()
    for filename, content in build().items():
        path = HERE / filename
        expected = content.encode("utf-8")
        if args.write and filename != "samples.txt":
            path.write_bytes(expected)
        if path.read_bytes() != expected:
            raise SystemExit(f"Frozen file differs: {filename}")
    print("Verified 120 labelled targets, 240 paired queries and SHA-256 digests.")
