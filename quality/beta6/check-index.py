"""Validate public context offsets and the complete legacy spelling index."""
import argparse
import re
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("legacy", type=Path, help="Beta.5 shared/nine_key_terms.tsv")
    parser.add_argument("current", type=Path, help="Beta.6 or newer shared/nine_key_terms.tsv")
    parser.add_argument("--segments", action="store_true", help="require Beta.10 term membership")
    args = parser.parse_args()
    old = args.legacy.read_bytes()
    header, data = args.current.read_bytes().split(b"\n", 1)
    numeric, separator, contexts = header.partition(b"\t~")
    if not separator or not old.startswith(numeric + b"\n") or not data.startswith(old.split(b"\n", 1)[1]):
        raise ValueError("Missing contexts or changed spelling data")
    offset = len(old) - len(numeric) - 1
    han = re.compile(r"[\u3400-\u4dbf\u4e00-\u9fff]+")
    contexts, marker, segment_pos = contexts.partition(b"\t@=")
    if args.segments and not marker:
        raise ValueError("Missing segment index")
    previous, groups, total = "", 0, 0
    for column in (b"~" + contexts).split(b"\t"):
        head, pos = column.decode("utf-8").split("=")
        if not (len(head) == 2 and head.startswith("~") and han.fullmatch(head[1])
                and head > previous and int(pos) == offset):
            raise ValueError(f"Invalid header at {head}")
        stop = data.index(b"\n", offset)
        if not 13 <= stop - offset <= 1024 * 1024:
            raise ValueError(f"Unsupported bucket length at {head}")
        row = data[offset:stop].decode("utf-8")
        if not row.startswith(head + "= ") or not row.endswith(" "):
            raise ValueError(f"Invalid delimiters at {head}")
        tails = row[4:-1].split(" ")
        if tails != sorted(set(tails)) or any(len(t) != 2 or not han.fullmatch(t) for t in tails):
            raise ValueError(f"Invalid contexts at {head}")
        previous, offset = head, stop + 1
        groups += 1
        total += len(tails)
    if marker:
        row = data[offset:]
        if int(segment_pos) != offset or not row.startswith(b"@= ") or not row.endswith(b" \n"):
            raise ValueError("Invalid segment offset or delimiters")
        words = row[3:-2].decode("utf-8").split(" ")
        if words != sorted(set(words)) or any(not 2 <= len(w) <= 6 or not han.fullmatch(w) for w in words):
            raise ValueError("Invalid technical segments")
        print(f"{len(words)} distinct technical segments.")
        offset += len(row)
    if offset != len(data):
        raise ValueError("Trailing data")
    print(f"Legacy spelling bytes identical. {groups} rows, {total} distinct triples.")


if __name__ == "__main__":
    main()
