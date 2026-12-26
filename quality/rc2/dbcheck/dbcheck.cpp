// Standalone synthetic database experiment. No IME, installed dictionaries or user input.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <leveldb/db.h>
#include <leveldb/options.h>
#include <leveldb/write_batch.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <windows.h>

namespace fs = std::filesystem;
using namespace leveldb;
using Db = std::unique_ptr<DB>;
using Clock = std::chrono::steady_clock;
static const std::string seed = "seed-v1";
static const std::string next = "next-v2";

static void must(bool ok, std::string msg)
{
    if (!ok)
        throw std::runtime_error(msg);
}
static void ok(Status s, std::string action)
{
    must(s.ok(), action + " " + s.ToString());
}
static Db open_db(const fs::path &path, bool reuse, bool create = false)
{
    Options options;
    options.create_if_missing = create;
    options.reuse_logs = reuse;
    options.write_buffer_size = 2 << 20;
    DB *p = nullptr;
    auto status = DB::Open(options, path.string(), &p);
    ok(status, "open " + path.string());
    must(p != nullptr, "null DB");
    return Db(p);
}
static bool is(const Db &db, const std::string &k, const std::string &v)
{
    std::string out;
    Status s = db->Get(ReadOptions(), k, &out);
    if (s.IsNotFound())
        return false;
    ok(s, "get");
    return out == v;
}
static std::string read(const fs::path &path)
{
    std::ifstream f(path, std::ios::binary);
    must(f.good(), "read " + path.string());
    return std::string(std::istreambuf_iterator<char>(f), {});
}
static fs::path wal(const fs::path &path)
{
    std::vector<fs::path> logs;
    for (auto &item : fs::directory_iterator(path))
        if (item.path().extension() == ".log")
            logs.push_back(item.path());
    must(logs.size() == 1, "expected exactly one wal in " + path.string());
    return logs.front();
}
static void append(const fs::path &path, const std::string &bytes)
{
    std::ofstream out(path, std::ios::binary | std::ios::app);
    out.write(bytes.data(), bytes.size());
    out.close();
    must(out.good(), "append tail");
}
static void put(const Db &db, bool sync)
{
    WriteOptions wo;
    wo.sync = sync;
    WriteBatch batch;
    batch.Put("correction", next);
    batch.Put("frequency", "2");
    ok(db->Write(wo, &batch), "write");
    must(is(db, "correction", next) && is(db, "frequency", "2"), "immediate read");
}
static bool visible(const Db &db)
{
    return is(db, "correction", next) && is(db, "frequency", "2");
}
static fs::path clone_db(const fs::path &root, const std::string &name, const fs::path &orig)
{
    auto p = root / name;
    must(!fs::exists(p), "output exists");
    fs::copy(orig, p, fs::copy_options::recursive);
    return p;
}
static void seed_db(const fs::path &path)
{
    auto db = open_db(path, false, true);
    WriteOptions wo;
    wo.sync = true;
    ok(db->Put(wo, "seed", seed), "seed");
}
static std::string tail(const fs::path &root)
{
    auto p = root / "example";
    auto db = open_db(p, false, true);
    put(db, true);
    db.reset();
    auto bytes = read(wal(p));
    must(bytes.size() == 52, "unexpected example log size");
    return bytes;
}
static bool in(const std::string &s, const char *key)
{
    return s.find(key) != std::string::npos;
}
// Kill only this test child after a successful write and immediate read, before DB teardown.
static void crashing_child(const fs::path &p, bool reuse, bool sync)
{
    auto db = open_db(p, reuse);
    must(is(db, "seed", seed), "child seed");
    put(db, sync);
    TerminateProcess(GetCurrentProcess(), 73);
    std::abort();
}
static void launch_child(const fs::path &p, bool reuse, bool sync)
{
    char exe[MAX_PATH] = {};
    DWORD size = GetModuleFileNameA(nullptr, exe, MAX_PATH);
    must(size > 0 && size < MAX_PATH, "exe path");
    std::string cmd = std::string("\"") + exe + "\" child " + p.filename().string() + " " + std::to_string(reuse) +
                      " " + std::to_string(sync);
    STARTUPINFOA info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION pi{};
    auto cwd = p.parent_path().string();
    must(CreateProcessA(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, cwd.c_str(), &info, &pi) !=
             0,
         "start child");
    auto done = WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 0;
    auto queried = GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    must(done == WAIT_OBJECT_0 && queried && code == 73, "unexpected child exit " + std::to_string(code));
}
static int matrix(const fs::path &root)
{
    fs::path orig = root / "seed";
    seed_db(orig);
    std::string sample = tail(root);
    std::ofstream report(root / "results.csv");
    must(report.good(), "create results.csv");
    report << "run,reuse,sync,tail,wal_reused,manifest_reused,wal_unchanged,immediate,seed_after,new_after,reader_"
              "corruption\n";
    int lost = 0, total = 0;
    for (int reuse = 0; reuse <= 1; ++reuse)
        for (int sync = 0; sync <= 1; ++sync)
        {
            std::string suffix = std::to_string(reuse) + "_" + std::to_string(sync);
            for (int n = 0; n <= 9; ++n)
            {
                const bool crash = n == 9;
                std::string label = crash    ? "abrupt"
                                    : n == 0 ? "normal"
                                    : n == 7 ? "partial_payload"
                                    : n == 8 ? "missing_last_byte"
                                             : "partial_header";
                auto p = clone_db(root, "case_" + suffix + "_" + std::to_string(n), orig);
                auto first_wal = wal(p);
                // A real 52-byte WriteBatch record supplies the partial header or payload.
                size_t cut = crash ? 0 : n == 8 ? sample.size() - 1 : n == 7 ? 11 : n;
                append(first_wal, sample.substr(0, cut));
                if (crash)
                    launch_child(p, reuse, sync);
                else
                {
                    auto db = open_db(p, reuse);
                    must(is(db, "seed", seed), "seed missing at first open");
                    must(!visible(db), "unexpected value before write");
                    put(db, sync);
                }
                auto log = read(p / "LOG");
                auto same = (wal(p) == first_wal);
                bool rew = in(log, "Reusing old log");
                bool rem = in(log, "Reusing MANIFEST");
                auto db = open_db(p, reuse);
                bool has_seed = is(db, "seed", seed);
                bool has_new = visible(db);
                db.reset();
                auto log2 = read(p / "LOG");
                bool corrupt = in(log2, "corruption") || in(log2, "Corruption") || in(log2, "checksum mismatch");
                report << label << "," << reuse << "," << sync << "," << cut << "," << rew << "," << rem << "," << same
                       << ",1," << has_seed << "," << has_new << "," << corrupt << std::endl;
                if (!has_new)
                    ++lost;
                ++total;
                must(has_seed, "seed lost");
            }
        }
    must(report.good(), "write results.csv");
    std::cout << "cases=" << total << " missing_after_reopen=" << lost << "\n";
    return lost;
}
// Separate fault cases. MANIFEST writes are forced by explicit compaction.
// Repeat WAL recovery with paranoid_checks to distinguish EOF from corruption.
static int fault_matrix(const fs::path &root)
{
    auto sample = read(wal(root / "example"));
    auto orig = root / "seed";
    auto current = read(orig / "CURRENT");
    must(!current.empty() && current.back() == '\n', "manifest filename");
    current.pop_back();
    must(current.rfind("MANIFEST-", 0) == 0 && current.find_first_of("/\\") == std::string::npos, "manifest name");
    auto manifest = read(orig / current);
    must(manifest.size() > 11, "manifest size");
    int total = 0, lost = 0;
    std::ofstream report(root / "faults.csv");
    must(report.good(), "create faults.csv");
    report << "kind,reuse,tail,manifest_reused,wal_reused,seed_after,new_after,open_status\n";
    for (int mode = 0; mode < 2; ++mode)
        for (int reuse = 0; reuse <= 1; ++reuse)
        {
            for (size_t cut : {0, 1, 2, 3, 4, 5, 6, 11})
            {
                auto p = clone_db(
                    root, "fault_" + std::to_string(mode) + "_" + std::to_string(reuse) + "_" + std::to_string(cut),
                    orig);
                Options opt;
                opt.reuse_logs = reuse;
                opt.write_buffer_size = 2 << 20;
                opt.paranoid_checks = mode == 1;
                if (mode == 0)
                    append(p / current, manifest.substr(0, cut));
                else
                    append(wal(p), sample.substr(0, cut));
                DB *raw = nullptr;
                ok(DB::Open(opt, p.string(), &raw), "first fault open");
                Db db(raw);
                must(is(db, "seed", seed), "missing initial seed");
                put(db, true);
                if (mode == 0)
                    db->CompactRange(nullptr, nullptr);
                db.reset();
                auto log = read(p / "LOG");
                raw = nullptr;
                auto status = DB::Open(opt, p.string(), &raw);
                db.reset(raw);
                bool has_seed = status.ok() && is(db, "seed", seed);
                bool has_new = status.ok() && visible(db);
                report << (mode == 0 ? "manifest" : "paranoid_wal") << "," << reuse << "," << cut << ","
                       << in(log, "Reusing MANIFEST") << "," << in(log, "Reusing old log") << "," << has_seed << ","
                       << has_new << ","
                       << (status.ok()             ? "ok"
                           : status.IsCorruption() ? "corruption"
                                                   : "other")
                       << std::endl;
                if (!has_seed || !has_new)
                    ++lost;
                ++total;
            }
        }
    must(report.good(), "write faults.csv");
    std::cout << "extra_cases=" << total << " failed_after_reopen=" << lost << "\n";
    return lost;
}
static void repeated(const fs::path &root, bool reuse)
{
    auto p = root / ("cycles_" + std::to_string(reuse));
    seed_db(p);
    std::vector<double> times;
    int count = 0;
    for (int i = 0; i < 100; ++i)
    {
        auto t = Clock::now();
        auto db = open_db(p, reuse);
        times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t).count());
        must(is(db, "seed", seed), "cycles seed missing");
        if (i)
            must(is(db, "counter", std::to_string(i - 1)), "stale counter");
        if (i == 10)
        {
            DB *other = nullptr;
            Status lock = DB::Open(Options(), p.string(), &other);
            must(!lock.ok() && !other, "second DB should fail");
        }
        auto wo = WriteOptions();
        wo.sync = (i % 2 == 0);
        ok(db->Put(wo, "counter", std::to_string(i)), "cycles write");
        if (i == 50)
            db->CompactRange(nullptr, nullptr);
        db.reset();
        if (in(read(p / "LOG"), "Reusing old log"))
            ++count;
    }
    auto db = open_db(p, !reuse);
    must(is(db, "counter", "99"), "cross-mode counter missing");
    std::sort(times.begin(), times.end());
    std::cout << "reuse=" << reuse << " 100_cycles_success=1 log_reused=" << count << " DB_open_p50_ms=" << times[49]
              << " p95_ms=" << times[94] << " max_ms=" << times.back() << "\n";
}
// A separate --edges run checks recovery behavior beyond short tails.
static size_t wal_count(const fs::path &path)
{
    size_t n = 0;
    for (auto &f : fs::directory_iterator(path))
        n += f.path().extension() == ".log";
    return n;
}
static void flip(const fs::path &p, std::streamoff offset)
{
    std::fstream f(p, std::ios::binary | std::ios::in | std::ios::out);
    f.seekg(offset);
    char c = 0;
    f.get(c);
    f.seekp(offset);
    f.put(static_cast<char>(c ^ 1));
    f.close();
    must(f.good(), "inject checksum mismatch");
}
static bool rejects_corruption(const fs::path &p, bool strict)
{
    Options options;
    options.paranoid_checks = strict;
    options.reuse_logs = true;
    DB *raw = nullptr;
    auto status = DB::Open(options, p.string(), &raw);
    Db db(raw);
    return !db && status.IsCorruption();
}
static bool missing(const Db &db, const char *key)
{
    std::string value;
    return db->Get(ReadOptions(), key, &value).IsNotFound();
}
static int edges(const fs::path &root, bool only_empty)
{
    int failures = 0;
    auto check = [&](const char *name, bool pass) {
        std::cout << name << "=" << (pass ? "ok" : "FAILED") << std::endl;
        if (!pass)
            ++failures;
    };
    WriteOptions w;
    w.sync = true;
    const auto sample = tail(root);
    const size_t block = 32768;
    if (only_empty)
    {
        auto p = root / "rotate_after_write";
        open_db(p, false, true).reset();
        const auto first = wal(p);
        open_db(p, true).reset();
        check("empty_wal_reused", wal(p) == first && fs::file_size(first) == 0);
        auto db = open_db(p, true);
        put(db, true);
        db.reset();
        check("first_write_uses_empty_wal", wal(p) == first && fs::file_size(first) > 0);
        db = open_db(p, true);
        check("nonempty_wal_rotates", visible(db) && !fs::exists(first) && wal_count(p) == 1);
    }
    {
        auto p = root / "empty_torn";
        open_db(p, false, true).reset();
        auto old = wal(p);
        append(old, sample.substr(0, 5));
        auto db = open_db(p, true);
        put(db, true);
        db.reset();
        bool clean = !fs::exists(old) && wal_count(p) == 1;
        db = open_db(p, true);
        check("empty_torn_wal_rotated", clean);
        check("empty_torn_wal_reopen", visible(db));
    }
    {
        auto p = root / "fragment_torn";
        auto db = open_db(p, false, true);
        ok(db->Put(w, "seed", seed), "fragment seed");
        ok(db->Put(w, "long", std::string(block * 3, 'z')), "fragment value");
        db.reset();
        auto old = wal(p);
        fs::resize_file(old, block);
        db = open_db(p, true);
        bool intact = is(db, "seed", seed) && missing(db, "long");
        put(db, true);
        db.reset();
        bool rotated = !fs::exists(old);
        db = open_db(p, true);
        check("missing_last_fragment", intact && rotated && visible(db) && is(db, "seed", seed));
    }
    {
        auto p = root / "crc";
        auto db = open_db(p, false, true);
        // The two five-byte keys each use exactly one physical block.
        std::string big(block - 29, 'x');
        ok(db->Put(w, "block", big), "first block");
        ok(db->Put(w, "other", big), "middle block");
        ok(db->Put(w, "after", "ok"), "last block");
        db.reset();
        auto old = wal(p);
        must(fs::file_size(old) > 2 * block && fs::file_size(old) < 2 * block + 64, "block layout");
        flip(old, block + 64);
        check("crc_strict_rejected", rejects_corruption(clone_db(root, "crc_strict", p), true));
        db = open_db(p, true);
        bool retained = is(db, "block", big) && missing(db, "other") && is(db, "after", "ok");
        put(db, true);
        db.reset();
        bool rotated = !fs::exists(old);
        db = open_db(p, true);
        check("crc_default_rotated", rotated);
        check("crc_kept_readable_blocks",
              retained && visible(db) && is(db, "block", big) && missing(db, "other") && is(db, "after", "ok"));
    }
    {
        auto p = root / "manifest_crc";
        seed_db(p);
        auto filename = read(p / "CURRENT");
        must(filename.rfind("MANIFEST-", 0) == 0 && filename.back() == '\n' &&
                 filename.find_first_of("/\\") == std::string::npos,
             "manifest path");
        filename.pop_back();
        flip(p / filename, 8);
        check("manifest_crc_rejected", rejects_corruption(p, false));
    }
    {
        auto p = root / "large";
        auto db = open_db(p, false, true);
        std::string big((2 << 20) + 128, 'q');
        ok(db->Put(w, "large", big), "large value");
        db.reset();
        auto old = wal(p);
        db = open_db(p, true);
        bool retained = is(db, "large", big);
        put(db, true);
        db.reset();
        bool compacted = !fs::exists(old) && in(read(p / "LOG"), "Level-0 table");
        db = open_db(p, false);
        check("recovery_compaction", compacted && retained && is(db, "large", big) && visible(db));
    }
    {
        auto p = root / "multi";
        seed_db(p);
        auto clone = clone_db(root, "next_log", p);
        auto db = open_db(clone, false);
        ok(db->Delete(w, "seed"), "delete old seed");
        put(db, true);
        db.reset();
        // The second WAL has later sequence numbers and supersedes the seed.
        fs::copy_file(wal(clone), p / "000100.log");
        bool correct = true;
        for (int i = 0; i < 6; ++i)
        {
            db = open_db(p, i != 5);
            correct = correct && missing(db, "seed") && is(db, "correction", next) &&
                      is(db, "frequency", std::to_string(i + 2));
            ok(db->Put(w, "frequency", std::to_string(i + 3)), "advance frequency");
            if (i == 2)
                db->CompactRange(nullptr, nullptr);
            db.reset();
            correct = correct && wal_count(p) == 1;
        }
        check("two_wals_delete_and_replay", correct);
    }
    {
        bool correct = true;
        for (unsigned t = 0; t <= 7; ++t)
        {
            auto p = root / ("boundary_" + std::to_string(t));
            auto db = open_db(p, false, true);
            std::string big(block - 29 - t, 'b');
            std::string many(block * 2 + 37, 'c');
            ok(db->Put(w, "block", big), "boundary prefix");
            ok(db->Put(w, "multi", many), "valid multi-block value");
            db.reset();
            auto old = wal(p);
            db = open_db(p, true);
            correct = correct && is(db, "block", big) && is(db, "multi", many);
            put(db, true);
            db.reset();
            correct = correct && ((wal(p) != old) == only_empty);
            db = open_db(p, false);
            correct = correct && visible(db) && is(db, "block", big) && is(db, "multi", many);
        }
        check("valid_boundary_0_to_7_and_multiblock", correct);
    }
    return failures;
}

