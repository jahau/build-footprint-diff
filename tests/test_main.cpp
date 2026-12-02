// Unit and integration tests. A minimal harness keeps the build free of external dependencies.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#include "diff.hpp"
#include "inventory.hpp"
#include "report.hpp"
#include "text.hpp"
#include "u128.hpp"

namespace fs = std::filesystem;
using namespace bfd;

namespace {

struct TestCase {
    const char* name;
    std::function<void()> fn;
};

std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

int g_failures = 0;
const char* g_current = "";

void fail(const char* file, int line, const std::string& what) {
    ++g_failures;
    std::cerr << "  FAILED " << g_current << " (" << file << ":" << line << "): " << what << "\n";
}

class Skip {
public:
    explicit Skip(std::string why) : why_(std::move(why)) {}
    const std::string& why() const { return why_; }

private:
    std::string why_;
};

}  // namespace

#define TEST(name)                                         \
    static void name();                                    \
    static const Registrar registrar_##name(#name, name); \
    static void name()

#define CHECK(cond)                                         \
    do {                                                    \
        if (!(cond)) fail(__FILE__, __LINE__, "CHECK(" #cond ")"); \
    } while (0)

#define CHECK_EQ(a, b)                                                                 \
    do {                                                                               \
        const auto& va = (a);                                                          \
        const auto& vb = (b);                                                          \
        if (!(va == vb)) {                                                             \
            std::ostringstream msg_;                                                   \
            msg_ << #a " == " #b " (got \"" << va << "\" vs \"" << vb << "\")";        \
            fail(__FILE__, __LINE__, msg_.str());                                      \
        }                                                                              \
    } while (0)

#include <sstream>

namespace {

/// A temporary directory removed at the end of the test.
class TempDir {
public:
    TempDir() {
        static std::atomic<unsigned> counter{0};
        std::random_device rd;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = fs::temp_directory_path() /
                ("bfd-test-" + std::to_string(rd()) + "-" + std::to_string(stamp % 1000000) + "-" + std::to_string(counter++));
        fs::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        // Restore permissions changed by tests so removal works.
        for (auto it = fs::recursive_directory_iterator(path_, fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code pec;
            if (it->is_directory(pec) && !it->is_symlink(pec)) fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, pec);
        }
        fs::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    const fs::path& path() const { return path_; }
    fs::path operator/(const std::string& rel) const { return path_ / u8(rel); }

    static fs::path u8(const std::string& s) {
        return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
    }

private:
    fs::path path_;
};

void make_file(const fs::path& p, std::uint64_t size) {
    fs::create_directories(p.parent_path());
    { std::ofstream(p, std::ios::binary); }
    fs::resize_file(p, size);
}

bool try_symlink(const fs::path& target, const fs::path& link, bool directory) {
    std::error_code ec;
    if (directory) {
        fs::create_directory_symlink(target, link, ec);
    } else {
        fs::create_symlink(target, link, ec);
    }
    return !ec;
}

Inventory inv_of(std::initializer_list<Entry> entries) {
    Inventory inv;
    for (const auto& e : entries) {
        inv.entries.push_back(e);
        if (e.kind == EntryKind::file) {
            ++inv.files;
            inv.bytes += e.size;
        }
    }
    std::sort(inv.entries.begin(), inv.entries.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });
    return inv;
}

const FileChange* find_change(const DiffResult& d, const std::string& path) {
    for (const auto& c : d.changes) {
        if (c.path == path) return &c;
    }
    return nullptr;
}

const Aggregate* find_group(const std::vector<Aggregate>& groups, const std::string& key) {
    for (const auto& g : groups) {
        if (g.key == key) return &g;
    }
    return nullptr;
}

Limit limit(const std::string& text) {
    std::string error;
    const auto l = parse_limit(text, error);
    if (!l) throw std::runtime_error("bad test limit " + text + ": " + error);
    return *l;
}

std::string str(const char8_t* s) { return std::string(reinterpret_cast<const char*>(s)); }

}  // namespace

// ---------------------------------------------------------------------------------------------
// Exact arithmetic

TEST(u128_multiplication_and_division_are_exact) {
    const U128 max_sq = mul64(UINT64_MAX, UINT64_MAX);
    CHECK_EQ(max_sq.hi, UINT64_MAX - 1);
    CHECK_EQ(max_sq.lo, 1u);
    std::uint64_t q = 0;
    std::uint64_t r = 0;
    CHECK(divmod(mul64(UINT64_MAX, 10000), 10000, q, r));
    CHECK_EQ(q, UINT64_MAX);
    CHECK_EQ(r, 0u);
    CHECK(divmod(U128{0, 7}, 2, q, r));
    CHECK_EQ(q, 3u);
    CHECK_EQ(r, 1u);
    CHECK(!divmod(U128{1, 0}, 1, q, r));  // quotient does not fit in 64 bits
    CHECK(!divmod(U128{0, 1}, 0, q, r));  // division by zero
    CHECK(mul64(3, 5) < mul64(4, 4));
}

TEST(checked_add_detects_overflow) {
    std::uint64_t v = UINT64_MAX - 5;
    CHECK(checked_add(v, 5));
    CHECK_EQ(v, UINT64_MAX);
    CHECK(!checked_add(v, 1));
    CHECK_EQ(v, UINT64_MAX);
}

TEST(percent_change_rounds_half_away_from_zero) {
    CHECK(!percent_change(0, 100).has_value());
    CHECK((percent_change(100, 103) == Percent{false, 300}));
    CHECK((percent_change(3, 4) == Percent{false, 3333}));
    CHECK((percent_change(3, 5) == Percent{false, 6667}));
    CHECK((percent_change(3, 2) == Percent{true, 3333}));
    CHECK((percent_change(8, 9) == Percent{false, 1250}));
    CHECK((percent_change(200000, 200010) == Percent{false, 1}));  // 0.005% rounds up to 0.01%
    CHECK((percent_change(300000, 300010) == Percent{false, 0}));  // 0.0033% rounds down to 0.00%
    CHECK((percent_change(100, 0) == Percent{true, 10000}));
    CHECK((percent_change(5, 5) == Percent{false, 0}));
    CHECK((percent_change(UINT64_MAX, UINT64_MAX / 2) == Percent{true, 5000}));
}

// ---------------------------------------------------------------------------------------------
// Formatting

TEST(human_sizes_use_binary_units_with_one_decimal) {
    CHECK_EQ(human_size(0), std::string("0 B"));
    CHECK_EQ(human_size(1023), std::string("1023 B"));
    CHECK_EQ(human_size(1024), std::string("1.0 KiB"));
    CHECK_EQ(human_size(1536), std::string("1.5 KiB"));
    CHECK_EQ(human_size(1048575), std::string("1.0 MiB"));
    CHECK_EQ(human_size(5ull * 1024 * 1024 * 1024 + 1), std::string("5.0 GiB"));
    CHECK_EQ(human_size(UINT64_MAX), std::string("16.0 EiB"));
    CHECK_EQ(human_delta(Delta::between(10, 5)), std::string("-5 B"));
    CHECK_EQ(human_delta(Delta::between(5, 5)), std::string("0 B"));
    CHECK_EQ(human_delta(Delta::between(0, 2048)), std::string("+2.0 KiB"));
    CHECK_EQ(human_delta(Delta::between(UINT64_MAX, 0)), std::string("-16.0 EiB"));
}

TEST(percent_and_delta_text) {
    CHECK_EQ(percent_text(std::nullopt), std::string("new"));
    CHECK_EQ(percent_text(Percent{false, 0}), std::string("0.00%"));
    CHECK_EQ(percent_text(Percent{false, 321}), std::string("+3.21%"));
    CHECK_EQ(percent_text(Percent{true, 50}), std::string("-0.50%"));
    CHECK_EQ(percent_json(Percent{true, 50}), std::string("-0.50"));
    CHECK_EQ(percent_json(Percent{false, 123456}), std::string("1234.56"));
    CHECK_EQ(percent_json(std::nullopt), std::string("null"));
    CHECK_EQ(delta_json(Delta::between(10, 3)), std::string("-7"));
    CHECK_EQ(delta_json(Delta::between(0, UINT64_MAX)), std::string("18446744073709551615"));
    CHECK_EQ(delta_json(Delta::between(UINT64_MAX, 0)), std::string("-18446744073709551615"));
}

TEST(display_safe_escapes_controls_bidi_and_invalid_utf8) {
    CHECK_EQ(display_safe("plain/path.txt"), std::string("plain/path.txt"));
    CHECK_EQ(display_safe("a\x1b[2Jb"), std::string("a\\u{001b}[2Jb"));
    CHECK_EQ(display_safe("tab\there"), std::string("tab\\u{0009}here"));
    CHECK_EQ(display_safe(str(u8"x\u202Eexe.txt")), std::string("x\\u{202e}exe.txt"));
    CHECK_EQ(display_safe(str(u8"\u0085")), std::string("\\u{0085}"));
    CHECK_EQ(display_safe("bad\xff\xfe"), std::string("bad\\xff\\xfe"));
    CHECK_EQ(display_safe("\xc0\xaf"), std::string("\\xc0\\xaf"));  // overlong encoding
    CHECK_EQ(display_safe("\xed\xa0\x80"), std::string("\\xed\\xa0\\x80"));  // UTF-8 encoded surrogate
    CHECK_EQ(display_safe(str(u8"\u00e4\u65e5\U0001F600")), str(u8"\u00e4\u65e5\U0001F600"));
}

TEST(json_strings_are_escaped) {
    CHECK_EQ(json_string("a\"b\\c"), std::string("\"a\\\"b\\\\c\""));
    CHECK_EQ(json_string("l1\nl2\r\t"), std::string("\"l1\\nl2\\r\\t\""));
    CHECK_EQ(json_string("\x01"), std::string("\"\\u0001\""));
    CHECK_EQ(json_string(str(u8"\u2028")), std::string("\"\\u2028\""));
    CHECK_EQ(json_string("x\xff"), std::string("\"x\\\\xff\""));
    CHECK_EQ(json_string(str(u8"\u00e4")), "\"" + str(u8"\u00e4") + "\"");
}

TEST(parse_limit_accepts_percentages_and_sizes) {
    CHECK_EQ(limit("5%").percent_hundredths, 500u);
    CHECK(limit("5%").is_percent);
    CHECK_EQ(limit("2.5%").percent_hundredths, 250u);
    CHECK_EQ(limit("0.01%").percent_hundredths, 1u);
    CHECK_EQ(limit("0%").percent_hundredths, 0u);
    CHECK_EQ(limit("1048576").bytes, 1048576u);
    CHECK_EQ(limit("512KiB").bytes, 524288u);
    CHECK_EQ(limit("1.5 MiB").bytes, 1572864u);
    CHECK_EQ(limit("10MB").bytes, 10000000u);
    CHECK_EQ(limit("2GiB").bytes, 2147483648u);
    CHECK_EQ(limit("1.001KB").bytes, 1001u);
    CHECK_EQ(limit("16777215TiB").bytes, 16777215ull * 1024 * 1024 * 1024 * 1024);
    CHECK(!limit("1MiB").is_percent);
    CHECK_EQ(limit("1 MiB").text, std::string("1MiB"));
}

TEST(parse_limit_rejects_malformed_amounts) {
    for (const char* bad : {"", "%", "5%%", "1.234%", "abc", "-5%", "1.5", "1.5B", "1.2.3MiB", "5PB", "5 kib", "1.0001MiB",
                            "99999999999999999999", "16777216TiB", ".5%", "5.%"}) {
        std::string error;
        const bool parsed = parse_limit(bad, error).has_value();
        if (parsed) fail(__FILE__, __LINE__, std::string("accepted \"") + bad + "\"");
        if (!parsed && error.empty()) fail(__FILE__, __LINE__, std::string("no error message for \"") + bad + "\"");
    }
}

TEST(threshold_boundaries_are_exact) {
    // Absolute: equal passes, one byte more fails, decreases never fail.
    CHECK(!exceeds(limit("100"), 1000, Delta::between(1000, 1100)));
    CHECK(exceeds(limit("100"), 1000, Delta::between(1000, 1101)));
    CHECK(!exceeds(limit("0"), 1000, Delta::between(1000, 1000)));
    CHECK(exceeds(limit("0"), 1000, Delta::between(1000, 1001)));
    CHECK(!exceeds(limit("0"), 1000, Delta::between(1000, 1)));
    // Percent: 50 of 1000 is exactly 5%.
    CHECK(!exceeds(limit("5%"), 1000, Delta::between(1000, 1050)));
    CHECK(exceeds(limit("5%"), 1000, Delta::between(1000, 1051)));
    CHECK(exceeds(limit("4.99%"), 1000, Delta::between(1000, 1050)));
    // 1 of 3 is 33.333...%: above 33.33%, below 33.34%.
    CHECK(exceeds(limit("33.33%"), 3, Delta::between(3, 4)));
    CHECK(!exceeds(limit("33.34%"), 3, Delta::between(3, 4)));
    // Percentages do not apply without a previous size; absolute limits do.
    CHECK(!exceeds(limit("1%"), 0, Delta::between(0, 1000000)));
    CHECK(exceeds(limit("999999"), 0, Delta::between(0, 1000000)));
    // No overflow near the 64-bit limit.
    const std::uint64_t big = UINT64_MAX / 2;
    CHECK(!exceeds(limit("100%"), big, Delta::between(big, big * 2)));
    CHECK(exceeds(limit("99.99%"), big, Delta::between(big, big * 2)));
    CHECK(exceeds(limit("16777215TiB"), 1, Delta::between(1, UINT64_MAX)));
}

// ---------------------------------------------------------------------------------------------
// Grouping and comparison

TEST(extension_and_directory_keys) {
    CHECK_EQ(extension_key("bin/App.DLL"), std::string(".dll"));
    CHECK_EQ(extension_key("archive.tar.gz"), std::string(".gz"));
    CHECK_EQ(extension_key(".gitignore"), std::string("(none)"));
    CHECK_EQ(extension_key("dir/.env"), std::string("(none)"));
    CHECK_EQ(extension_key("Makefile"), std::string("(none)"));
    CHECK_EQ(extension_key("dir.d/file"), std::string("(none)"));
    CHECK_EQ(extension_key("trailing."), std::string("(none)"));
    CHECK_EQ(extension_key(str(u8"r\u00e4\u00e4.P\u00c4K")), str(u8".p\u00c4k"));  // ASCII-only lower-casing
    CHECK_EQ(directory_key("bin/x64/app.dll", 1), std::string("bin"));
    CHECK_EQ(directory_key("bin/x64/app.dll", 2), std::string("bin/x64"));
    CHECK_EQ(directory_key("bin/x64/app.dll", 5), std::string("bin/x64"));
    CHECK_EQ(directory_key("bin/app.dll", 2), std::string("bin"));
    CHECK_EQ(directory_key("app.dll", 1), std::string("."));
    CHECK_EQ(directory_key("bin/app.dll", 0), std::string("."));
}

TEST(compare_classifies_every_path) {
    const Inventory a = inv_of({{"bin/app.exe", EntryKind::file, 1000},
                                {"bin/old.dll", EntryKind::file, 300},
                                {"lib/same.so", EntryKind::file, 50},
                                {"lib/link.so", EntryKind::symlink, 0},
                                {"swap", EntryKind::file, 10}});
    const Inventory b = inv_of({{"bin/app.exe", EntryKind::file, 1200},
                                {"bin/new.dll", EntryKind::file, 400},
                                {"lib/same.so", EntryKind::file, 50},
                                {"lib/link.so", EntryKind::symlink, 0},
                                {"swap", EntryKind::symlink, 0}});
    const DiffResult d = compare(a, b, 1);
    CHECK(find_change(d, "bin/app.exe")->status == ChangeStatus::changed);
    CHECK((find_change(d, "bin/app.exe")->percent == Percent{false, 2000}));
    CHECK(find_change(d, "bin/old.dll")->status == ChangeStatus::removed);
    CHECK(find_change(d, "bin/new.dll")->status == ChangeStatus::added);
    CHECK(!find_change(d, "bin/new.dll")->percent.has_value());
    CHECK(find_change(d, "lib/same.so")->status == ChangeStatus::unchanged);
    CHECK(find_change(d, "lib/link.so")->status == ChangeStatus::unchanged);
    CHECK(find_change(d, "swap")->status == ChangeStatus::type_changed);
    CHECK_EQ(d.total.old_size, 1360u);
    CHECK_EQ(d.total.new_size, 1650u);
    CHECK_EQ(d.total.counts.added, 1u);
    CHECK_EQ(d.total.counts.removed, 1u);
    CHECK_EQ(d.total.counts.changed, 2u);
    CHECK_EQ(d.total.counts.unchanged, 2u);
    // Sorted output.
    CHECK(std::is_sorted(d.changes.begin(), d.changes.end(), [](const auto& x, const auto& y) { return x.path < y.path; }));
    const Aggregate* dll = find_group(d.by_extension, ".dll");
    CHECK(dll != nullptr && dll->old_size == 300 && dll->new_size == 400 && dll->counts.added == 1 && dll->counts.removed == 1);
    const Aggregate* bin = find_group(d.by_directory, "bin");
    CHECK(bin != nullptr && bin->old_size == 1300 && bin->new_size == 1600);
    const Aggregate* root = find_group(d.by_directory, ".");
    CHECK(root != nullptr && root->old_size == 10 && root->new_size == 0);
}

TEST(thresholds_report_violations_per_scope) {
    const Inventory a = inv_of({{"bin/a.dll", EntryKind::file, 1000}, {"bin/b.dll", EntryKind::file, 1000}, {"doc/x.txt", EntryKind::file, 100}});
    const Inventory b = inv_of({{"bin/a.dll", EntryKind::file, 1100}, {"bin/b.dll", EntryKind::file, 1000}, {"doc/x.txt", EntryKind::file, 100},
                                {"doc/y.txt", EntryKind::file, 500}});
    const DiffResult d = compare(a, b, 1);
    const auto results = evaluate_thresholds(d, {{Scope::total, limit("30%")},
                                                 {Scope::total, limit("29%")},
                                                 {Scope::file, limit("10%")},
                                                 {Scope::file, limit("99")},
                                                 {Scope::extension, limit("400")},
                                                 {Scope::directory, limit("5%")}});
    CHECK(results[0].violations.empty());       // 600 / 2100 = 28.57%
    CHECK(results[1].violations.empty());       // still below 29%
    CHECK(results[2].violations.empty());       // a.dll +10% exactly; y.txt has no previous size
    CHECK_EQ(results[3].violations.size(), 2u);  // a.dll +100, y.txt +500
    CHECK_EQ(results[4].violations.size(), 1u);  // .txt +500
    CHECK_EQ(results[4].violations[0].key, std::string(".txt"));
    CHECK_EQ(results[5].violations.size(), 1u);  // bin +5% exactly passes; doc +500% fails
    CHECK_EQ(results[5].violations[0].key, std::string("doc"));
    CHECK(any_violation(results));
}

// ---------------------------------------------------------------------------------------------
// Inventory on real directories

TEST(scan_lists_files_with_sizes_and_ignores_empty_directories) {
    TempDir t;
    make_file(t / "bin/app.exe", 4096);
    make_file(t / "bin/x64/core.dll", 100);
    make_file(t / "empty.txt", 0);
    fs::create_directories(t / "empty-dir/nested");
    const Inventory inv = scan(t.path());
    CHECK_EQ(inv.files, 3u);
    CHECK_EQ(inv.bytes, 4196u);
    CHECK(inv.problems.empty());
    CHECK_EQ(inv.entries.size(), 3u);
    CHECK_EQ(inv.entries[0].path, std::string("bin/app.exe"));
    CHECK_EQ(inv.entries[1].path, std::string("bin/x64/core.dll"));
    CHECK_EQ(inv.entries[2].path, std::string("empty.txt"));
}

TEST(scan_handles_unicode_names) {
    TempDir t;
    const std::string names[] = {str(u8"resurssit/\u00e4\u00e4ni.pak"), str(u8"\u65e5\u672c\u8a9e/\u30d5\u30a1\u30a4\u30eb.bin"),
                                 "with space/a b.txt", str(u8"emoji/\U0001F600.png")};
    for (const auto& n : names) make_file(t / n, 7);
    const Inventory inv = scan(t.path());
    CHECK_EQ(inv.files, 4u);
    std::vector<std::string> got;
    for (const auto& e : inv.entries) got.push_back(e.path);
    std::vector<std::string> expected(std::begin(names), std::end(names));
    std::sort(expected.begin(), expected.end());
    CHECK(got == expected);
}

TEST(scan_does_not_follow_symbolic_links) {
    TempDir outside;
    make_file(outside / "huge.bin", 1u << 20);
    TempDir t;
    make_file(t / "real/file.bin", 10);
    const bool dir_link = try_symlink(outside.path(), t / "escape", true);
    const bool file_link = try_symlink(outside / "huge.bin", t / "huge-link.bin", false);
    const bool inner_link = try_symlink(t / "real", t / "alias", true);
    const bool loop = try_symlink(t / "loop", t / "loop", true);
    if (!dir_link || !file_link) throw Skip("symbolic links are not available");
    const Inventory inv = scan(t.path());
    CHECK_EQ(inv.files, 1u);
    CHECK_EQ(inv.bytes, 10u);
    for (const auto& e : inv.entries) {
        if (e.path == "escape" || e.path == "huge-link.bin" || e.path == "alias" || e.path == "loop") {
            CHECK(e.kind == EntryKind::symlink);
            CHECK_EQ(e.size, 0u);
        }
        CHECK(e.path.rfind("escape/", 0) != 0);
        CHECK(e.path.rfind("alias/", 0) != 0);
    }
    CHECK_EQ(inv.symlinks, static_cast<std::uint64_t>(2 + (inner_link ? 1 : 0) + (loop ? 1 : 0)));
}

TEST(scan_reports_inaccessible_directories_and_continues) {
#ifdef _WIN32
    throw Skip("permission test is POSIX-only");
#else
    TempDir t;
    make_file(t / "ok/a.bin", 5);
    make_file(t / "locked/secret.bin", 5);
    fs::permissions(t / "locked", fs::perms::none, fs::perm_options::replace);
    std::error_code ec;
    { const fs::directory_iterator probe(t / "locked", ec); }
    if (!ec) throw Skip("running with privileges that ignore permissions");
    const Inventory inv = scan(t.path());
    CHECK_EQ(inv.files, 1u);
    CHECK_EQ(inv.problems.size(), 1u);
    if (!inv.problems.empty()) {
        CHECK_EQ(inv.problems[0].path, std::string("locked"));
        CHECK_EQ(inv.problems[0].message, std::string("permission denied"));
        CHECK(inv.problems[0].message.find(t.path().string()) == std::string::npos);
    }
#endif
}

TEST(scan_handles_deep_and_wide_trees_without_recursion) {
    TempDir t;
#ifdef _WIN32
    const int depth = 40;  // stays below MAX_PATH with the temporary directory prefix
#else
    const int depth = 300;
#endif
    std::string rel;
    for (int i = 0; i < depth; ++i) rel += "d/";
    make_file(t / (rel + "leaf.bin"), 1);
    for (int i = 0; i < 3000; ++i) make_file(t / ("wide/f" + std::to_string(i) + ".o"), static_cast<std::uint64_t>(i));
    const Inventory inv = scan(t.path());
    CHECK_EQ(inv.files, 3001u);
    CHECK_EQ(inv.bytes, 1u + 3000u * 2999u / 2u);
    CHECK(inv.problems.empty());
    CHECK(std::is_sorted(inv.entries.begin(), inv.entries.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; }));
}

