// Console worker for run-paired.py. Build this same file against each engine.
#include "rime_engine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;

// Time a default confirmation separately from decoding the digits.
// A missing target is not written or learned. The driver checks that
// both versions commit the same sequence, including after training.
bool TimeConfirmation(RimeEngine& engine, const std::wstring& code,
                      const std::wstring& target, bool learn) {
    engine.Clear();
    Candidates page;
    for (const auto key : code) {
        if (!engine.Key(key)) return false;
        engine.LoadCandidates(page);
        if (!page.items.empty() || !page.initialLetters.empty()) engine.LoadReadings(false);
    }
    if (page.codeCount != code.size() || page.highlighted || page.page) return false;
    if (page.items.empty() || page.items.front() != target) {
        puts("0\t0\t0");
        return true;
    }
    size_t writes = 0;
    Clock::time_point offered;
    const auto begin = Clock::now();
    const bool committed = engine.Confirm(0, learn, [&](const std::wstring& text) {
        offered = Clock::now();
        return ++writes == 1 && text == target;
    });
    const auto end = Clock::now();
    engine.LoadCandidates(page);
    if (!committed || writes != 1 || page.codeCount || !page.preedit.empty() || !page.items.empty())
        return false;
    printf("1\t%lld\t%lld\n", std::chrono::duration_cast<std::chrono::microseconds>(offered - begin).count(),
           std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count());
    return true;
}

// Measure the foreground work that accompanies each physical digit. Keep
// output outside the timed region. The standard rank probe stays unchanged.
bool TimeKeys(RimeEngine& engine, const std::wstring& code, bool stages) {
    engine.Clear();
    std::vector<long long> times;
    times.reserve(code.size() * (stages ? 3 : 1));
    Candidates page;
    size_t count = 0;
    const auto micros = [](Clock::time_point from, Clock::time_point to) {
        return std::chrono::duration_cast<std::chrono::microseconds>(to - from).count();
    };
    for (const auto digit : code) {
        const auto begin = Clock::now();
        if (!engine.Key(digit)) return false;
        const auto decoded = stages ? Clock::now() : begin;
        engine.LoadCandidates(page);
        const auto listed = stages ? Clock::now() : begin;
        if (page.codeCount) engine.LoadReadings(false);
        const auto end = Clock::now();
        if (stages) {
            times.push_back(micros(begin, decoded));
            times.push_back(micros(decoded, listed));
        }
        times.push_back(micros(listed, end));
        if (page.codeCount != ++count) return false;
    }
    for (size_t i = 0; i < times.size(); ++i)
        printf("%s%lld", i ? "\t" : "", times[i]);
    putchar('\n');
    return true;
}

// Exact, unambiguous snapshots for offline A/B checks. Only use public
// synthetic inputs. Formatting and deeper browsing are outside key timing.
void Emit(const std::wstring& value) {
    for (const auto ch : value) printf("%04x", static_cast<unsigned>(ch));
}

void EmitReadings(const std::vector<PinyinReading>& readings) {
    for (const auto& entry : readings) {
        printf("%zu:", entry.codeOffset);
        Emit(std::wstring(entry.spelling.begin(), entry.spelling.end()));
        putchar(':');
        Emit(entry.label);
        putchar(',');
    }
}

bool Snapshot(RimeEngine& engine, const std::wstring& code) {
    engine.Clear();
    Candidates page;
    for (size_t i = 0; i < code.size(); ++i) {
        if (!engine.Key(code[i])) return false;
        engine.LoadCandidates(page);
        if (page.codeCount != i + 1 || page.page != 0) return false;
        printf("%zu\t%zu:%zu:%d:", i + 1, page.highlighted, page.page, page.lastPage);
        Emit(page.preedit);
        putchar(':');
        Emit(page.initialLetters);
        putchar('\t');
        for (const auto& item : page.items) {
            Emit(item);
            putchar(',');
        }
        putchar('\t');
        EmitReadings(engine.LoadReadings(false));
        putchar('\t');
        if (i + 1 == code.size()) {
            EmitReadings(engine.LoadReadings(true));
            putchar('\t');
            for (size_t p = 1; p < 64 / kCandidatePageSize && !page.lastPage; ++p) {
                if (!engine.GoToPage(p)) return false;
                engine.LoadCandidates(page);
                if (page.page != p || page.items.empty()) return false;
                printf("%zu:%zu:%d:", p, page.highlighted, page.lastPage);
                for (const auto& item : page.items) {
                    Emit(item);
                    putchar(',');
                }
            }
        } else {
            putchar('\t');
        }
        putchar('\n');
    }
    return !ferror(stdout);
}

