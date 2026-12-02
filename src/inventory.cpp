#include "inventory.hpp"

#include <algorithm>
#include <system_error>
#include <utility>

#include "text.hpp"
#include "u128.hpp"

namespace fs = std::filesystem;

namespace bfd {

const char* kind_name(EntryKind k) {
    switch (k) {
        case EntryKind::file: return "file";
        case EntryKind::symlink: return "symlink";
        case EntryKind::other: return "other";
    }
    return "other";
}

namespace {

std::string describe(const std::error_code& ec) {
    // Portable, path-free descriptions; std::error_code::message() varies by platform and locale.
    if (ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted) return "permission denied";
    if (ec == std::errc::no_such_file_or_directory) return "disappeared during the scan";
    if (ec == std::errc::filename_too_long) return "path too long";
    if (ec == std::errc::too_many_symbolic_link_levels) return "too many symbolic link levels";
    if (ec == std::errc::not_a_directory) return "not a directory";
    return "could not be read (error " + std::to_string(ec.value()) + ")";
}

std::string join(const std::string& dir, const std::string& name) {
    return dir.empty() ? name : dir + "/" + name;
}

bool is_link_like(fs::file_type t) {
    if (t == fs::file_type::symlink) return true;
#if defined(_MSC_VER)
    // MSVC reports directory junctions (mount points) as a separate, non-standard type.
    if (t == fs::file_type::junction) return true;
#endif
    return false;
}

}  // namespace

Inventory scan(const fs::path& root, const ScanOptions& options) {
    std::error_code ec;
    const fs::file_status root_status = fs::status(root, ec);
    if (ec || !fs::is_directory(root_status)) {
        throw ScanError(ec == std::errc::permission_denied ? "is not accessible" : "is not a directory");
    }

    Inventory inv;
    std::uint64_t seen = 0;
    // Explicit stack of (absolute directory, relative UTF-8 prefix).
    std::vector<std::pair<fs::path, std::string>> pending;
    pending.emplace_back(root, std::string());
    while (!pending.empty()) {
        auto [dir, rel] = std::move(pending.back());
        pending.pop_back();

        fs::directory_iterator it(dir, fs::directory_options::none, ec);
        if (ec) {
            inv.problems.push_back({rel.empty() ? "." : rel, describe(ec)});
            ec.clear();
            continue;
        }
        for (; it != fs::directory_iterator(); it.increment(ec)) {
            if (ec) break;
            const fs::directory_entry& de = *it;
            if (++seen > options.max_entries) {
                throw ScanError("has more than " + std::to_string(options.max_entries) + " entries");
            }
            const std::string name = path_to_utf8(de.path().filename());
            const std::string child = join(rel, name);

            std::error_code sec;
            const fs::file_status st = de.symlink_status(sec);
            if (sec) {
                inv.problems.push_back({child, describe(sec)});
                continue;
            }
            const fs::file_type type = st.type();
            if (is_link_like(type)) {
                inv.entries.push_back({child, EntryKind::symlink, 0});
                ++inv.symlinks;
            } else if (type == fs::file_type::directory) {
                pending.emplace_back(de.path(), child);
            } else if (type == fs::file_type::regular) {
                std::error_code zec;
                const std::uintmax_t size = de.file_size(zec);
                if (zec) {
                    inv.problems.push_back({child, describe(zec)});
                    continue;
                }
                if (!checked_add(inv.bytes, static_cast<std::uint64_t>(size))) {
                    throw ScanError("has a total size larger than 2^64-1 bytes");
                }
                inv.entries.push_back({child, EntryKind::file, static_cast<std::uint64_t>(size)});
                ++inv.files;
            } else {
                // FIFOs, sockets, devices: recorded, never opened.
                inv.entries.push_back({child, EntryKind::other, 0});
                ++inv.others;
            }
        }
        if (ec) {
            inv.problems.push_back({rel.empty() ? "." : rel, describe(ec)});
            ec.clear();
        }
    }

    auto by_path = [](const auto& a, const auto& b) { return a.path < b.path; };
    std::sort(inv.entries.begin(), inv.entries.end(), by_path);
    std::sort(inv.problems.begin(), inv.problems.end(), by_path);
    return inv;
}

}  // namespace bfd
