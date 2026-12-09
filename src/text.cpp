#include "text.hpp"

#include <array>
#include <cstdio>

#include "u128.hpp"

namespace bfd {

namespace {

constexpr char kHex[] = "0123456789abcdef";

std::string hex_byte(unsigned char b) {
    std::string s = "\\x";
    s += kHex[b >> 4];
    s += kHex[b & 0xf];
    return s;
}

std::string hex4(std::uint32_t cp) {
    std::string s;
    for (int shift = 12; shift >= 0; shift -= 4) s += kHex[(cp >> shift) & 0xf];
    return s;
}

[[maybe_unused]] void append_utf8(std::string& out, std::uint32_t cp) {  // used on Windows only
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xc0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xe0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (cp & 0x3f));
    } else {
        out += static_cast<char>(0xf0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (cp & 0x3f));
    }
}

/// Decodes one UTF-8 sequence at s[i]. Returns its length, or 0 if the byte at s[i] does not
/// start a valid, shortest-form sequence (surrogates and values above U+10FFFF are invalid).
std::size_t decode_utf8(std::string_view s, std::size_t i, std::uint32_t& cp) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) {
        cp = b0;
        return 1;
    }
    std::size_t len;
    std::uint32_t min;
    if ((b0 & 0xe0) == 0xc0) {
        len = 2;
        cp = static_cast<std::uint32_t>(b0 & 0x1fu);
        min = 0x80;
    } else if ((b0 & 0xf0) == 0xe0) {
        len = 3;
        cp = static_cast<std::uint32_t>(b0 & 0x0fu);
        min = 0x800;
    } else if ((b0 & 0xf8) == 0xf0) {
        len = 4;
        cp = static_cast<std::uint32_t>(b0 & 0x07u);
        min = 0x10000;
    } else {
        return 0;
    }
    if (i + len > s.size()) return 0;
    for (std::size_t k = 1; k < len; ++k) {
        const auto b = static_cast<unsigned char>(s[i + k]);
        if ((b & 0xc0) != 0x80) return 0;
        cp = (cp << 6) | static_cast<std::uint32_t>(b & 0x3fu);
    }
    if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return 0;
    return len;
}

bool unsafe_for_display(std::uint32_t cp) {
    return cp < 0x20 || (cp >= 0x7f && cp <= 0x9f) || cp == 0x2028 || cp == 0x2029 ||
           (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0x200e ||
           cp == 0x200f || cp == 0x061c;
}

std::uint64_t pow10(int n) {
    std::uint64_t v = 1;
    for (int i = 0; i < n; ++i) v *= 10;
    return v;
}

/// Formats value / 10^decimals with exactly `decimals` digits after the point.
std::string fixed(std::uint64_t value, int decimals) {
    const std::uint64_t scale = pow10(decimals);
    std::string s = std::to_string(value / scale);
    if (decimals > 0) {
        std::string frac = std::to_string(value % scale);
        s += '.';
        s.append(static_cast<std::size_t>(decimals) - frac.size(), '0');
        s += frac;
    }
    return s;
}

}  // namespace

std::optional<Percent> percent_change(std::uint64_t from, std::uint64_t to) {
    if (from == 0) return std::nullopt;
    const Delta d = Delta::between(from, to);
    // hundredths = round(magnitude * 10000 / from), half away from zero, computed exactly.
    const U128 scaled = mul64(d.magnitude, 10000);
    std::uint64_t q = 0;
    std::uint64_t r = 0;
    Percent p;
    p.negative = d.negative && d.magnitude > 0;
    if (!divmod(scaled, from, q, r)) {
        p.hundredths = UINT64_MAX;  // cannot happen for magnitude <= 2^64; kept for safety
        return p;
    }
    // Round half up: compare 2r with from without overflow.
    if (r >= from - r) q += 1;
    p.hundredths = q;
    if (p.hundredths == 0) p.negative = false;
    return p;
}

std::string path_to_utf8(const std::filesystem::path& p) {
    std::string out = native_to_utf8(p.native());
#ifdef _WIN32
    for (char& c : out) {
        if (c == '\\') c = '/';
    }
#endif
    return out;
}

