#include "quality_probe.h"
#include "rime_engine.h"

#include <algorithm>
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

std::vector<Sample> ReadSamples() {
    std::vector<Sample> samples;
    FILE* input = nullptr;
    if (_wfopen_s(&input, L"quality.tsv", L"r, ccs=UTF-8")) return samples;
    wchar_t line[1024];
    while (fgetws(line, ARRAYSIZE(line), input)) {
        std::wstring record(line);
        record.erase(record.find_last_not_of(L"\r\n") + 1);
        if (record.empty() || record.front() == L'#') continue;
        std::wistringstream fields(record);
        Sample sample;
        std::wstring spelling, keys;
        if (!std::getline(fields, sample.group, L'\t') || !std::getline(fields, spelling, L'\t') ||
            !std::getline(fields, sample.target, L'\t')) {
            samples.clear();
            break;
        }
        sample.spelling.assign(spelling.begin(), spelling.end());
        if (!std::getline(fields, keys, L'\t')) keys = spelling;
        for (const wchar_t letter : keys) {
            if (letter >= L'a' && letter <= L'z') sample.code += kT9[letter - L'a'];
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
    size_t top1 = 0, top8 = 0, found = 0, rankSum = 0, noCandidates = 0;
    size_t solved = 0, keySum = 0, disambiguated = 0, longTotal = 0, longCorrect = 0;
    double total = 0;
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
        total += milliseconds;

        const size_t rank = FindRank(engine, sample.target, first);
        top1 += rank == 1;
        top8 += rank && rank <= kCandidatePageSize;
        found += rank != 0;
        rankSum += rank;
        noCandidates += first.items.empty();
        if (sample.group == L"长句") {
            ++longTotal;
            longCorrect += rank == 1;
        }
        size_t steps = rank ? sample.code.size() + (rank - 1) / kCandidatePageSize + 1 : 0;
        bool usedReading = false;
        if (!rank && !first.items.empty()) {
            const auto readings = engine.LoadReadings(true);
            const auto reading = std::find_if(readings.begin(), readings.end(), [&](const PinyinReading& option) {
                return option.spelling == sample.spelling;
            });
            if (reading != readings.end() && engine.ConstrainReading(*reading)) {
                Candidates locked;
                engine.LoadCandidates(locked);
                const auto lockedRank = FindRank(engine, sample.target, locked);
                if (lockedRank) {
                    steps = sample.code.size() + (reading - readings.begin()) + 3 +
                            (lockedRank - 1) / kCandidatePageSize;
                    usedReading = true;
                }
            }
        }
        if (steps) {
            ++solved;
            keySum += steps;
        }
        disambiguated += usedReading;
        fwprintf(log, L"case\t%ls\t%ls\t%hs\t%zu\t%zu\t%d\t%.3f\t%d\n", sample.group.c_str(),
                 sample.target.c_str(), sample.code.c_str(), rank, steps, usedReading, milliseconds,
                 first.items.empty());
    }
    std::sort(elapsed.begin(), elapsed.end());
    PROCESS_MEMORY_COUNTERS memory = {};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
    fwprintf(log, L"summary n=%zu top1=%zu top8=%zu top64=%zu rank-mean=%.2f solved=%zu "
                  L"keys-mean=%.2f disambiguation=%zu empty=%zu long-top1=%zu/%zu mean-ms=%.3f "
                  L"p95-ms=%.3f peak-working-set-MiB=%.2f\n",
             samples.size(), top1, top8, found, found ? static_cast<double>(rankSum) / found : 0.0,
             solved, solved ? static_cast<double>(keySum) / solved : 0.0, disambiguated, noCandidates,
             longCorrect, longTotal, total / elapsed.size(), elapsed[(elapsed.size() * 95 + 99) / 100 - 1],
             memory.PeakWorkingSetSize / 1048576.0);
    return 0;
}