// Leave the matching page active so training can explicitly select that item.
size_t FindRank(RimeEngine& engine, Candidates page, const std::wstring& target) {
    for (size_t p = 0; p < 64 / kCandidatePageSize; ++p) {
        if (p) {
            if (page.lastPage || !engine.GoToPage(p)) break;
            engine.LoadCandidates(page);
        }
        if (page.page != p) break;
        auto found = std::find(page.items.begin(), page.items.end(), target);
        if (found != page.items.end()) return p * kCandidatePageSize + (found - page.items.begin()) + 1;
    }
    return 0;
}

bool CommitExact(RimeEngine& engine, size_t index, bool train, const std::wstring& target) {
    size_t writes = 0;
    const bool committed = engine.Confirm(index, train, [&](const std::wstring& text) {
        return ++writes == 1 && text == target;
    });
    Candidates after;
    engine.LoadCandidates(after);
    return committed && writes == 1 && !after.codeCount && after.preedit.empty() && after.items.empty();
}

void Probe(RimeEngine& engine, bool train, const std::wstring& code, const std::wstring& target) {
    engine.Clear();
    const auto start = Clock::now();
    bool typed = true;
    for (wchar_t digit : code) {
        if (!engine.Key(digit)) {
            typed = false;
            break;
        }
    }
    Candidates first;
    engine.LoadCandidates(first);
    if (typed && first.codeCount) engine.LoadReadings(false);
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start);
    const size_t rank = typed ? FindRank(engine, first, target) : 0;
    const bool selected = rank && (train || (rank == 1 && first.highlighted == 0));
    const bool confirmed = selected && CommitExact(engine, (rank - 1) % kCandidatePageSize, train, target);
    printf("%zu\t%d\t%d\t%lld\n", rank, confirmed, typed, static_cast<long long>(micros.count()));
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    const bool train = wcscmp(argv[2], L"train") == 0;
    const bool learn = wcscmp(argv[2], L"confirm-train") == 0;
    const bool confirm = learn || wcscmp(argv[2], L"confirm") == 0;
    const bool stages = wcscmp(argv[2], L"stages") == 0;
    const bool timing = stages || wcscmp(argv[2], L"timing") == 0;
    const bool snapshot = wcscmp(argv[2], L"snapshot") == 0;
    if (!timing && !train && !confirm && !snapshot && wcscmp(argv[2], L"measure")) return 2;
    wchar_t cwd[MAX_PATH] = {};
    const auto n = GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);
    if (!n || n >= ARRAYSIZE(cwd)) return 2;
    FILE* input = nullptr;
    if (_wfopen_s(&input, L"queries.tsv", L"r, ccs=UTF-8") || !input) return 2;
    const std::unique_ptr<FILE, decltype(&fclose)> closeInput(input, &fclose);
    RimeEngine engine;
    if (!engine.StartPrepared(argv[1], std::wstring(cwd) + L"\\paired-profile", true)) return 3;
    wchar_t line[1024];
    while (fgetws(line, ARRAYSIZE(line), input)) {
        const std::wstring row(line, wcscspn(line, L"\r\n"));
        const auto sep = row.find(L'\t');
        if (sep == 0 || sep == std::wstring::npos || sep + 1 == row.size() ||
            row.find_first_not_of(L"23456789") != sep) return 4;
        if (snapshot) {
            if (!Snapshot(engine, row.substr(0, sep))) return 7;
        } else if (confirm) {
            if (!TimeConfirmation(engine, row.substr(0, sep), row.substr(sep + 1), learn)) return 6;
        } else if (timing) {
            if (!TimeKeys(engine, row.substr(0, sep), stages)) return 5;
        } else {
            Probe(engine, train, row.substr(0, sep), row.substr(sep + 1));
        }
    }
    return ferror(input) ? 4 : 0;
}
