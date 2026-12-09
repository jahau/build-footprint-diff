#include "pattern.hpp"

#include "text.hpp"

namespace bfd {

namespace {

/// Length of the UTF-8 sequence that starts at s[i], clipped to the end of the string. Bytes that
/// do not start a sequence count as one character, so matching always makes progress.
std::size_t char_length(std::string_view s, std::size_t i) {
    const auto b = static_cast<unsigned char>(s[i]);
    std::size_t len = 1;
    if ((b & 0xe0) == 0xc0) {
        len = 2;
    } else if ((b & 0xf0) == 0xe0) {
        len = 3;
    } else if ((b & 0xf8) == 0xf0) {
        len = 4;
    }
    return i + len <= s.size() ? len : s.size() - i;
}

/// Matches one path segment against one pattern segment with "*" and "?". Linear-time greedy
/// matching with a single backtrack point, so hostile patterns cannot cause exponential work.
bool match_segment(std::string_view pat, std::string_view name) {
    std::size_t p = 0;
    std::size_t s = 0;
    std::size_t star = std::string_view::npos;
    std::size_t mark = 0;
    while (s < name.size()) {
        if (p < pat.size() && pat[p] == '*') {
            star = p++;
            mark = s;
        } else if (p < pat.size() && pat[p] == '?') {
            ++p;
            s += char_length(name, s);
        } else if (p < pat.size() && pat[p] == name[s]) {
            ++p;
            ++s;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            mark += char_length(name, mark);
            s = mark;
        } else {
            return false;
        }
    }
    while (p < pat.size() && pat[p] == '*') ++p;
    return p == pat.size();
}

std::vector<std::string_view> split(std::string_view s) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t slash = s.find('/', start);
        if (slash == std::string_view::npos) {
            out.push_back(s.substr(start));
            return out;
        }
        out.push_back(s.substr(start, slash - start));
        start = slash + 1;
    }
}

}  // namespace

std::optional<PathPattern> PathPattern::parse(std::string_view text, std::string& error) {
    if (text.empty()) {
        error = "empty pattern";
        return std::nullopt;
    }
    if (text.size() > kMaxLength) {
        error = "pattern is longer than " + std::to_string(kMaxLength) + " bytes";
        return std::nullopt;
    }
    if (!is_valid_utf8(text)) {
        error = "pattern is not valid UTF-8";
        return std::nullopt;
    }
    for (const char c : text) {
        const auto b = static_cast<unsigned char>(c);
        if (b < 0x20 || b == 0x7f) {
            error = "pattern contains a control character";
            return std::nullopt;
        }
        if (c == '\\') {
            error = "use / as the path separator in patterns, on every platform (found \\)";
            return std::nullopt;
        }
        if (c == '[' || c == ']' || c == '{' || c == '}') {
            error = "character classes and braces ([...], {...}) are not supported; use ? or one pattern per alternative";
            return std::nullopt;
        }
    }
    if (text.front() == '/') {
        error = "patterns are relative to the compared directories; remove the leading /";
        return std::nullopt;
    }
    if (text.size() >= 2 && text[1] == ':' &&
        ((text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= 'a' && text[0] <= 'z'))) {
        error = "patterns are relative to the compared directories, not drive paths";
        return std::nullopt;
    }
    if (text.back() == '/') {
        error = "a pattern cannot end with /; use dir/** to match everything below a directory";
        return std::nullopt;
    }
    PathPattern p;
    p.text_ = std::string(text);
    for (const std::string_view seg : split(text)) {
        if (seg.empty()) {
            error = "empty path segment (//) in pattern";
            return std::nullopt;
        }
        if (seg == "." || seg == "..") {
            error = "\".\" and \"..\" segments are not supported in patterns";
            return std::nullopt;
        }
        if (seg != "**" && seg.find("**") != std::string_view::npos) {
            error = "** must be a whole path segment (for example bin/**/*.dll)";
            return std::nullopt;
        }
        p.segments_.emplace_back(seg);
    }
    return p;
}

bool PathPattern::matches(std::string_view path) const {
    const std::vector<std::string_view> parts = split(path);
    const std::size_t n = parts.size();
    // reach[j]: the pattern segments processed so far match the first j path segments.
    std::vector<char> reach(n + 1, 0);
    reach[0] = 1;
    for (std::size_t i = 0; i < segments_.size(); ++i) {
        const std::string& seg = segments_[i];
        std::vector<char> next(n + 1, 0);
        if (seg == "**") {
            // Zero or more segments; a trailing "**" needs at least one (everything below).
            const bool trailing = i + 1 == segments_.size();
            char any = 0;
            for (std::size_t j = 0; j <= n; ++j) {
                if (!trailing) any = static_cast<char>(any | reach[j]);
                next[j] = any;
                if (trailing) any = static_cast<char>(any | reach[j]);
            }
        } else {
            for (std::size_t j = 0; j < n; ++j) {
                if (reach[j] && match_segment(seg, parts[j])) next[j + 1] = 1;
            }
        }
        reach.swap(next);
    }
    return reach[n] != 0;
}

}  // namespace bfd
