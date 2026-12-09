#include "report.hpp"

#include <algorithm>
#include <sstream>
#include <stdexcept>

#include "pattern.hpp"
#include "u128.hpp"

namespace bfd {

const char* scope_name(Scope s) {
    switch (s) {
        case Scope::total: return "total";
        case Scope::file: return "file";
        case Scope::extension: return "extension";
        case Scope::directory: return "directory";
        case Scope::pattern: return "pattern";
        case Scope::pattern_file: return "pattern-file";
    }
    return "total";
}

namespace {

PathPattern compile_pattern(const std::string& text) {
    std::string error;
    auto p = PathPattern::parse(text, error);
    if (!p) throw std::invalid_argument("invalid pattern \"" + display_safe(text) + "\": " + error);
    return std::move(*p);
}

bool is_pattern_scope(Scope s) { return s == Scope::pattern || s == Scope::pattern_file; }

Violation violation(const std::string& key, std::uint64_t old_size, std::uint64_t new_size, const Delta& d,
                    const std::optional<Percent>& p) {
    return Violation{key, old_size, new_size, d, p};
}

void check_groups(const std::vector<Aggregate>& groups, const Limit& limit, std::vector<Violation>& out) {
    for (const auto& g : groups) {
        if (exceeds(limit, g.old_size, g.delta)) out.push_back(violation(g.key, g.old_size, g.new_size, g.delta, g.percent));
    }
}

std::string pad_right(const std::string& s, std::size_t width) {
    return s.size() >= width ? s : s + std::string(width - s.size(), ' ');
}

std::string pad_left(const std::string& s, std::size_t width) {
    return s.size() >= width ? s : std::string(width - s.size(), ' ') + s;
}

std::string plural(std::uint64_t n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

std::string change_percent_text(const FileChange& c) {
    if (c.status == ChangeStatus::added) return "added";
    if (c.status == ChangeStatus::removed) return "removed";
    return percent_text(c.percent);
}

std::string group_percent_text(const Aggregate& a) {
    if (a.old_entries == 0 && a.new_entries > 0) return "new";
    if (a.new_entries == 0 && a.old_entries > 0) return "removed";
    if (!a.percent) return a.delta.is_zero() ? "0.00%" : "new";
    return percent_text(a.percent);
}

void render_table(std::ostringstream& os, const std::string& title, const std::vector<Aggregate>& groups) {
    os << "\n" << title << "\n";
    std::vector<std::vector<std::string>> rows;
    rows.push_back({"", "old", "new", "change", "", "+added -removed ~changed"});
    for (const auto& g : groups) {
        if (g.delta.is_zero() && g.counts.added == 0 && g.counts.removed == 0 && g.counts.changed == 0) continue;
        rows.push_back({display_safe(g.key), human_size(g.old_size), human_size(g.new_size), human_delta(g.delta),
                        group_percent_text(g),
                        "+" + std::to_string(g.counts.added) + " -" + std::to_string(g.counts.removed) + " ~" +
                            std::to_string(g.counts.changed)});
    }
    if (rows.size() == 1) {
        os << "  (no changes)\n";
        return;
    }
    std::vector<std::size_t> width(rows[0].size(), 0);
    for (const auto& r : rows) {
        for (std::size_t k = 0; k < r.size(); ++k) width[k] = std::max(width[k], r[k].size());
    }
    for (const auto& r : rows) {
        std::string line = "  " + pad_right(r[0], width[0]);
        for (std::size_t k = 1; k + 1 < r.size(); ++k) line += "  " + pad_left(r[k], width[k]);
        line += "  " + r.back();
        while (!line.empty() && line.back() == ' ') line.pop_back();
        os << line << "\n";
    }
}

std::string json_counts(const Counts& c) {
    return "{\"added\": " + std::to_string(c.added) + ", \"removed\": " + std::to_string(c.removed) +
           ", \"changed\": " + std::to_string(c.changed) + ", \"unchanged\": " + std::to_string(c.unchanged) + "}";
}

std::string json_aggregate(const Aggregate& a, const char* key_name) {
    return std::string("{\"") + key_name + "\": " + json_string(a.key) + ", \"oldBytes\": " + std::to_string(a.old_size) +
           ", \"newBytes\": " + std::to_string(a.new_size) + ", \"deltaBytes\": " + delta_json(a.delta) +
           ", \"percent\": " + percent_json(a.percent) + ", \"oldEntries\": " + std::to_string(a.old_entries) +
           ", \"newEntries\": " + std::to_string(a.new_entries) + ", \"counts\": " + json_counts(a.counts) + "}";
}

std::string json_inventory(const std::string& label, const Inventory& inv) {
    return "{\"label\": " + json_string(label) + ", \"files\": " + std::to_string(inv.files) +
           ", \"symlinks\": " + std::to_string(inv.symlinks) + ", \"otherEntries\": " + std::to_string(inv.others) +
           ", \"bytes\": " + std::to_string(inv.bytes) + ", \"inaccessible\": " + std::to_string(inv.problems.size()) + "}";
}

std::string json_kind(const std::optional<EntryKind>& k) {
    return k ? json_string(kind_name(*k)) : "null";
}

/// "total increase <= 10%", "pattern \"bin/*.dll\" increase <= 10% (budget line 7)".
std::string threshold_title(const Threshold& t) {
    std::string s = scope_name(t.scope);
    if (is_pattern_scope(t.scope)) s += " \"" + display_safe(t.pattern) + "\"";
    s += " increase <= " + display_safe(t.limit.text);
    if (t.budget_line > 0) s += " (budget line " + std::to_string(t.budget_line) + ")";
    return s;
}

/// "+50 B (+3.33%)" or "+200 B (no previous size)".
std::string change_text(const Violation& v) {
    return human_delta(v.delta) + " (" + (v.percent ? percent_text(v.percent) : std::string("no previous size")) + ")";
}

/// What a budget-file rule passed with, so a reader can see the headroom and what was not checked.
std::string budget_ok_details(const ThresholdResult& r) {
    if (is_pattern_scope(r.threshold.scope) && r.matched == 0) return " (no matching entries on either side; check the pattern)";
    std::vector<std::string> parts;
    if (is_pattern_scope(r.threshold.scope)) parts.push_back(plural(r.matched, "matching entry", "matching entries"));
    if (r.measured) {
        parts.push_back(change_text(*r.measured) + ", " + human_size(r.measured->old_size) + " -> " +
                        human_size(r.measured->new_size));
    }
    if (r.not_checked > 0) {
        parts.push_back(r.measured ? std::string("percentage not applicable without a previous size")
                                   : plural(r.not_checked, "increase", "increases") + " without a previous size not checked");
    }
    std::string s;
    for (const auto& p : parts) s += (s.empty() ? "" : "; ") + p;
    return s.empty() ? s : " (" + s + ")";
}

/// The largest increase over `old_size` that a limit allows, or empty when it does not fit in
/// 64 bits (then no 64-bit increase can exceed it). Percentages: floor(old * pct / 100%), exactly.
std::optional<std::uint64_t> allowed_increase(const Limit& limit, std::uint64_t old_size) {
    if (!limit.is_percent) return limit.bytes;
    std::uint64_t q = 0;
    std::uint64_t r = 0;
    if (!divmod(mul64(limit.percent_hundredths, old_size), 10000, q, r)) return std::nullopt;
    return q;
}

/// "+1.0 MiB (+16.67%), 6291456 -> 7340033 bytes, over the limit by 1 B (1 byte)".
std::string budget_violation_details(const Limit& limit, const Violation& v) {
    std::string s = change_text(v) + ", " + std::to_string(v.old_size) + " -> " + std::to_string(v.new_size) + " bytes";
    const auto allowed = allowed_increase(limit, v.old_size);
    if (allowed && !v.delta.negative && v.delta.magnitude > *allowed) {
        const std::uint64_t over = v.delta.magnitude - *allowed;
        s += ", over the limit by " + human_size(over) + " (" + plural(over, "byte", "bytes") + ")";
    }
    return s;
}

}  // namespace

std::vector<ThresholdResult> evaluate_thresholds(const DiffResult& diff, const std::vector<Threshold>& thresholds) {
    std::vector<ThresholdResult> results;
    for (const auto& t : thresholds) {
        ThresholdResult r;
        r.threshold = t;
        // A percentage limit cannot check an increase over a zero baseline; count those.
        auto note_unchecked = [&](std::uint64_t old_size, const Delta& d) {
            if (t.limit.is_percent && old_size == 0 && d.is_increase()) ++r.not_checked;
        };
        switch (t.scope) {
            case Scope::total:
                r.measured = violation("total", diff.total.old_size, diff.total.new_size, diff.total.delta, diff.total.percent);
                note_unchecked(diff.total.old_size, diff.total.delta);
                if (exceeds(t.limit, diff.total.old_size, diff.total.delta)) r.violations.push_back(*r.measured);
                break;
            case Scope::file:
            case Scope::pattern_file: {
                std::optional<PathPattern> pattern;
                if (t.scope == Scope::pattern_file) pattern = compile_pattern(t.pattern);
                for (const auto& c : diff.changes) {
                    if (pattern) {
                        if (!pattern->matches(c.path)) continue;
                        ++r.matched;
                    }
                    if (c.status == ChangeStatus::unchanged || c.status == ChangeStatus::removed) continue;
                    note_unchecked(c.old_size, c.delta);
                    if (exceeds(t.limit, c.old_size, c.delta)) r.violations.push_back(violation(c.path, c.old_size, c.new_size, c.delta, c.percent));
                }
                break;
            }
            case Scope::extension:
            case Scope::directory: {
                const auto& groups = t.scope == Scope::extension ? diff.by_extension : diff.by_directory;
                for (const auto& g : groups) note_unchecked(g.old_size, g.delta);
                check_groups(groups, t.limit, r.violations);
                break;
            }
            case Scope::pattern: {
                const PathPattern pattern = compile_pattern(t.pattern);
                std::uint64_t old_sum = 0;
                std::uint64_t new_sum = 0;
                for (const auto& c : diff.changes) {
                    if (!pattern.matches(c.path)) continue;
                    ++r.matched;
                    if (!checked_add(old_sum, c.old_size) || !checked_add(new_sum, c.new_size)) {
                        throw std::overflow_error("the sizes of the entries matching pattern \"" + display_safe(t.pattern) +
                                                  "\" add up to more than 18446744073709551615 bytes");
                    }
                }
                const Delta d = Delta::between(old_sum, new_sum);
                r.measured = violation(t.pattern, old_sum, new_sum, d, percent_change(old_sum, new_sum));
                note_unchecked(old_sum, d);
                if (exceeds(t.limit, old_sum, d)) r.violations.push_back(*r.measured);
                break;
            }
        }
        results.push_back(std::move(r));
    }
    return results;
}

bool any_violation(const std::vector<ThresholdResult>& results) {
    return std::any_of(results.begin(), results.end(), [](const auto& r) { return !r.violations.empty(); });
}

bool complete(const ReportInput& in) {
    return in.old_inv->problems.empty() && in.new_inv->problems.empty();
}

std::string render_text(const ReportInput& in) {
    const DiffResult& d = *in.diff;
    std::ostringstream os;
    os << "build-footprint-diff " << kVersion << "\n";
    auto side = [&](const std::string& label, const Inventory& inv) {
        os << display_safe(label) << ": " << plural(inv.files, "file", "files") << ", " << human_size(inv.bytes) << " ("
           << inv.bytes << " bytes)";
        if (inv.symlinks > 0) os << ", " << plural(inv.symlinks, "symbolic link", "symbolic links");
        if (inv.others > 0) os << ", " << plural(inv.others, "special file", "special files");
        os << "\n";
    };
    side(in.old_label, *in.old_inv);
    side(in.new_label, *in.new_inv);
    os << "Total change: " << human_delta(d.total.delta) << " (" << percent_text(d.total.percent) << ", "
       << delta_json(d.total.delta) << " bytes)\n";
    os << "Entries: " << d.total.counts.added << " added, " << d.total.counts.removed << " removed, "
       << d.total.counts.changed << " size-changed, " << d.total.counts.unchanged << " unchanged\n";

    render_table(os, "By extension:", d.by_extension);
    render_table(os, "By directory (depth " + std::to_string(d.directory_depth) + "):", d.by_directory);

    std::vector<const FileChange*> changed;
    for (const auto& c : d.changes) {
        if (c.status != ChangeStatus::unchanged) changed.push_back(&c);
    }
    std::stable_sort(changed.begin(), changed.end(), [](const FileChange* a, const FileChange* b) {
        if (a->delta.magnitude != b->delta.magnitude) return a->delta.magnitude > b->delta.magnitude;
        return a->path < b->path;
    });
    os << "\nLargest changes";
    if (changed.size() > in.top) os << " (top " << in.top << " of " << changed.size() << ")";
    os << ":\n";
    if (changed.empty()) os << "  (no changes)\n";
    std::size_t delta_width = 0;
    std::size_t pct_width = 0;
    for (std::size_t k = 0; k < changed.size() && k < in.top; ++k) {
        delta_width = std::max(delta_width, human_delta(changed[k]->delta).size());
        pct_width = std::max(pct_width, change_percent_text(*changed[k]).size());
    }
    for (std::size_t k = 0; k < changed.size() && k < in.top; ++k) {
        const FileChange& c = *changed[k];
        std::string note;
        if (c.status == ChangeStatus::type_changed) {
            note = std::string(" (") + kind_name(*c.old_kind) + " -> " + kind_name(*c.new_kind) + ")";
        } else if ((c.old_kind && *c.old_kind != EntryKind::file) || (c.new_kind && *c.new_kind != EntryKind::file)) {
            note = std::string(" (") + kind_name(c.new_kind ? *c.new_kind : *c.old_kind) + ")";
        }
        os << "  " << pad_left(human_delta(c.delta), delta_width) << "  " << pad_left(change_percent_text(c), pct_width)
           << "  " << display_safe(c.path) << note << "\n";
    }

    if (!in.thresholds.empty()) {
        os << "\nThresholds";
        if (!in.budget_name.empty()) os << " (budget file " << display_safe(in.budget_name) << ")";
        os << ":\n";
        std::uint64_t budget_rules = 0;
        std::uint64_t budget_exceeded = 0;
        for (const auto& r : in.thresholds) {
            const bool budget = r.threshold.budget_line > 0;
            if (budget) {
                ++budget_rules;
                if (!r.violations.empty()) ++budget_exceeded;
            }
            if (!budget) {
                // Command-line thresholds keep the 0.1.0 layout.
                os << "  " << scope_name(r.threshold.scope) << " increase <= " << display_safe(r.threshold.limit.text) << ": ";
            } else {
                os << "  " << threshold_title(r.threshold) << ": ";
            }
            if (r.violations.empty()) {
                os << "ok" << (budget ? budget_ok_details(r) : std::string()) << "\n";
                continue;
            }
            os << "EXCEEDED (" << r.violations.size() << ")\n";
            for (std::size_t k = 0; k < r.violations.size() && k < in.top; ++k) {
                const Violation& v = r.violations[k];
                if (!budget) {
                    os << "    " << display_safe(v.key) << ": " << change_text(v) << "\n";
                    continue;
                }
                const std::string key = r.threshold.scope == Scope::pattern
                                            ? plural(r.matched, "matching entry", "matching entries")
                                            : display_safe(v.key);
                os << "    " << key << ": " << budget_violation_details(r.threshold.limit, v) << "\n";
            }
            if (r.violations.size() > in.top) os << "    ... and " << (r.violations.size() - in.top) << " more\n";
            if (budget && r.not_checked > 0 && r.threshold.scope != Scope::total && r.threshold.scope != Scope::pattern) {
                os << "    (" << plural(r.not_checked, "increase", "increases") << " without a previous size not checked)\n";
            }
        }
        if (budget_rules > 0) {
            os << "  Budget: ";
            if (budget_exceeded == 0) {
                os << "passed (" << plural(budget_rules, "limit", "limits") << ")\n";
            } else {
                os << "FAILED (" << budget_exceeded << " of " << plural(budget_rules, "limit", "limits") << " exceeded)\n";
            }
        }
    }

    const auto problems = [&](const std::string& label, const Inventory& inv) {
        for (const auto& p : inv.problems) os << "  " << display_safe(label) << ": " << display_safe(p.path) << ": " << p.message << "\n";
    };
    if (!complete(in)) {
        os << "\nIncomplete: some entries could not be read and are not counted:\n";
        problems(in.old_label, *in.old_inv);
        problems(in.new_label, *in.new_inv);
    }
    os << "\nSizes are logical file sizes on disk from directory metadata; files were not opened."
          " This is not a measurement of runtime memory use.\n";
    return os.str();
}

std::string render_json(const ReportInput& in) {
    const DiffResult& d = *in.diff;
    std::ostringstream os;
    os << "{\n";
    const bool budget = !in.budget_name.empty() || std::any_of(in.thresholds.begin(), in.thresholds.end(), [](const auto& r) {
                            return r.threshold.budget_line > 0;
                        });
    os << "  \"schemaVersion\": " << json_string(budget ? kBudgetReportSchemaVersion : kReportSchemaVersion) << ",\n";
    os << "  \"tool\": {\"name\": \"build-footprint-diff\", \"version\": " << json_string(kVersion) << "},\n";
    os << "  \"old\": " << json_inventory(in.old_label, *in.old_inv) << ",\n";
    os << "  \"new\": " << json_inventory(in.new_label, *in.new_inv) << ",\n";
    os << "  \"total\": " << json_aggregate(d.total, "key") << ",\n";
    os << "  \"changes\": [";
    bool first = true;
    for (const auto& c : d.changes) {
        if (c.status == ChangeStatus::unchanged) continue;
        os << (first ? "\n" : ",\n");
        first = false;
        os << "    {\"path\": " << json_string(c.path) << ", \"status\": " << json_string(status_name(c.status))
           << ", \"oldKind\": " << json_kind(c.old_kind) << ", \"newKind\": " << json_kind(c.new_kind)
           << ", \"oldBytes\": " << (c.old_kind ? std::to_string(c.old_size) : "null")
           << ", \"newBytes\": " << (c.new_kind ? std::to_string(c.new_size) : "null")
           << ", \"deltaBytes\": " << delta_json(c.delta) << ", \"percent\": " << percent_json(c.percent) << "}";
    }
    os << (first ? "],\n" : "\n  ],\n");
    auto groups = [&](const char* name, const std::vector<Aggregate>& list, const char* key_name, bool last) {
        os << "  \"" << name << "\": [";
        for (std::size_t k = 0; k < list.size(); ++k) os << (k == 0 ? "\n" : ",\n") << "    " << json_aggregate(list[k], key_name);
        os << (list.empty() ? "]" : "\n  ]") << (last ? "\n" : ",\n");
    };
    groups("byExtension", d.by_extension, "extension", false);
    os << "  \"directoryDepth\": " << d.directory_depth << ",\n";
    groups("byDirectory", d.by_directory, "directory", false);
    if (!in.budget_name.empty()) os << "  \"budgetFile\": " << json_string(in.budget_name) << ",\n";
    const auto json_violation = [](const Violation& x) {
        return "{\"key\": " + json_string(x.key) + ", \"oldBytes\": " + std::to_string(x.old_size) +
               ", \"newBytes\": " + std::to_string(x.new_size) + ", \"deltaBytes\": " + delta_json(x.delta) +
               ", \"percent\": " + percent_json(x.percent) + "}";
    };
    os << "  \"thresholds\": [";
    for (std::size_t k = 0; k < in.thresholds.size(); ++k) {
        const auto& r = in.thresholds[k];
        const Threshold& t = r.threshold;
        os << (k == 0 ? "\n" : ",\n") << "    {\"scope\": " << json_string(scope_name(t.scope));
        // Schema 1.1 fields appear only on limits from a budget file.
        if (is_pattern_scope(t.scope)) os << ", \"pattern\": " << json_string(t.pattern);
        os << ", \"limit\": " << json_string(t.limit.text) << ", \"limitType\": "
           << json_string(t.limit.is_percent ? "percent" : "bytes");
        if (t.budget_line > 0) os << ", \"budgetLine\": " << t.budget_line;
        os << ", \"exceeded\": " << (r.violations.empty() ? "false" : "true");
        if (t.budget_line > 0) {
            if (is_pattern_scope(t.scope)) os << ", \"matchedEntries\": " << r.matched;
            os << ", \"notChecked\": " << r.not_checked;
            if (r.measured) os << ", \"measured\": " << json_violation(*r.measured);
        }
        os << ", \"violations\": [";
        for (std::size_t v = 0; v < r.violations.size(); ++v) os << (v == 0 ? "" : ", ") << json_violation(r.violations[v]);
        os << "]}";
    }
    os << (in.thresholds.empty() ? "],\n" : "\n  ],\n");
    os << "  \"inaccessible\": [";
    first = true;
    for (const auto* side : {in.old_inv, in.new_inv}) {
        const std::string& label = side == in.old_inv ? in.old_label : in.new_label;
        for (const auto& p : side->problems) {
            os << (first ? "\n" : ",\n") << "    {\"side\": " << json_string(label) << ", \"path\": " << json_string(p.path)
               << ", \"message\": " << json_string(p.message) << "}";
            first = false;
        }
    }
    os << (first ? "],\n" : "\n  ],\n");
    os << "  \"result\": {\"complete\": " << (complete(in) ? "true" : "false")
       << ", \"thresholdExceeded\": " << (any_violation(in.thresholds) ? "true" : "false") << "}\n";
    os << "}\n";
    return os.str();
}

}  // namespace bfd
