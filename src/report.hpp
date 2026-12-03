// Size-regression thresholds and report rendering.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "diff.hpp"
#include "inventory.hpp"
#include "text.hpp"

namespace bfd {

inline constexpr const char* kVersion = "0.1.0";
inline constexpr const char* kReportSchemaVersion = "1.0";

enum class Scope { total, file, extension, directory };

const char* scope_name(Scope s);

struct Threshold {
    Scope scope = Scope::total;
    Limit limit;
};

struct Violation {
    std::string key;  // "total", a path, an extension or a directory
    std::uint64_t old_size = 0;
    std::uint64_t new_size = 0;
    Delta delta;
    std::optional<Percent> percent;
};

struct ThresholdResult {
    Threshold threshold;
    std::vector<Violation> violations;  // sorted by key
};

std::vector<ThresholdResult> evaluate_thresholds(const DiffResult& diff, const std::vector<Threshold>& thresholds);

struct ReportInput {
    std::string old_label;
    std::string new_label;
    const Inventory* old_inv = nullptr;
    const Inventory* new_inv = nullptr;
    const DiffResult* diff = nullptr;
    std::vector<ThresholdResult> thresholds;
    std::size_t top = 20;  // largest changes listed in the text report
};

bool any_violation(const std::vector<ThresholdResult>& results);
bool complete(const ReportInput& in);

std::string render_text(const ReportInput& in);
std::string render_json(const ReportInput& in);

}  // namespace bfd
