// Budget files: size-regression limits kept in a small, versioned text file instead of on the
// command line, including limits for path patterns. The format is documented in docs/budgets.md:
//
//   # build-footprint-diff budget
//   version = 1
//
//   max-total-increase = 5%
//   max-file-increase = 1MiB
//
//   [pattern "bin/**/*.dll"]
//   max-total-increase = 10%      # all matching entries together
//   max-file-increase = 256KiB    # each matching entry
//
// Parsing is strict: anything unknown or ambiguous is an error with a line number, never ignored.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "report.hpp"

namespace bfd {

inline constexpr std::uint64_t kMaxBudgetFileBytes = 1024 * 1024;
inline constexpr std::size_t kMaxBudgetLimits = 10000;

struct Budget {
    std::string file_name;               // last path component, UTF-8; used in reports
    std::vector<Threshold> thresholds;   // in file order, with budget_line set
};

/// Parses the text of a budget file. On failure returns nothing and sets `error` to a message
/// that starts with "line <n>: " when it concerns a particular line.
std::optional<std::vector<Threshold>> parse_budget(std::string_view text, std::string& error);

/// Reads (at most kMaxBudgetFileBytes) and parses a budget file. Only this file is opened.
std::optional<Budget> load_budget(const std::filesystem::path& path, std::string& error);

}  // namespace bfd