std::string native_to_utf8(const std::filesystem::path::string_type& native) {
    std::string out;
#ifdef _WIN32
    const std::wstring& w = native;
    for (std::size_t i = 0; i < w.size(); ++i) {
        std::uint32_t u = static_cast<std::uint16_t>(w[i]);
        if (u >= 0xd800 && u <= 0xdbff && i + 1 < w.size()) {
            const std::uint32_t low = static_cast<std::uint16_t>(w[i + 1]);
            if (low >= 0xdc00 && low <= 0xdfff) {
                append_utf8(out, 0x10000 + ((u - 0xd800) << 10) + (low - 0xdc00));
                ++i;
                continue;
            }
        }
        if (u >= 0xd800 && u <= 0xdfff) {
            out += "\\u";
            out += hex4(u);
            continue;
        }
        append_utf8(out, u);
    }
#else
    const std::string& raw = native;
    for (std::size_t i = 0; i < raw.size();) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8(raw, i, cp);
        if (len == 0) {
            out += hex_byte(static_cast<unsigned char>(raw[i]));
            ++i;
        } else {
            out.append(raw, i, len);
            i += len;
        }
    }
#endif
    return out;
}

bool is_valid_utf8(std::string_view s) {
    for (std::size_t i = 0; i < s.size();) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8(s, i, cp);
        if (len == 0) return false;
        i += len;
    }
    return true;
}

std::string display_safe(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8(s, i, cp);
        if (len == 0) {
            out += hex_byte(static_cast<unsigned char>(s[i]));
            ++i;
            continue;
        }
        if (unsafe_for_display(cp)) {
            out += "\\u{";
            out += hex4(cp);
            out += '}';
        } else {
            out.append(s.substr(i, len));
        }
        i += len;
    }
    return out;
}

std::string json_string(std::string_view s) {
    std::string out = "\"";
    for (std::size_t i = 0; i < s.size();) {
        std::uint32_t cp = 0;
        const std::size_t len = decode_utf8(s, i, cp);
        if (len == 0) {
            out += "\\\\x";
            out += kHex[static_cast<unsigned char>(s[i]) >> 4];
            out += kHex[static_cast<unsigned char>(s[i]) & 0xf];
            ++i;
            continue;
        }
        switch (cp) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (unsafe_for_display(cp)) {
                    out += "\\u";
                    out += hex4(cp);
                } else {
                    out.append(s.substr(i, len));
                }
        }
        i += len;
    }
    out += '"';
    return out;
}

std::string human_size(std::uint64_t bytes) {
    static constexpr std::array<const char*, 7> units = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    if (bytes < 1024) return std::to_string(bytes) + " B";
    std::size_t unit = 0;
    std::uint64_t divisor = 1;
    while (unit + 1 < units.size() && bytes / divisor >= 1024) {
        divisor *= 1024;
        ++unit;
    }
    // tenths = round(bytes * 10 / divisor), exactly.
    std::uint64_t q = 0;
    std::uint64_t r = 0;
    divmod(mul64(bytes, 10), divisor, q, r);
    if (r >= divisor - r) q += 1;
    if (q >= 10240 && unit + 1 < units.size()) {  // rounding reached the next unit
        return fixed(10, 1) + " " + units[unit + 1];
    }
    return fixed(q, 1) + " " + units[unit];
}

std::string human_delta(const Delta& d) {
    if (d.is_zero()) return "0 B";
    return std::string(d.negative ? "-" : "+") + human_size(d.magnitude);
}

std::string percent_text(const std::optional<Percent>& p) {
    if (!p) return "new";
    if (p->hundredths == 0) return "0.00%";
    return std::string(p->negative ? "-" : "+") + fixed(p->hundredths, 2) + "%";
}

std::string percent_json(const std::optional<Percent>& p) {
    if (!p) return "null";
    return std::string(p->negative ? "-" : "") + fixed(p->hundredths, 2);
}

std::string delta_json(const Delta& d) {
    return std::string(d.negative && d.magnitude > 0 ? "-" : "") + std::to_string(d.magnitude);
}

