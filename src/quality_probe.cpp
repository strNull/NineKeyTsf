#include "quality_probe.h"
#include "rime_engine.h"

#include <algorithm>
#include <map>
#include <psapi.h>
#include <sstream>

namespace {
constexpr size_t kSearchPages = 8;
constexpr char kT9[] = "22233344455566677778889999";

struct Sample {
    std::wstring group;
    std::wstring target;
    std::string spelling;
    std::string code;
};

struct GroupStats {
    size_t n = 0;
    size_t top1 = 0;
    size_t top4 = 0;
    size_t top8 = 0;
    size_t confirmed = 0;
    size_t navigationKeys = 0;
    size_t top64 = 0;
    size_t disambig = 0;
    size_t empty = 0;
    size_t solved = 0;
    size_t inputKeys = 0;
    size_t selectKeys = 0;
    double elapsedMs = 0.0;
};

std::vector<Sample> ReadSamples() {
    std::vector<Sample> samples;
    FILE* input = nullptr;
    if (_wfopen_s(&input, L"quality.tsv", L"r, ccs=UTF-8")) return samples;
    wchar_t line[1024];
    while (fgetws(line, ARRAYSIZE(line), input)) {
        std::wstring record(line);
        const auto end = record.find_last_not_of(L"\r\n");
        if (end == std::wstring::npos) continue;
        record.erase(end + 1);
        if (record.empty() || record.front() == L'#') continue;
        std::wistringstream fields(record);
        Sample sample;
        std::wstring spelling, keys;
        if (!std::getline(fields, sample.group, L'\t') || !std::getline(fields, spelling, L'\t') ||
            !std::getline(fields, sample.target, L'\t')) {
            samples.clear();
            break;
        }
        if (std::any_of(spelling.begin(), spelling.end(), [](wchar_t ch) { return ch > 127; })) {
            samples.clear();
            break;
        }
        for (const wchar_t ch : spelling) sample.spelling += static_cast<char>(ch);
        if (!std::getline(fields, keys, L'\t') || keys.empty()) keys = spelling;
        for (const wchar_t ch : keys) {
            if (ch >= L'a' && ch <= L'z') sample.code += kT9[ch - L'a'];
            else if (ch >= L'A' && ch <= L'Z') sample.code += kT9[ch - L'A'];
            else if (ch >= L'2' && ch <= L'9') sample.code += static_cast<char>(ch);
        }
        if (sample.code.empty() || sample.target.empty()) {
            samples.clear();
            break;
        }
        samples.push_back(std::move(sample));
    }
    fclose(input);
    return samples;
}

size_t FindRank(RimeEngine& engine, const std::wstring& text, Candidates options) {
    while (options.page < kSearchPages) {
        const auto match = std::find(options.items.begin(), options.items.end(), text);
        if (match != options.items.end())
            return options.page * kCandidatePageSize + (match - options.items.begin()) + 1;
        if (options.lastPage || options.page + 1 == kSearchPages || !engine.GoToPage(options.page + 1))
            break;
        engine.LoadCandidates(options);
    }
    return 0;
}
}