// Measure how many already acknowledged writes share a WAL failure domain.
static int block_probe(const fs::path &root)
{
    constexpr int rows = 48;
    const auto key = [](int n) { return "row-" + std::to_string(100 + n); };
    const auto value = [](int n) { return "completed-" + std::to_string(100 + n); };
    WriteOptions w;
    w.sync = true;
    int collateral = 0;
    std::cout << "reuse,wal_rows,wal_bytes,flip_row,strict,open,kept,first_missing,last_missing,collateral,new_kept\n";
    for (int reuse : {0, 1})
    {
        const auto src = root / ("batch_" + std::to_string(reuse));
        for (int i = 1; i <= rows; ++i)
        {
            auto db = open_db(src, reuse, i == 1);
            if (i > 1)
                must(is(db, key(i - 1), value(i - 1)), "previous row changed");
            ok(db->Put(w, key(i), value(i)), "synchronous write");
            must(is(db, key(i), value(i)), "immediate read");
        }
        const auto bytes = read(wal(src));
        must(bytes.size() < 32768, "expected one physical WAL block");
        std::vector<int> live;
        for (int i = 1; i <= rows; ++i)
            if (bytes.find(value(i)) != std::string::npos)
                live.push_back(i);
        // Empty-WAL-only reuse also rotates on every committed row.
        must(!live.empty() && live.back() == rows && (reuse || live.size() == 1), "unexpected WAL contents");
        must(live.front() == rows + 1 - static_cast<int>(live.size()), "non-contiguous WAL suffix");

        // Only inject a middle fault if an earlier row remains in this WAL. Leave SST files untouched.
        std::vector<int> targets{0, rows};
        if (live.size() > 1)
            targets.push_back(live[(live.size() - 1) / 2]);
        for (int target : targets)
            for (int strict : {0, 1})
            {
                auto label = std::to_string(reuse) + "_" + std::to_string(target) + "_" + std::to_string(strict);
                auto p = clone_db(root, "block_" + label, src);
                if (target)
                {
                    const auto offset = bytes.find(value(target));
                    must(offset != std::string::npos && bytes.rfind(value(target)) == offset, "ambiguous WAL offset");
                    flip(wal(p), static_cast<std::streamoff>(offset));
                }
                Options options;
                options.reuse_logs = reuse;
                options.paranoid_checks = strict;
                options.write_buffer_size = 2 << 20;
                DB *raw = nullptr;
                const auto status = DB::Open(options, p.string(), &raw);
                Db db(raw);
                std::cout << reuse << "," << live.size() << "," << bytes.size() << "," << target << "," << strict << ",";
                if (strict && target)
                {
                    must(status.IsCorruption() && !db, "strict mode should reject the corrupted WAL");
                    std::cout << "corruption,,,,,\n";
                    continue;
                }
                ok(status, "open block copy");
                const auto absent = [&](const Db &current) {
                    std::vector<int> lost;
                    for (int i = 1; i <= rows; ++i)
                        if (!is(current, key(i), value(i)))
                            lost.push_back(i);
                    return lost;
                };
                const auto lost = absent(db);
                must(target ? std::find(lost.begin(), lost.end(), target) != lost.end() : lost.empty(),
                     "unexpected result for clean or corrupted row");
                put(db, true);
                db.reset();
                db = open_db(p, reuse);
                must(absent(db) == lost && visible(db), "recovery did not preserve surviving or later writes");
                const auto extra = static_cast<int>(lost.size()) - (target ? 1 : 0);
                collateral += extra;
                std::cout << "ok," << rows - lost.size() << "," << (lost.empty() ? 0 : lost.front()) << ","
                          << (lost.empty() ? 0 : lost.back()) << "," << extra << ",1\n";
            }
    }
    return collateral;
}