TEST(scan_reports_sizes_above_4_gib) {
#ifdef _WIN32
    throw Skip("NTFS allocates the full size; tested on POSIX file systems with sparse files");
#else
    TempDir t;
    const std::uint64_t size = 5ull * 1024 * 1024 * 1024 + 3;
    std::error_code ec;
    make_file(t / "big.bin", 0);
    fs::resize_file(t / "big.bin", size, ec);
    if (ec) throw Skip("file system does not support large sparse files");
    const Inventory inv = scan(t.path());
    CHECK_EQ(inv.bytes, size);
#endif
}

TEST(scan_enforces_entry_limit_and_rejects_non_directories) {
    TempDir t;
    for (int i = 0; i < 5; ++i) make_file(t / ("f" + std::to_string(i)), 1);
    ScanOptions options;
    options.max_entries = 4;
    bool threw = false;
    try {
        scan(t.path(), options);
    } catch (const ScanError& e) {
        threw = std::string(e.what()).find("more than 4 entries") != std::string::npos;
    }
    CHECK(threw);
    threw = false;
    try {
        scan(t / "f0");
    } catch (const ScanError& e) {
        threw = std::string(e.what()) == "is not a directory";
    }
    CHECK(threw);
    threw = false;
    try {
        scan(t / "missing");
    } catch (const ScanError&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(scan_never_opens_files) {
#ifdef _WIN32
    throw Skip("POSIX-only: relies on unreadable file permissions");
#else
    TempDir t;
    make_file(t / "unreadable.bin", 123);
    fs::permissions(t / "unreadable.bin", fs::perms::none, fs::perm_options::replace);
    const Inventory inv = scan(t.path());
    CHECK_EQ(inv.files, 1u);
    CHECK_EQ(inv.bytes, 123u);
    CHECK(inv.problems.empty());
#endif
}

// ---------------------------------------------------------------------------------------------
// Reports

TEST(reports_are_deterministic_and_escape_names) {
    const Inventory a = inv_of({{"bin/app.exe", EntryKind::file, 1000}, {"x\x1b[31m.txt", EntryKind::file, 5}});
    const Inventory b = inv_of({{"bin/app.exe", EntryKind::file, 2000}, {"bin/bad\xff.dll", EntryKind::file, 5}});
    const DiffResult d = compare(a, b, 1);
    ReportInput in;
    in.old_label = "old";
    in.new_label = "new";
    in.old_inv = &a;
    in.new_inv = &b;
    in.diff = &d;
    in.thresholds = evaluate_thresholds(d, {{Scope::file, limit("50%")}});
    const std::string text = render_text(in);
    CHECK_EQ(text, render_text(in));
    CHECK(text.find('\x1b') == std::string::npos);
    CHECK(text.find("x\\u{001b}[31m.txt") != std::string::npos);
    CHECK(text.find("bin/bad\\xff.dll") != std::string::npos);
    CHECK(text.find("EXCEEDED (1)") != std::string::npos);
    CHECK(text.find("not a measurement of runtime memory") != std::string::npos);
    const std::string json = render_json(in);
    CHECK_EQ(json, render_json(in));
    CHECK(json.find("\"path\": \"x\\u001b[31m.txt\"") != std::string::npos);
    CHECK(json.find("\"path\": \"bin/bad\\\\xff.dll\"") != std::string::npos);
    CHECK(json.find("\"thresholdExceeded\": true") != std::string::npos);
    CHECK(json.find("\"schemaVersion\": \"1.0\"") != std::string::npos);
}

TEST(reports_list_inaccessible_entries) {
    Inventory a = inv_of({{"a.bin", EntryKind::file, 1}});
    a.problems.push_back({"locked", "permission denied"});
    const Inventory b = inv_of({{"a.bin", EntryKind::file, 1}});
    const DiffResult d = compare(a, b, 1);
    ReportInput in;
    in.old_label = "old";
    in.new_label = "new";
    in.old_inv = &a;
    in.new_inv = &b;
    in.diff = &d;
    CHECK(!complete(in));
    CHECK(render_text(in).find("Incomplete: some entries could not be read") != std::string::npos);
    CHECK(render_json(in).find("{\"side\": \"old\", \"path\": \"locked\", \"message\": \"permission denied\"}") != std::string::npos);
    CHECK(render_json(in).find("\"complete\": false") != std::string::npos);
}

int main() {
    int skipped = 0;
    for (const auto& t : registry()) {
        g_current = t.name;
        const int before = g_failures;
        try {
            t.fn();
        } catch (const Skip& s) {
            ++skipped;
            std::cout << "SKIP " << t.name << ": " << s.why() << "\n";
            continue;
        } catch (const std::exception& e) {
            fail(__FILE__, __LINE__, std::string("unexpected exception: ") + e.what());
        }
        std::cout << (g_failures == before ? "ok   " : "FAIL ") << t.name << "\n";
    }
    std::cout << registry().size() << " tests, " << g_failures << " failed checks, " << skipped << " skipped\n";
    return g_failures == 0 ? 0 : 1;
}