int VerifyInputQuality(const wchar_t* root, FILE* log) {
    const auto samples = ReadSamples();
    if (samples.empty()) return 2;
    const auto user = std::wstring(root) + L"\\learning-check";
    if (!CreateDirectoryW(user.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return 2;
    RimeEngine engine;
    if (!engine.StartPrepared(root, user, true)) return 3;
    LARGE_INTEGER hz = {};
    if (!QueryPerformanceFrequency(&hz)) return 3;
    std::vector<double> elapsed;
    std::map<std::wstring, GroupStats> byGroup;
    GroupStats overall;
    size_t rankSum = 0;

    for (const auto& sample : samples) {
        engine.Clear();
        LARGE_INTEGER begin, end;
        QueryPerformanceCounter(&begin);
        for (const char digit : sample.code) if (!engine.Key(digit)) return 3;
        Candidates first;
        engine.LoadCandidates(first);
        engine.LoadReadings(false);
        QueryPerformanceCounter(&end);
        const double milliseconds = (end.QuadPart - begin.QuadPart) * 1000.0 / hz.QuadPart;
        elapsed.push_back(milliseconds);

        const size_t rank = FindRank(engine, sample.target, first);
        bool confirmed = false;
        if (rank == 1 && first.highlighted == 0) {
            // FindRank does not move the cursor for rank 1. Require one
            // complete write, no pending segment, and no userdb training.
            size_t writes = 0;
            const bool written = engine.Confirm(0, false, [&](const std::wstring& text) {
                ++writes;
                return text == sample.target;
            });
            Candidates remaining;
            engine.LoadCandidates(remaining);
            confirmed = written && writes == 1 && !remaining.codeCount &&
                        remaining.preedit.empty() && remaining.items.empty();
        }
        size_t selectKeys = 0;
        bool usedReading = false;
        if (rank) {
            // Confirming top-1 costs 1 Enter; other candidates cost page turns + 1 digit/confirm.
            selectKeys = (rank - 1) / kCandidatePageSize + 1;
        } else if (!first.items.empty()) {
            const auto readings = engine.LoadReadings(true);
            const auto reading = std::find_if(readings.begin(), readings.end(), [&](const PinyinReading& option) {
                return option.spelling == sample.spelling;
            });
            if (reading != readings.end() && engine.ConstrainReading(*reading)) {
                Candidates locked;
                engine.LoadCandidates(locked);
                const auto lockedRank = FindRank(engine, sample.target, locked);
                if (lockedRank) {
                    // Enter pinyin bar (1) + moves + confirm reading (1) + page turns + select (1)
                    selectKeys = static_cast<size_t>(reading - readings.begin()) + 3 +
                                 (lockedRank - 1) / kCandidatePageSize;
                    usedReading = true;
                }
            }
        }
        const size_t totalSteps = selectKeys ? sample.code.size() + selectKeys : 0;

        auto update = [&](GroupStats& s) {
            ++s.n;
            s.top1 += rank == 1;
            s.top4 += rank && rank <= kCandidateColumns;
            s.top8 += rank && rank <= kCandidatePageSize;
            s.confirmed += confirmed;
            // From item 1: optionally + to row two, then * to the column.
            if (rank && rank <= kCandidatePageSize)
                s.navigationKeys += (rank - 1) / kCandidateColumns + (rank - 1) % kCandidateColumns;
            s.top64 += rank != 0;
            s.disambig += usedReading;
            s.empty += first.items.empty();
            s.inputKeys += sample.code.size();
            if (selectKeys) {
                ++s.solved;
                s.selectKeys += selectKeys;
            }
            s.elapsedMs += milliseconds;
        };
        update(overall);
        update(byGroup[sample.group]);
        rankSum += rank;

        fwprintf(log, L"case\t%ls\t%ls\t%hs\t%zu\t%zu\t%zu\t%d\t%.3f\t%d\n", sample.group.c_str(),
                 sample.target.c_str(), sample.code.c_str(), rank, totalSteps, selectKeys,
                 usedReading, milliseconds, first.items.empty());
    }

    const auto keypad = [&](const wchar_t* group, const GroupStats& s) {
        fwprintf(log, L"keypad\t%ls\tn=%zu\tconfirmed=%zu\ttop4=%zu\tsecond-row=%zu\t"
                      L"nav-keys-on-first-screen=%zu\tfirst-screen=%zu\toutside=%zu\n",
                 group, s.n, s.confirmed, s.top4, s.top8 - s.top4,
                 s.navigationKeys, s.top8, s.n - s.top8);
    };
    keypad(L"ALL", overall);
    for (const auto& entry : byGroup) {
        const auto& s = entry.second;
        keypad(entry.first.c_str(), s);
        fwprintf(log, L"group\t%ls\tn=%zu\ttop1=%zu(%.1f%%)\ttop8=%zu(%.1f%%)\ttop64=%zu\t"
                      L"disambig=%zu\tempty=%zu\tselect-mean=%.2f\tmean-ms=%.2f\n",
                 entry.first.c_str(), s.n, s.top1, s.n ? 100.0 * s.top1 / s.n : 0.0,
                 s.top8, s.n ? 100.0 * s.top8 / s.n : 0.0, s.top64, s.disambig, s.empty,
                 s.solved ? static_cast<double>(s.selectKeys) / s.solved : 0.0,
                 s.n ? s.elapsedMs / s.n : 0.0);
    }

    std::sort(elapsed.begin(), elapsed.end());
    PROCESS_MEMORY_COUNTERS memory = {};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
    const double inputMean = overall.n ? static_cast<double>(overall.inputKeys) / overall.n : 0.0;
    const double selectMean = overall.solved ? static_cast<double>(overall.selectKeys) / overall.solved : 0.0;
    const size_t longTotal = byGroup.count(L"长句") ? byGroup[L"长句"].n : 0;
    const size_t longTop1 = byGroup.count(L"长句") ? byGroup[L"长句"].top1 : 0;
    fwprintf(log, L"summary n=%zu top1=%zu(%.1f%%) top8=%zu(%.1f%%) top64=%zu rank-mean=%.2f "
                  L"solved=%zu input-keys-mean=%.2f select-keys-mean=%.2f keys-mean=%.2f "
                  L"disambiguation=%zu empty=%zu long-top1=%zu/%zu mean-ms=%.3f p95-ms=%.3f "
                  L"peak-working-set-MiB=%.2f\n",
             overall.n, overall.top1, overall.n ? 100.0 * overall.top1 / overall.n : 0.0,
             overall.top8, overall.n ? 100.0 * overall.top8 / overall.n : 0.0,
             overall.top64, overall.top64 ? static_cast<double>(rankSum) / overall.top64 : 0.0,
             overall.solved, inputMean, selectMean,
             overall.solved ? inputMean + selectMean : 0.0,
             overall.disambig, overall.empty, longTop1, longTotal,
             overall.elapsedMs / elapsed.size(),
             elapsed[(elapsed.size() * 95 + 99) / 100 - 1],
             memory.PeakWorkingSetSize / 1048576.0);
    return 0;
}
