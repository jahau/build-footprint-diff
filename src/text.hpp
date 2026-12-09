// Text helpers: UTF-8 handling, escaping for terminals and JSON, size and percentage formatting,
// and parsing of threshold amounts. All formatting uses integer arithmetic so output is identical
// on every platform and standard library.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace bfd {

/// A signed difference between two 64-bit sizes, stored as sign and magnitude so that the full
/// range (-(2^64-1) .. 2^64-1) is representable.
struct Delta {
    bool negative = false;
    std::uint64_t magnitude = 0;

    static Delta between(std::uint64_t from, std::uint64_t to) {
        return to >= from ? Delta{false, to - from} : Delta{true, from - to};
    }
    bool is_zero() const { return magnitude == 0; }
    bool is_increase() const { return !negative && magnitude > 0; }
    friend bool operator==(const Delta&, const Delta&) = default;
};

/// A percentage change in hundredths of a percent (1234 = 12.34%), rounded half away from zero.
/// Empty when the old value is zero (the change has no finite percentage).
struct Percent {
    bool negative = false;
    std::uint64_t hundredths = 0;
    friend bool operator==(const Percent&, const Percent&) = default;
};

std::optional<Percent> percent_change(std::uint64_t from, std::uint64_t to);

/// Converts a path to UTF-8 with forward slashes. Bytes that are not valid UTF-8 (POSIX) and
/// unpaired UTF-16 surrogates (Windows) are kept visible as \xNN and \uDXXX escapes.
std::string path_to_utf8(const std::filesystem::path& p);

/// Converts native text (UTF-16 on Windows, bytes on POSIX) to UTF-8 with the same escapes as
/// path_to_utf8, without changing separators. Used for command-line arguments.
std::string native_to_utf8(const std::filesystem::path::string_type& native);

/// True when `s` is valid, shortest-form UTF-8 (no surrogates, nothing above U+10FFFF).
bool is_valid_utf8(std::string_view s);

/// Makes UTF-8 text safe to print: invalid bytes become \xNN; C0/C1 controls, DEL, line and
/// paragraph separators and bidirectional formatting characters become \u{XXXX}.
std::string display_safe(std::string_view utf8);

/// A JSON string literal (with quotes). Control, C1 and bidirectional characters are escaped as
/// \uXXXX; invalid UTF-8 bytes are written as the text \xNN.
std::string json_string(std::string_view utf8);

/// "0 B", "1023 B", "1.0 KiB", "812.4 MiB", ... (binary units, one decimal, rounded half up).
std::string human_size(std::uint64_t bytes);
/// "+1.2 MiB", "-512 B", "0 B".
std::string human_delta(const Delta& d);
/// "+3.21%", "-0.50%", "0.00%", or "new" when there is no finite percentage.
std::string percent_text(const std::optional<Percent>& p);
/// JSON number for a percentage with exactly two decimals ("3.21", "-0.50"), or "null".
std::string percent_json(const std::optional<Percent>& p);
/// Decimal signed integer text for a delta ("-123", "0", "456").
std::string delta_json(const Delta& d);

/// A size-regression limit: either an absolute number of bytes or a percentage (hundredths).
struct Limit {
    bool is_percent = false;
    std::uint64_t bytes = 0;
    std::uint64_t percent_hundredths = 0;
    std::string text;  // as given, without spaces, e.g. "5%" or "512KiB"
};

/// Parses "5%", "2.5%", "1048576", "512KiB", "1.5 MiB", "10MB", "2GiB". Units: B, KB/MB/GB/TB
/// (powers of 1000), KiB/MiB/GiB/TiB (powers of 1024). At most two decimals for percentages and
/// three for sizes. Returns an error message on failure.
std::optional<Limit> parse_limit(std::string_view text, std::string& error);

/// True when an increase of `d` over `old_size` exceeds `limit`. Decreases never exceed a limit.
/// Percentage limits do not apply when `old_size` is zero (new files and empty groups); equal to
/// the limit is within it.
bool exceeds(const Limit& limit, std::uint64_t old_size, const Delta& d);

}  // namespace bfd
