// build-footprint-diff: compares two build-output directories by file size.
#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "budget.hpp"
#include "diff.hpp"
#include "inventory.hpp"
#include "report.hpp"
#include "text.hpp"

namespace fs = std::filesystem;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitThreshold = 1;
constexpr int kExitUsage = 2;
constexpr int kExitIncomplete = 3;

const char* const kUsageBody =
    "Compares two build-output directories: added, removed and size-changed files, grouped by\n"
    "extension and directory. Read-only: files are never opened, executed or loaded, and symbolic\n"
    "links are never followed.\n"
    "\n"
    "Usage:\n"
    "  build-footprint-diff [options] <old-dir> <new-dir>\n"
    "\n"
    "Options:\n"
    "  --format <text|json>            Report format (default: text)\n"
    "  --depth <n>                     Directory grouping depth, 0-32 (default: 1)\n"
    "  --top <n>                       Largest changes listed in the text report (default: 20)\n"
    "  --old-label <text>              Name for the old directory in reports (default: old)\n"
    "  --new-label <text>              Name for the new directory in reports (default: new)\n"
    "  --max-total-increase <amount>   Fail when the total size grows by more than <amount>\n"
    "  --max-file-increase <amount>    Fail when any single file grows by more than <amount>\n"
    "  --max-extension-increase <amount>\n"
    "                                  Fail when any extension group grows by more than <amount>\n"
    "  --max-directory-increase <amount>\n"
    "                                  Fail when any directory group grows by more than <amount>\n"
    "  --budget <file>                 Read more limits, including limits for path patterns, from a\n"
    "                                  budget file (see docs/budgets.md)\n"
    "  --max-entries <n>               Refuse trees with more entries (default: 10000000)\n"
    "  --help, --version\n"
    "\n"
    "<amount> is a percentage (5%, 2.5%) or a size (1048576, 512KiB, 1.5MiB, 10MB). Limits can be\n"
    "repeated. A change equal to the limit passes. Percentages do not apply to new files or groups.\n"
    "\n"
    "Exit codes: 0 no threshold exceeded; 1 a threshold or budget limit was exceeded; 2 usage or\n"
    "input error, including an invalid budget file; 3 some entries could not be read (the report\n"
    "lists them) and no threshold was exceeded.\n";

struct Options {
    fs::path old_dir;
    fs::path new_dir;
    std::string old_label = "old";
    std::string new_label = "new";
    bool json = false;
    int depth = 1;
    std::size_t top = 20;
    std::uint64_t max_entries = 10'000'000;
    std::vector<bfd::Threshold> thresholds;
    std::optional<fs::path> budget;
};

struct UsageError {
    std::string message;
};

void write_out(const std::string& s) {
    std::fwrite(s.data(), 1, s.size(), stdout);
    std::fflush(stdout);
}

void write_err(const std::string& s) {
    std::fwrite(s.data(), 1, s.size(), stderr);
    std::fflush(stderr);
}

std::uint64_t parse_count(const std::string& flag, const std::string& value, std::uint64_t max) {
    if (value.empty() || value.size() > 19 || value.find_first_not_of("0123456789") != std::string::npos) {
        throw UsageError{flag + " needs a whole number"};
    }
    const std::uint64_t n = std::stoull(value);
    if (n > max) throw UsageError{flag + " must be at most " + std::to_string(max)};
    return n;
}

/// True when `inner` is `outer` or inside it (after resolving symbolic links).
bool contains(const fs::path& outer, const fs::path& inner) {
    std::error_code ec;
    const fs::path a = fs::weakly_canonical(outer, ec);
    if (ec) return false;
    const fs::path b = fs::weakly_canonical(inner, ec);
    if (ec) return false;
    const fs::path rel = b.lexically_relative(a);
    return !rel.empty() && *rel.begin() != "..";
}