int main(int argc, char **argv)
{
    try
    {
        char exe[MAX_PATH] = {};
        DWORD size = GetModuleFileNameA(nullptr, exe, MAX_PATH);
        must(size > 0 && size < MAX_PATH, "executable path");
        const auto root = fs::canonical(exe).parent_path();
        if (argc == 5 && std::string(argv[1]) == "child")
        {
            auto cwd = fs::current_path();
            must(fs::equivalent(cwd.parent_path(), root) && cwd.filename().string().rfind("results_", 0) == 0,
                 "child cwd");
            std::string name(argv[2]);
            must(name == "case_" + std::to_string(std::stoi(argv[3])) + "_" + std::to_string(std::stoi(argv[4])) + "_9",
                 "child dir");
            crashing_child(cwd / name, std::stoi(argv[3]) != 0, std::stoi(argv[4]) != 0);
            return 4;
        }
        const bool only_empty = argc == 2 && std::string(argv[1]) == "--empty-edges";
        const bool extra = only_empty || (argc == 2 && std::string(argv[1]) == "--edges");
        const bool block = argc == 2 && std::string(argv[1]) == "--block";
        must((argc == 1 || extra || block) && fs::equivalent(fs::current_path(), root),
             "run in the executable directory with no arguments, --edges, --empty-edges or --block");
        std::cout << "LevelDB " << kMajorVersion << "." << kMinorVersion << "\n";
        fs::path out =
            root / ("results_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(GetTickCount64()));
        must(fs::create_directory(out), "output dir");
        std::cout << out.string() << "\n";
        if (block)
            return block_probe(out) ? 3 : 0;
        if (extra)
            return edges(out, only_empty) ? 3 : 0;
        int lost = matrix(out);
        lost += fault_matrix(out);
        repeated(out, false);
        repeated(out, true);
        return lost ? 3 : 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << "ERROR " << e.what() << "\n";
        return 2;
    }
    return 0;
}
