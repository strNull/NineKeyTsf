"""Prepare a test-only differential table.cc. Never use this for shipping.

Usage: python compare-table.py ORIGINAL.cc PATCHED.cc NEW-COPY.cc
Build a disposable librime 1.19.0 DLL with NEW-COPY.cc in place of table.cc.
An abort during table lookup is a failure. Every MATCH line is a lower
bound on the compared calls, result groups and ordered accessors per thread.
"""
import hashlib
import sys
from pathlib import Path


def differential(before, after):
    digest = hashlib.sha256(before.encode("utf8")).hexdigest()
    if digest != "bfb52620572a924a2e4bbe3ca14f62dd7eb235c684be0dfa08130ef4fb3feb7d":
        raise ValueError("Expected the unmodified 1.19.0 table.cc with LF endings")
    head = "bool Table::Query("
    tail = "string Table::GetEntryText("
    original = before[before.index(head):before.index(tail)]
    candidate = after[after.index(head):after.index(tail)]
    if original == candidate:
        raise ValueError("The candidate and original query are the same")
    alternate = candidate.replace(head, "static bool AlternativeQuery(table::Index* index_, ", 1)
    check = r'''  TableQueryResult check;
  if (AlternativeQuery(index_, syll_graph, start_pos, &check) != !result->empty() ||
      check.size() != result->size()) {
    fprintf(stderr,"Mismatch outer shape\n");
    std::abort();
  }
  static thread_local size_t probes, vectors, items;
  for (const auto& group : *result) {
    auto other = check.find(group.first);
    if (other == check.end() || other->second.size() != group.second.size()) {
      fprintf(stderr,"Mismatch group shape %d\n", group.first);
      std::abort();
    }
    ++vectors;
    for (size_t i = 0; i < group.second.size(); ++i) {
      auto &a = group.second[i];
      auto &b = other->second[i];
      const double x[] = {a.credibility(),a.quality_len()};
      const double y[] = {b.credibility(),b.quality_len()};
      if (!(a.index_code() == b.index_code()) || a.entry() != b.entry() ||
          a.extra_code() != b.extra_code() || a.remaining() != b.remaining() ||
          a.exhausted() != b.exhausted() || memcmp(x,y,sizeof(x)) != 0) {
        fprintf(stderr,"Mismatch group %d index %zu\n", group.first, i);
        std::abort();
      }
      ++items;
    }
  }
  if (++probes % 128 == 1)
    fprintf(stderr,"MATCH\t%zu\t%zu\t%zu\n", probes,vectors,items);
'''
    ret = "  return !result->empty();"
    if original.count(ret) != 1:
        raise ValueError("Unknown query return location")
    return before.replace(original, alternate + original.replace(ret, check + ret))


if __name__ == "__main__":
    orig, patched, dest = map(Path, sys.argv[1:])
    source = differential(orig.read_text(encoding="utf8"), patched.read_text(encoding="utf8"))
    with dest.open("x", encoding="utf8", newline="\n") as f:
        f.write(source)
