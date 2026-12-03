// Comparison of two inventories.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "inventory.hpp"
#include "text.hpp"

namespace bfd {

enum class ChangeStatus { added, removed, changed, type_changed, unchanged };

const char* status_name(ChangeStatus s);

struct FileChange {
    std::string path;
    ChangeStatus status = ChangeStatus::unchanged;
    std::optional<EntryKind> old_kind;
    std::optional<EntryKind> new_kind;
    std::uint64_t old_size = 0;  // 0 when absent
    std::uint64_t new_size = 0;
    Delta delta;
    std::optional<Percent> percent;
};

struct Counts {
    std::uint64_t added = 0;
    std::uint64_t removed = 0;
    std::uint64_t changed = 0;  // size changed, including kind changes
    std::uint64_t unchanged = 0;
};

struct Aggregate {
    std::string key;
    std::uint64_t old_size = 0;
    std::uint64_t new_size = 0;
    Delta delta;
    std::optional<Percent> percent;
    std::uint64_t old_entries = 0;
    std::uint64_t new_entries = 0;
    Counts counts;
};

struct DiffResult {
    Aggregate total;                    // key "total"
    std::vector<FileChange> changes;    // every path present on either side, sorted by path
    std::vector<Aggregate> by_extension;  // sorted by key
    std::vector<Aggregate> by_directory;  // sorted by key
    int directory_depth = 1;
};

/// Lower-cased extension of the last path segment including the dot (".dll"), or "(none)".
/// A leading dot alone (".gitignore") is not an extension.
std::string extension_key(const std::string& path);

/// The first `depth` directory segments of a path ("bin/x64" for "bin/x64/app.dll" at depth 2),
/// or "." for files directly in the root. Depth 0 puts everything in ".".
std::string directory_key(const std::string& path, int depth);

/// Compares two inventories. Sizes and sums are exact; sums cannot overflow because each
/// inventory's total already fits in 64 bits.
DiffResult compare(const Inventory& old_inv, const Inventory& new_inv, int directory_depth);

}  // namespace bfd
