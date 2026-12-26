"""Check TSV shape, target disjointness and readings without invoking the IME."""
from collections import Counter, defaultdict
from hashlib import sha256
from itertools import product
from pathlib import Path
import re

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
SOURCE = HERE / "holdout.tsv"


def rows(path):
    return [line.split("\t") for line in path.read_text(encoding="utf-8-sig").splitlines()
            if line and not line.startswith("#")]


def main():
    files = [HERE / x for x in ("corpus.tsv", "personal.tsv")]
    seen = {row[2] for path in files for row in rows(path)}
    readings = defaultdict(set)
    for name in ("zi", "duoyin", "jichu"):
        with (PROJECT / "deps" / "wanxiang" / "clean_dicts" /
              (name + ".dict.yaml")).open(encoding="utf-8-sig") as table:
            for line in table:
                fields = line.rstrip("\r\n").split("\t")
                if len(fields) >= 2 and len(fields[0]) == 1:
                    readings[fields[0]].add(fields[1])
    samples = rows(SOURCE)
    groups = Counter(row[0] for row in samples)
    errors = []
    for i, row in enumerate(samples, 1):
        if len(row) not in (3, 4):
            errors.append((i, "column count"))
            continue
        group, spelling, target, *keys = row
        syllables = spelling.split()
        if target in seen:
            errors.append((i, "duplicate target"))
        seen.add(target)
        if len(syllables) != len(target) or not re.fullmatch("[a-z]+( [a-z]+)*", spelling):
            errors.append((i, "spelling format or length"))
        for ch, sound in zip(target, syllables):
            if sound not in readings[ch]:
                errors.append((i, ch, sound))
        initials = "".join(s[0] for s in syllables)
        if group == "技术简拼":
            if keys != [initials]:
                errors.append((i, "initials"))
        elif group == "技术混拼":
            valid = {"".join(seq) for seq in product(*[(s, s[0]) for s in syllables])}
            valid -= {initials, "".join(syllables)}
            if len(keys) != 1 or keys[0] not in valid:
                errors.append((i, "mixed spelling"))
        elif keys:
            errors.append((i, "unexpected keys"))
    expected = {"聊天短语", "日常句子", "技术讨论", "长句", "编程术语", "技术简拼", "技术混拼"}
    if set(groups) != expected or set(groups.values()) != {18}:
        errors.append("unexpected group sizes")
    digest = sha256(SOURCE.read_text(encoding="utf-8-sig").encode("utf-8")).hexdigest()
    if digest != "9e0f902f5739f08efeefa96824d28f2f64ea17bbaaf3273231438aa8f17c9ab0":
        errors.append("frozen corpus changed")
    print(digest, len(samples), groups, errors)
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
