#include "budget.hpp"

#include <fstream>
#include <system_error>

#include "pattern.hpp"
#include "text.hpp"

namespace fs = std::filesystem;

namespace bfd {

namespace {

constexpr const char* kTopLevelKeys = "max-total-increase, max-file-increase, max-extension-increase or max-directory-increase";

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

bool is_comment(std::string_view s) { return !s.empty() && (s.front() == '#' || s.front() == ';'); }

std::string in_quotes(std::string_view s) { return "\"" + display_safe(s) + "\""; }

/// Parses `[pattern "<glob>"]`, optionally followed by a comment. Returns the glob text.
std::optional<std::string> parse_header(std::string_view line, std::string& error) {
    std::string_view rest = trim(line.substr(1));
    const std::string_view word = rest.substr(0, rest.find_first_of(" \t\"]"));
    if (word != "pattern") {
        error = word.empty() ? "expected a section header like [pattern \"bin/*.dll\"]"
                             : "unknown section [" + display_safe(word) + "]; the only section is [pattern \"...\"]";
        return std::nullopt;
    }
    rest = trim(rest.substr(word.size()));
    if (rest.empty() || rest.front() != '"') {
        error = "the pattern must be in double quotes, like [pattern \"bin/*.dll\"]";
        return std::nullopt;
    }
    const std::size_t close = rest.find('"', 1);
    if (close == std::string_view::npos) {
        error = "the pattern has no closing double quote";
        return std::nullopt;
    }
    std::string glob(rest.substr(1, close - 1));
    rest = trim(rest.substr(close + 1));
    if (rest.empty() || rest.front() != ']') {
        error = "expected ] after the pattern";
        return std::nullopt;
    }
    rest = trim(rest.substr(1));
    if (!rest.empty() && !is_comment(rest)) {
        error = "unexpected text after ]";
        return std::nullopt;
    }
    return glob;
}

struct Section {
    std::string pattern;   // empty for the top level
    std::uint32_t line = 0;
    std::size_t limits = 0;
};

}  // namespace

std::optional<std::vector<Threshold>> parse_budget(std::string_view text, std::string& error) {
    if (text.size() > kMaxBudgetFileBytes) {
        error = "is larger than 1 MiB";
        return std::nullopt;
    }
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);  // UTF-8 byte order mark

    std::vector<Threshold> out;
    std::vector<Section> sections;  // pattern sections seen so far, for duplicate detection
    Section current;
    std::uint32_t version_line = 0;
    std::uint32_t line_no = 0;
    auto fail = [&](const std::string& message) {
        error = "line " + std::to_string(line_no) + ": " + message;
        return std::nullopt;
    };
    auto close_section = [&]() -> bool {
        if (!current.pattern.empty() && current.limits == 0) {
            error = "line " + std::to_string(current.line) + ": [pattern " + in_quotes(current.pattern) +
                    "] has no limits; add max-total-increase or max-file-increase";
            return false;
        }
        return true;
    };

    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t newline = text.find('\n', start);
        std::string_view raw = text.substr(start, newline == std::string_view::npos ? std::string_view::npos : newline - start);
        start = newline == std::string_view::npos ? text.size() + 1 : newline + 1;
        ++line_no;
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        if (!is_valid_utf8(raw)) return fail("not valid UTF-8");
        for (const char c : raw) {
            const auto b = static_cast<unsigned char>(c);
            if ((b < 0x20 && c != '\t') || b == 0x7f) return fail("contains a control character");
        }
        const std::string_view line = trim(raw);
        if (line.empty() || is_comment(line)) continue;

        if (line.front() == '[') {
            if (version_line == 0) return fail("the first setting must be \"version = 1\"");
            std::string header_error;
            const auto glob = parse_header(line, header_error);
            if (!glob) return fail(header_error);
            std::string pattern_error;
            if (!PathPattern::parse(*glob, pattern_error)) return fail("pattern " + in_quotes(*glob) + ": " + pattern_error);
            for (const auto& s : sections) {
                if (s.pattern == *glob) {
                    return fail("pattern " + in_quotes(*glob) + " is already defined on line " + std::to_string(s.line) +
                                "; put all its limits in one section");
                }
            }
            if (!close_section()) return std::nullopt;
            current = Section{*glob, line_no, 0};
            sections.push_back(current);
            continue;
        }

