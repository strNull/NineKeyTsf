"""Partition cold full inputs by exact public headword coverage and verify both replays."""
import argparse
import csv
import hashlib
import sys
from collections import defaultdict
from pathlib import Path


def rows(folder, part, corpus):
    if (folder / part / "corpus.sha256").read_text().strip() != hashlib.sha256(corpus.read_bytes()).hexdigest():
        raise ValueError("Unexpected corpus")
    with (folder / part / "details.tsv").open(encoding="utf-8") as f:
        return [r for r in csv.DictReader(f, delimiter="\t") if r["mode"] == "full"
                and r["action"] == "measure" and r.get("passes", "0") == "0"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("run", "baseline", "current"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    results = {}
    for part, name in (("paired", "holdout"), ("replica", "replica")):
        corpus = Path(__file__).with_name(name + ".tsv")
        expected = [line.split("\t") for line in corpus.read_text(encoding="utf-8").splitlines()]
        columns = [rows(folder, part + suffix, corpus) for folder in (args.baseline, args.current)
                   for suffix in ("", "-pad")]
        for (group, _, target), a, pa, b, pb in zip(expected, *columns, strict=True):
            if target in results or any((r["group"], r["target"], r["code"]) !=
                                        (group, target, a["code"]) for r in (a, pa, b, pb)):
                raise ValueError("Sample mismatch")
            for query, replay in ((a, pa), (b, pb)):
                rank = int(query["rank"])
                if (query["typed"] != "1" or (query["confirmed"] == "1") != (rank == 1)
                        or replay["error"] != "0" or int(replay["rank"]) != (rank if rank <= 8 else 0)
                        or (replay["accepted"] == "1") != (0 < rank <= 8)):
                    raise ValueError(f"Inconsistent replay for {target}")
            results[target] = int(a["rank"]), int(b["rank"])

    # Compare whole, unconverted surface forms only. Do not infer dictionary
    # membership from rank or training success.
    public = set()
    for table in ("zi", "jichu", "duoyin", "diming", "mingren", "yiren"):
        with (args.run / "shared/wx_dicts" / (table + ".dict.yaml")).open(encoding="utf-8-sig") as f:
            for line in f:
                word = line.partition("\t")[0]
                if word in results:
                    public.add(word)
    with (args.run / "shared/nine_key_terms.tsv").open(encoding="utf-8") as f:
        next(f)
        for line in f:
            if line.startswith("~"):
                break
            for item in line.strip().split("\t"):
                for token in item.split("=")[1].split():
                    word = token[1:].partition(":")[0]
                    if word in results:
                        public.add(word)
    groups = defaultdict(list)
    for word, pair in results.items():
        groups["listed" if word in public else "unlisted"].append(pair)
    out = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    out.writerow("headword n a_top1 b_top1 gains losses a_top8 b_top8 a_top64 b_top64".split())
    for key, pairs in sorted(groups.items()):
        out.writerow([key, len(pairs), sum(a == 1 for a, b in pairs), sum(b == 1 for a, b in pairs),
                      sum(a != 1 and b == 1 for a, b in pairs), sum(a == 1 and b != 1 for a, b in pairs),
                      *(sum(0 < pair[i] <= k for pair in pairs) for k in (8, 64) for i in (0, 1))])


if __name__ == "__main__":
    main()