std::optional<Limit> parse_limit(std::string_view text, std::string& error) {
    const std::string original(text);
    std::string s;
    for (char c : text) {
        if (c != ' ') s += c;
    }
    if (s.empty()) {
        error = "empty amount";
        return std::nullopt;
    }
    // Split the number from the unit.
    std::size_t pos = 0;
    while (pos < s.size() && ((s[pos] >= '0' && s[pos] <= '9') || s[pos] == '.')) ++pos;
    const std::string number = s.substr(0, pos);
    const std::string unit = s.substr(pos);
    const std::size_t dot = number.find('.');
    const std::string int_part = number.substr(0, dot);
    const std::string frac_part = dot == std::string::npos ? "" : number.substr(dot + 1);
    if (int_part.empty() || (dot != std::string::npos && frac_part.empty()) ||
        frac_part.find('.') != std::string::npos) {
        error = "\"" + original + "\" is not a number with an optional unit or %";
        return std::nullopt;
    }
    if (int_part.size() > 19) {
        error = "\"" + original + "\" is too large";
        return std::nullopt;
    }
    const std::uint64_t whole = std::stoull(int_part);

    Limit limit;
    if (unit == "%") {
        if (frac_part.size() > 2) {
            error = "percentages may have at most two decimals";
            return std::nullopt;
        }
        std::string frac = frac_part;
        frac.append(2 - frac.size(), '0');
        if (whole > UINT64_MAX / 100 - 100) {
            error = "\"" + original + "\" is too large";
            return std::nullopt;
        }
        limit.is_percent = true;
        limit.percent_hundredths = whole * 100 + std::stoull(frac);
        limit.text = s;
        return limit;
    }

    struct UnitDef {
        const char* name;
        std::uint64_t factor;
    };
    static constexpr std::array<UnitDef, 10> unit_defs = {{
        {"", 1},
        {"B", 1},
        {"KB", 1000ull},
        {"MB", 1000ull * 1000},
        {"GB", 1000ull * 1000 * 1000},
        {"TB", 1000ull * 1000 * 1000 * 1000},
        {"KiB", 1024ull},
        {"MiB", 1024ull * 1024},
        {"GiB", 1024ull * 1024 * 1024},
        {"TiB", 1024ull * 1024 * 1024 * 1024},
    }};
    std::uint64_t factor = 0;
    for (const auto& u : unit_defs) {
        if (unit == u.name) factor = u.factor;
    }
    if (factor == 0) {
        error = "unknown unit \"" + unit + "\" (use B, KB, MB, GB, TB, KiB, MiB, GiB, TiB or %)";
        return std::nullopt;
    }
    if (frac_part.size() > 3) {
        error = "sizes may have at most three decimals";
        return std::nullopt;
    }
    if (factor == 1 && !frac_part.empty()) {
        error = "a number of bytes cannot have decimals";
        return std::nullopt;
    }
    const U128 whole_bytes = mul64(whole, factor);
    std::uint64_t frac_bytes = 0;
    if (!frac_part.empty()) {
        const std::uint64_t frac_value = std::stoull(frac_part);
        std::uint64_t r = 0;
        divmod(mul64(frac_value, factor), pow10(static_cast<int>(frac_part.size())), frac_bytes, r);
    }
    const U128 total = add(whole_bytes, U128{0, frac_bytes});
    if (total.hi != 0) {
        error = "\"" + original + "\" is too large";
        return std::nullopt;
    }
    limit.bytes = total.lo;
    limit.text = s;
    return limit;
}

bool exceeds(const Limit& limit, std::uint64_t old_size, const Delta& d) {
    if (!d.is_increase()) return false;
    if (!limit.is_percent) return d.magnitude > limit.bytes;
    if (old_size == 0) return false;
    // magnitude / old > pct / 10000  <=>  magnitude * 10000 > pct * old, exactly in 128 bits.
    return mul64(d.magnitude, 10000) > mul64(limit.percent_hundredths, old_size);
}

}  // namespace bfd
