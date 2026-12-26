"""Validate a frozen cohort against the character readings and other public test files."""
import argparse
import hashlib
import re
from collections import Counter, defaultdict
from pathlib import Path

PLAN = {
    "daily": {n: 24 for n in range(3, 7)},
    "tech": {n: 15 for n in range(3, 7)},
    "sentence": {n: 3 for n in range(8, 16)},
}
HAN = re.compile(r"[\u3400-\u4dbf\u4e00-\u9fff]+")
PIN = re.compile(r"[a-z]+(?: [a-z]+)*")
BASE = Path(__file__).resolve().parent
EXPECTED = {
    "beta4": "ceb26ed1f984358e910ab60849e32a7488bdb043b9877dd366f205eb81792a59",
    "beta5": "0534d31b468f51280ce711ff22ae3367552e8620d48ca7c71356bf6bb7e39ae7",
    "beta6": "24514d8e70907791bbe5bf02712fdd518f53264f4b64046187b07e734d28f2e5",
    "replica": "9045d13c58892e8db51c63f7562ebd296930d8a494e7fa1a9361915f1806290b",
}


def historical_keys(quality, current):
    # Read possible target fields only. Do not query any scores.
    old_words, old_codes = set(), set()
    files = [p for p in quality.rglob("*.tsv") if p.resolve() != current.resolve()]
    if not files:
        raise ValueError("No historical TSVs")
    for p in files:
        for row in p.read_text(encoding="utf-8-sig").splitlines():
            if row.lstrip().startswith("#"):
                continue
            for cell in row.split("\t"):
                value = cell.strip()
                if HAN.fullmatch(value):
                    old_words.add(value)
                elif re.fullmatch("[A-Za-züÜvV ']+", value):
                    old_codes.add(value.lower().replace("ü", "v").replace("'", "").replace(" ", ""))
    return old_words, old_codes, len(files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", type=Path, help="NineKeyTsf checkout with prepared zi.dict.yaml")
    parser.add_argument("--cohort", choices=EXPECTED, default="beta4")
    args = parser.parse_args()
    corpus = BASE.parent / args.cohort / "holdout.tsv"
    if args.cohort == "replica":
        corpus = BASE.parent / "beta6" / "replica.tsv"
    raw = corpus.read_bytes()
    if not raw.endswith(b"\n") or b"\r" in raw or raw.startswith(b"\xef\xbb\xbf"):
        raise ValueError("Expected UTF-8 without BOM, LF including final newline")
    dictionary = args.repo / "deps/wanxiang/clean_dicts/zi.dict.yaml"
    allowed = defaultdict(set)
    for line in dictionary.read_text(encoding="utf-8-sig").splitlines():
        cells = line.split("\t")
        if len(cells) >= 2 and len(cells[0]) == 1:
            allowed[cells[0]].add(cells[1])
    prior, old_codes, files = historical_keys(args.repo / "quality", corpus)
    counts = {group: Counter() for group in PLAN}
    seen, codes = set(), set()
    problems = []
    total = 0
    for number, line in enumerate(raw.decode("utf-8").splitlines(), 1):
        group, reading, target = line.split("\t")
        parts = reading.split(" ")
        key = "".join(parts)
        if group not in counts or not HAN.fullmatch(target) or not PIN.fullmatch(reading):
            problems.append((number, target, "format"))
            continue
        counts[group][len(target)] += 1
        if len(parts) != len(target):
            problems.append((number, target, "syllable count"))
        for ch, part in zip(target, parts):
            total += 1
            if part not in allowed[ch]:
                problems.append((number, target, ch, part, "reading not listed"))
        if target in prior or key in old_codes:
            problems.append((number, target, "overlap with history"))
        if target in seen or key in codes:
            problems.append((number, target, "duplicate in new set"))
        seen.add(target)
        codes.add(key)
    print(f"Historical files: {files}")
    print("New set:", counts, len(seen), len(codes), total)
    if counts != PLAN:
        problems.append("quota mismatch")
    if problems:
        for item in problems:
            print(item)
        raise SystemExit(1)
    digest = hashlib.sha256(raw).hexdigest()
    print("SHA256", digest)
    if digest != EXPECTED[args.cohort]:
        raise ValueError("Cohort bytes changed after freeze")
    print("PASS")


if __name__ == "__main__":
    main()
