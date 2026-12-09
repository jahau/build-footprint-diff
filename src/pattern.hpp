// Path patterns for budgets: a small, portable glob syntax matched against the relative paths
// that the inventory produces (UTF-8, forward slashes, case-sensitive).
//
//   *    any run of characters within one path segment (never "/")
//   ?    exactly one character (one UTF-8 code point) within one path segment
//   **   a whole segment: any number of directories ("bin/**/*.dll", "**/*.pdb"); at the end of a
//        pattern ("plugins/**") it matches everything below the directory
//
// Everything else matches itself byte for byte. Patterns always use "/" and are relative to the
// compared directories; Windows separators, drive letters, absolute paths, "." and ".." segments,
// character classes and braces are rejected with an explanation instead of silently matching
// nothing.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bfd {

class PathPattern {
public:
    static constexpr std::size_t kMaxLength = 4096;

    /// Validates and compiles a pattern. Returns an error message on failure.
    static std::optional<PathPattern> parse(std::string_view text, std::string& error);

    /// True when the relative path (as stored in an inventory entry) matches the whole pattern.
    bool matches(std::string_view path) const;

    const std::string& text() const { return text_; }

private:
    std::string text_;
    std::vector<std::string> segments_;  // "**" stands for any number of directories
};

}  // namespace bfd
