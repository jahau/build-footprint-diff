// Read-only inventory of a build-output directory.
//
// The walk uses directory metadata only: files are never opened, read, executed or loaded.
// Symbolic links, junctions and other reparse points are recorded but never followed, so the walk
// cannot leave the selected directory.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace bfd {

enum class EntryKind { file, symlink, other };

const char* kind_name(EntryKind k);

struct Entry {
    std::string path;  // relative to the root, UTF-8, forward slashes
    EntryKind kind = EntryKind::file;
    std::uint64_t size = 0;  // logical size for regular files; 0 for links and special files
};

struct Problem {
    std::string path;     // relative to the root ("." for the root itself)
    std::string message;  // short, without absolute paths
};

struct Inventory {
    std::vector<Entry> entries;  // sorted by path (byte order)
    std::vector<Problem> problems;  // inaccessible entries, sorted by path
    std::uint64_t files = 0;
    std::uint64_t symlinks = 0;
    std::uint64_t others = 0;
    std::uint64_t bytes = 0;  // sum of regular file sizes
};

struct ScanOptions {
    std::uint64_t max_entries = 10'000'000;
};

class ScanError : public std::exception {
public:
    explicit ScanError(std::string message) : message_(std::move(message)) {}
    const char* what() const noexcept override { return message_.c_str(); }

private:
    std::string message_;
};

/// Walks `root` iteratively (no recursion, so deep trees cannot overflow the stack).
/// Throws ScanError when the root is not a directory, the total size overflows 64 bits, or the
/// tree has more than `max_entries` entries. Entries that cannot be read are recorded as problems.
Inventory scan(const std::filesystem::path& root, const ScanOptions& options = {});

}  // namespace bfd