Options parse_args(const std::vector<fs::path::string_type>& args, bool& help, bool& version) {
    Options o;
    std::vector<fs::path> positional;
    bool only_positional = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string arg = bfd::native_to_utf8(args[i]);
        if (only_positional || arg.empty() || arg[0] != '-' || arg == "-") {
            positional.emplace_back(args[i]);
            continue;
        }
        if (arg == "--") {
            only_positional = true;
            continue;
        }
        if (arg == "--help" || arg == "-h") {
            help = true;
            continue;
        }
        if (arg == "--version") {
            version = true;
            continue;
        }
        std::string flag = arg;
        std::optional<std::string> inline_value;
        if (const auto eq = arg.find('='); eq != std::string::npos && arg.rfind("--", 0) == 0) {
            flag = arg.substr(0, eq);
            inline_value = arg.substr(eq + 1);
        }
        auto value = [&]() -> std::string {
            if (inline_value) return *inline_value;
            if (i + 1 >= args.size()) throw UsageError{flag + " needs a value"};
            return bfd::native_to_utf8(args[++i]);
        };
        // A path value taken from the native argument, so no file name is lost in conversion.
        auto path_value = [&]() -> fs::path {
            if (inline_value) {
                const auto& native = args[i];
                return fs::path(native.substr(native.find(static_cast<fs::path::value_type>('=')) + 1));
            }
            if (i + 1 >= args.size()) throw UsageError{flag + " needs a value"};
            return fs::path(args[++i]);
        };
        auto add_threshold = [&](bfd::Scope scope) {
            std::string error;
            const auto limit = bfd::parse_limit(value(), error);
            if (!limit) throw UsageError{flag + ": " + error};
            o.thresholds.push_back({scope, *limit});
        };
        if (flag == "--format") {
            const std::string v = value();
            if (v != "text" && v != "json") throw UsageError{"--format must be text or json"};
            o.json = v == "json";
        } else if (flag == "--depth") {
            o.depth = static_cast<int>(parse_count(flag, value(), 32));
        } else if (flag == "--top") {
            o.top = static_cast<std::size_t>(parse_count(flag, value(), 1'000'000));
        } else if (flag == "--old-label") {
            o.old_label = value();
        } else if (flag == "--new-label") {
            o.new_label = value();
        } else if (flag == "--max-entries") {
            o.max_entries = parse_count(flag, value(), UINT64_MAX / 2);
        } else if (flag == "--budget") {
            if (o.budget) throw UsageError{"--budget can be given only once"};
            o.budget = path_value();
            if (o.budget->empty()) throw UsageError{"--budget needs a file name"};
        } else if (flag == "--max-total-increase") {
            add_threshold(bfd::Scope::total);
        } else if (flag == "--max-file-increase") {
            add_threshold(bfd::Scope::file);
        } else if (flag == "--max-extension-increase") {
            add_threshold(bfd::Scope::extension);
        } else if (flag == "--max-directory-increase") {
            add_threshold(bfd::Scope::directory);
        } else {
            throw UsageError{"unknown option " + bfd::display_safe(arg)};
        }
    }
    if (help || version) return o;
    if (positional.size() != 2) throw UsageError{"expected two directories: <old-dir> <new-dir>"};
    o.old_dir = positional[0];
    o.new_dir = positional[1];
    if (o.old_label.empty() || o.new_label.empty() || o.old_label.size() > 200 || o.new_label.size() > 200) {
        throw UsageError{"labels must be 1 to 200 bytes"};
    }
    if (o.old_label == o.new_label) throw UsageError{"--old-label and --new-label must differ"};
    return o;
}

int run(const std::vector<fs::path::string_type>& args) {
    bool help = false;
    bool version = false;
    Options o;
    try {
        o = parse_args(args, help, version);
    } catch (const UsageError& e) {
        write_err("build-footprint-diff: " + e.message + "\nRun \"build-footprint-diff --help\" for usage.\n");
        return kExitUsage;
    }
    if (help) {
        write_out(std::string("build-footprint-diff ") + bfd::kVersion + "\n" + kUsageBody);
        return kExitOk;
    }
    if (version) {
        write_out(std::string(bfd::kVersion) + "\n");
        return kExitOk;
    }
    // The budget file is read before the directories so that a broken budget fails fast.
    std::string budget_name;
    if (o.budget) {
        std::string error;
        const auto budget = bfd::load_budget(*o.budget, error);
        if (!budget) {
            write_err("build-footprint-diff: budget file " + bfd::display_safe(bfd::path_to_utf8(*o.budget)) + ": " + error +
                      "\nSee docs/budgets.md for the format.\n");
            return kExitUsage;
        }
        budget_name = budget->file_name;
        o.thresholds.insert(o.thresholds.end(), budget->thresholds.begin(), budget->thresholds.end());
    }
    if (contains(o.old_dir, o.new_dir) || contains(o.new_dir, o.old_dir)) {
        write_err("build-footprint-diff: the two directories must be separate (neither may contain the other)\n");
        return kExitUsage;
    }

    bfd::ScanOptions scan_options;
    scan_options.max_entries = o.max_entries;
    bfd::Inventory old_inv;
    bfd::Inventory new_inv;
    // Messages name the label, never the absolute path.
    for (auto* side : {&old_inv, &new_inv}) {
        const bool is_old = side == &old_inv;
        try {
            *side = bfd::scan(is_old ? o.old_dir : o.new_dir, scan_options);
        } catch (const bfd::ScanError& e) {
            write_err("build-footprint-diff: " + bfd::display_safe(is_old ? o.old_label : o.new_label) +
                      " directory " + e.what() + "\n");
            return kExitUsage;
        }
    }

    const bfd::DiffResult diff = bfd::compare(old_inv, new_inv, o.depth);
    bfd::ReportInput in;
    in.old_label = o.old_label;
    in.new_label = o.new_label;
    in.old_inv = &old_inv;
    in.new_inv = &new_inv;
    in.diff = &diff;
    try {
        in.thresholds = bfd::evaluate_thresholds(diff, o.thresholds);
    } catch (const std::overflow_error& e) {
        write_err(std::string("build-footprint-diff: ") + e.what() + "\n");
        return kExitUsage;
    }
    in.top = o.top;
    in.budget_name = budget_name;
    write_out(o.json ? bfd::render_json(in) : bfd::render_text(in));
    if (bfd::any_violation(in.thresholds)) return kExitThreshold;
    if (!bfd::complete(in)) return kExitIncomplete;
    return kExitOk;
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    // Binary mode: identical bytes (LF line endings, UTF-8) on every platform.
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
    std::vector<fs::path::string_type> args(argv + 1, argv + argc);
#else
int main(int argc, char** argv) {
    std::vector<fs::path::string_type> args(argv + 1, argv + argc);
#endif
    try {
        return run(args);
    } catch (const std::exception&) {
        write_err("build-footprint-diff: unexpected error\n");
        return kExitUsage;
    } catch (...) {
        write_err("build-footprint-diff: unexpected error\n");
        return kExitUsage;
    }
}