        const std::size_t eq = line.find('=');
        const std::string_view key = trim(line.substr(0, eq == std::string_view::npos ? 0 : eq));
        if (eq == std::string_view::npos || key.empty()) {
            return fail("expected \"setting = value\", a [pattern \"...\"] section or a # comment");
        }
        std::string_view value = line.substr(eq + 1);
        value = trim(value.substr(0, value.find_first_of("#;")));

        if (key == "version") {
            if (version_line != 0) return fail("version is already set on line " + std::to_string(version_line));
            if (value != "1") return fail("unsupported budget file version " + in_quotes(value) + "; this build supports version 1");
            version_line = line_no;
            continue;
        }
        if (version_line == 0) return fail("the first setting must be \"version = 1\"");

        const bool in_pattern = !current.pattern.empty();
        std::optional<Scope> scope;
        if (key == "max-total-increase") {
            scope = in_pattern ? Scope::pattern : Scope::total;
        } else if (key == "max-file-increase") {
            scope = in_pattern ? Scope::pattern_file : Scope::file;
        } else if (key == "max-extension-increase" || key == "max-directory-increase") {
            if (in_pattern) {
                return fail(std::string(key) + " cannot be used in a [pattern] section; use max-total-increase "
                                               "(all matching entries together) or max-file-increase (each matching entry)");
            }
            scope = key == "max-extension-increase" ? Scope::extension : Scope::directory;
        } else {
            return fail("unknown setting " + in_quotes(key) + "; expected " +
                        (in_pattern ? std::string("max-total-increase or max-file-increase") : std::string(kTopLevelKeys)));
        }
        if (value.empty()) return fail(std::string(key) + " needs an amount such as 5% or 1MiB");
        std::string limit_error;
        const auto limit = parse_limit(value, limit_error);
        if (!limit) return fail(std::string(key) + ": " + limit_error);
        if (out.size() >= kMaxBudgetLimits) return fail("too many limits (at most " + std::to_string(kMaxBudgetLimits) + ")");
        out.emplace_back(*scope, *limit, current.pattern, line_no);
        ++current.limits;
    }
    if (!close_section()) return std::nullopt;
    if (version_line == 0) {
        error = "missing \"version = 1\" (a budget file starts with its format version)";
        return std::nullopt;
    }
    if (out.empty()) {
        error = "defines no limits";
        return std::nullopt;
    }
    return out;
}

std::optional<Budget> load_budget(const fs::path& path, std::string& error) {
    std::error_code ec;
    const fs::file_status st = fs::status(path, ec);
    if (ec || !fs::exists(st)) {
        error = !fs::exists(st) ? "not found" : "cannot be read";
        return std::nullopt;
    }
    if (fs::is_directory(st)) {
        error = "is a directory, not a budget file";
        return std::nullopt;
    }
    if (!fs::is_regular_file(st)) {
        error = "is not a regular file";
        return std::nullopt;
    }
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        error = "cannot be read";
        return std::nullopt;
    }
    if (size > kMaxBudgetFileBytes) {
        error = "is larger than 1 MiB";
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot be opened";
        return std::nullopt;
    }
    // Read at most one byte more than the limit, in case the file grew after the size check.
    std::string text(static_cast<std::size_t>(kMaxBudgetFileBytes + 1), '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (in.bad()) {
        error = "cannot be read";
        return std::nullopt;
    }
    text.resize(static_cast<std::size_t>(in.gcount()));
    auto thresholds = parse_budget(text, error);
    if (!thresholds) return std::nullopt;
    Budget b;
    b.file_name = path_to_utf8(path.filename());
    b.thresholds = std::move(*thresholds);
    return b;
}

}  // namespace bfd
