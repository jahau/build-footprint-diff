// Size-regression thresholds and report rendering.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "diff.hpp"
#include "inventory.hpp"
#include "text.hpp"

namespace bfd {

inline constexpr const char* kVersion = "0.1.0";
/// JSON schema version. Reports without a budget file are unchanged schema 1.0; a budget file adds
/// the optional fields of schema 1.1 (see docs/output-format.md).
inline constexpr const char* kReportSchemaVersion = "1.0";
inline constexpr const char* kBudgetReportSchemaVersion = "1.1";

/// What a threshold limits. `pattern` limits the combined size of the entries matching a path
/// pattern; `pattern_file` limits each matching entry on its own. Pattern scopes come from a
/// budget file (see budget.hpp).
enum class Scope { total, file, extension, directory, pattern, pattern_file };

const char* scope_name(Scope s);

struct Threshold {
    Threshold() = default;
    Threshold(Scope s, Limit l, std::string pattern_text = {}, std::uint32_t line = 0)
        : scope(s), limit(std::move(l)), pattern(std::move(pattern_text)), budget_line(line) {}

    Scope scope = Scope::total;
    Limit limit;
    std::string pattern;            // pattern scopes only; validated by PathPattern::parse
    std::uint32_t budget_line = 0;  // line in the budget file; 0 for command-line options
};

struct Violation {
    std::string key;  // "total", a path, an extension, a directory or a pattern
    std::uint64_t old_size = 0;
    std::uint64_t new_size = 0;
    Delta delta;
    std::optional<Percent> percent;
};

struct ThresholdResult {
    Threshold threshold;
    std::vector<Violation> violations;  // sorted by key
    /// Total and pattern scopes: the measured change, whether or not it exceeded the limit.
    std::optional<Violation> measured;
    /// Pattern scopes: entries (of any kind, on either side) that match the pattern.
    std::uint64_t matched = 0;
    /// Percentage limits: increases that could not be checked because there was no previous size.
    std::uint64_t not_checked = 0;
};

/// Evaluates every threshold in order. Pattern sums use checked arithmetic and throw
/// std::overflow_error if they cannot be represented (impossible for real inventories, whose
/// totals fit in 64 bits, but kept as a guard for hand-built inputs).
std::vector<ThresholdResult> evaluate_thresholds(const DiffResult& diff, const std::vector<Threshold>& thresholds);

struct ReportInput {
    std::string old_label;
    std::string new_label;
    const Inventory* old_inv = nullptr;
    const Inventory* new_inv = nullptr;
    const DiffResult* diff = nullptr;
    std::vector<ThresholdResult> thresholds;
    std::size_t top = 20;      // largest changes listed in the text report
    std::string budget_name;   // file name of the budget file (no directories), empty without one
};

bool any_violation(const std::vector<ThresholdResult>& results);
bool complete(const ReportInput& in);

std::string render_text(const ReportInput& in);
std::string render_json(const ReportInput& in);

}  // namespace bfd
