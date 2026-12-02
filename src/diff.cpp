#include "diff.hpp"

#include <map>

namespace bfd {

const char* status_name(ChangeStatus s) {
    switch (s) {
        case ChangeStatus::added: return "added";
        case ChangeStatus::removed: return "removed";
        case ChangeStatus::changed: return "changed";
        case ChangeStatus::type_changed: return "type-changed";
        case ChangeStatus::unchanged: return "unchanged";
    }
    return "unchanged";
}

std::string extension_key(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 == name.size()) return "(none)";
    std::string ext = name.substr(dot);
    for (char& c : ext) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return ext;
}

std::string directory_key(const std::string& path, int depth) {
    if (depth <= 0) return ".";
    std::size_t end = 0;
    std::size_t pos = 0;
    for (int i = 0; i < depth; ++i) {
        const std::size_t slash = path.find('/', pos);
        if (slash == std::string::npos) break;
        end = slash;
        pos = slash + 1;
    }
    return end == 0 ? "." : path.substr(0, end);
}

namespace {

void account(Aggregate& a, const FileChange& c) {
    // Each side's sums are bounded by that inventory's total, which fits in 64 bits.
    a.old_size += c.old_size;
    a.new_size += c.new_size;
    if (c.old_kind) ++a.old_entries;
    if (c.new_kind) ++a.new_entries;
    switch (c.status) {
        case ChangeStatus::added: ++a.counts.added; break;
        case ChangeStatus::removed: ++a.counts.removed; break;
        case ChangeStatus::changed:
        case ChangeStatus::type_changed: ++a.counts.changed; break;
        case ChangeStatus::unchanged: ++a.counts.unchanged; break;
    }
}

void finish(Aggregate& a) {
    a.delta = Delta::between(a.old_size, a.new_size);
    a.percent = percent_change(a.old_size, a.new_size);
}

std::vector<Aggregate> to_sorted(std::map<std::string, Aggregate>& groups) {
    std::vector<Aggregate> out;
    out.reserve(groups.size());
    for (auto& [key, agg] : groups) {
        finish(agg);
        out.push_back(std::move(agg));
    }
    return out;
}

}  // namespace

DiffResult compare(const Inventory& old_inv, const Inventory& new_inv, int directory_depth) {
    DiffResult result;
    result.total.key = "total";
    result.directory_depth = directory_depth;
    std::map<std::string, Aggregate> by_ext;
    std::map<std::string, Aggregate> by_dir;

    // Both entry lists are sorted by path: merge them.
    std::size_t i = 0;
    std::size_t j = 0;
    const auto& a = old_inv.entries;
    const auto& b = new_inv.entries;
    while (i < a.size() || j < b.size()) {
        FileChange c;
        if (j >= b.size() || (i < a.size() && a[i].path < b[j].path)) {
            c.path = a[i].path;
            c.old_kind = a[i].kind;
            c.old_size = a[i].size;
            c.status = ChangeStatus::removed;
            ++i;
        } else if (i >= a.size() || b[j].path < a[i].path) {
            c.path = b[j].path;
            c.new_kind = b[j].kind;
            c.new_size = b[j].size;
            c.status = ChangeStatus::added;
            ++j;
        } else {
            c.path = a[i].path;
            c.old_kind = a[i].kind;
            c.new_kind = b[j].kind;
            c.old_size = a[i].size;
            c.new_size = b[j].size;
            if (a[i].kind != b[j].kind) {
                c.status = ChangeStatus::type_changed;
            } else {
                c.status = c.old_size == c.new_size ? ChangeStatus::unchanged : ChangeStatus::changed;
            }
            ++i;
            ++j;
        }
        c.delta = Delta::between(c.old_size, c.new_size);
        c.percent = c.old_kind && c.new_kind ? percent_change(c.old_size, c.new_size) : std::nullopt;
        account(result.total, c);

        const std::string ext = extension_key(c.path);
        Aggregate& e = by_ext[ext];
        e.key = ext;
        account(e, c);
        const std::string dir = directory_key(c.path, directory_depth);
        Aggregate& d = by_dir[dir];
        d.key = dir;
        account(d, c);

        result.changes.push_back(std::move(c));
    }
    finish(result.total);
    result.by_extension = to_sorted(by_ext);
    result.by_directory = to_sorted(by_dir);
    return result;
}

}  // namespace bfd
