"""Diagnostic only. No Rime profile, menu changes or dictionary writes.

Measure candidate coverage if every 3–6 Han word in Wanxiang jichu
competes by frequency. Both initial and mixed spellings share one index.
The lookup only retains requested numeric buckets, never target strings.
Also compare the packaged specialist index. These are not IME hit rates.
"""
import argparse
from collections import defaultdict
import hashlib
from pathlib import Path
import re
import runpy
import statistics


paired = runpy.run_path(str(Path(__file__).with_name("run-paired.py")))


def spellings(parts):
    initials = "".join(p[0] for p in parts)
    yield initials
    for i in range(1, len(parts)):
        yield "".join(parts[:i]) + initials[i:]
        yield initials[:i] + "".join(parts[i:])


def general(path, codes):
    han = re.compile(r"[\u3400-\u4dbf\u4e00-\u9fff]{3,6}")
    spelling = re.compile("[a-z]+( [a-z]+)*")
    hits = defaultdict(dict)
    with path.open(encoding="utf-8-sig") as f:
        for row in f:
            fields = row.rstrip("\r\n").split("\t")
            if len(fields) != 3 or not han.fullmatch(fields[0]) or not spelling.fullmatch(fields[1]):
                continue
            word, pinyin, weight = fields
            parts = pinyin.translate(paired["T9"]).split()
            if len(parts) != len(word):
                continue
            length = sum(map(len, parts))
            for code in spellings(parts):
                if code in codes and len(code) < length:
                    hits[code][word] = max(hits[code].get(word, 0), int(weight))
    return {code: sorted(words, key=lambda w: (-words[w], w)) for code, words in hits.items()}


def specialist(path, codes):
    hits = {}
    with path.open(encoding="utf-8") as f:
        next(f)
        for row in f:
            if row.startswith("~"):
                break  # Only the numeric buckets contain spellings.
            for entry in row.strip().split("\t"):
                code, words = entry.split("=")
                if code in codes:
                    hits[code] = [token[1:].split(":")[0] for token in words.split()]
    return hits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("corpus", type=Path)
    parser.add_argument("dictionary", type=Path)
    parser.add_argument("terms", type=Path)
    args = parser.parse_args()
    text = args.corpus.read_text(encoding="utf-8-sig")
    print("sha256", hashlib.sha256(text.encode()).hexdigest())
    samples = [q for q in paired["queries"](text) if q.mode != "full"]
    codes = {q.code for q in samples}
    base = specialist(args.terms, codes)
    all_words = general(args.dictionary, codes)
    # Keep the specialist ranking intact, then fill gaps. Do not promote
    # words based on their presence in the evaluation corpus.
    union = {d: list(dict.fromkeys(base.get(d, []) + all_words.get(d, []))) for d in codes}
    print("index group mode n rank1 rank8 rank16 rank64 present median_bucket")
    for name, index in (("terms", base), ("general", all_words), ("union", union)):
        groups = defaultdict(list)
        for q in samples:
            words = index.get(q.code, [])
            rank = words.index(q.target) + 1 if q.target in words else 0
            groups[q.group, q.mode].append((rank, len(words)))
        for (group, mode), rows in groups.items():
            ranks, sizes = zip(*rows)
            print(name, group, mode, len(rows),
                  *(sum(0 < r <= k for r in ranks) for k in (1, 8, 16, 64)),
                  sum(r > 0 for r in ranks), statistics.median(sizes))


if __name__ == "__main__":
    main()
