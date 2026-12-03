// Portable unsigned 128-bit helpers for exact size arithmetic.
//
// File sizes are 64-bit. Percentages and threshold comparisons multiply sizes by constants, which
// can overflow 64 bits for very large trees; these helpers keep every comparison exact without
// relying on compiler extensions such as __int128 (unavailable on MSVC).
#pragma once

#include <cstdint>

namespace bfd {

struct U128 {
    std::uint64_t hi = 0;
    std::uint64_t lo = 0;

    friend constexpr bool operator==(const U128&, const U128&) = default;
};

constexpr bool operator<(const U128& a, const U128& b) {
    return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
}
constexpr bool operator>(const U128& a, const U128& b) { return b < a; }
constexpr bool operator<=(const U128& a, const U128& b) { return !(b < a); }

constexpr U128 mul64(std::uint64_t a, std::uint64_t b) {
    const std::uint64_t a_lo = a & 0xffffffffu;
    const std::uint64_t a_hi = a >> 32;
    const std::uint64_t b_lo = b & 0xffffffffu;
    const std::uint64_t b_hi = b >> 32;
    const std::uint64_t p0 = a_lo * b_lo;
    const std::uint64_t p1 = a_lo * b_hi;
    const std::uint64_t p2 = a_hi * b_lo;
    const std::uint64_t p3 = a_hi * b_hi;
    const std::uint64_t middle = (p0 >> 32) + (p1 & 0xffffffffu) + (p2 & 0xffffffffu);
    U128 r;
    r.lo = (middle << 32) | (p0 & 0xffffffffu);
    r.hi = p3 + (p1 >> 32) + (p2 >> 32) + (middle >> 32);
    return r;
}

constexpr U128 add(U128 a, U128 b) {
    U128 r;
    r.lo = a.lo + b.lo;
    r.hi = a.hi + b.hi + (r.lo < a.lo ? 1u : 0u);
    return r;
}

/// Quotient and remainder of a 128-bit value divided by a non-zero 64-bit value.
/// Returns false when the quotient does not fit in 64 bits.
constexpr bool divmod(U128 n, std::uint64_t d, std::uint64_t& quotient, std::uint64_t& remainder) {
    if (d == 0 || n.hi >= d) return false;
    std::uint64_t q = 0;
    std::uint64_t r = n.hi;  // r < d holds throughout
    for (int i = 63; i >= 0; --i) {
        const bool carry = (r >> 63) != 0;
        r = (r << 1) | ((n.lo >> i) & 1u);
        q <<= 1;
        if (carry || r >= d) {
            r -= d;
            q |= 1u;
        }
    }
    quotient = q;
    remainder = r;
    return true;
}

/// Adds b to a, returning false (and leaving a unchanged) on 64-bit overflow.
constexpr bool checked_add(std::uint64_t& a, std::uint64_t b) {
    if (a > UINT64_MAX - b) return false;
    a += b;
    return true;
}

}  // namespace bfd
