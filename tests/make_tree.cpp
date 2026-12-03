// Test helper: creates a synthetic build directory from a layout file.
//
// Each non-empty line that does not start with '#' is "<size><TAB><relative/path>". Files are
// created with the given logical size (contents are zeros, written sparsely where the file
// system supports it). The destination directory must not exist yet.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace {

bool safe_relative(const std::string& p) {
    if (p.empty() || p.front() == '/' || p.find('\\') != std::string::npos || p.find(':') != std::string::npos) return false;
    std::size_t start = 0;
    while (start <= p.size()) {
        const std::size_t end = p.find('/', start);
        const std::string seg = p.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (seg.empty() || seg == "." || seg == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

fs::path utf8_path(const std::string& s) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: make_tree <layout-file> <new-destination-dir>\n";
        return 2;
    }
    std::ifstream layout(argv[1], std::ios::binary);
    if (!layout) {
        std::cerr << "make_tree: cannot read layout file\n";
        return 2;
    }
    const fs::path dest = argv[2];
    std::error_code ec;
    if (fs::exists(dest, ec)) {
        std::cerr << "make_tree: destination already exists\n";
        return 2;
    }
    fs::create_directories(dest);
    std::string line;
    int line_no = 0;
    while (std::getline(layout, line)) {
        ++line_no;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) {
            std::cerr << "make_tree: line " << line_no << ": expected <size><TAB><path>\n";
            return 2;
        }
        const std::string size_text = line.substr(0, tab);
        const std::string rel = line.substr(tab + 1);
        if (size_text.empty() || size_text.find_first_not_of("0123456789") != std::string::npos || !safe_relative(rel)) {
            std::cerr << "make_tree: line " << line_no << ": invalid size or path\n";
            return 2;
        }
        const std::uint64_t size = std::stoull(size_text);
        const fs::path target = dest / utf8_path(rel);
        fs::create_directories(target.parent_path());
        { std::ofstream(target, std::ios::binary); }
        fs::resize_file(target, size);
    }
    return 0;
}
