// List of the files of a package, `iraklia-files.txt`, made by tools/make_manifest.py:
//   iraklia-files 1 <version>
//   <sha256>  <path, with slashes>
// An update only replaces or removes the files listed there: whatever the player added stays.
#pragma once

#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "version.hpp"

namespace iraklia::update {

inline constexpr const char* kManifest = "iraklia-files.txt";
inline constexpr const char* kWorkDir = ".update";  // in the game folder, during an update

// A path that stays inside the game folder, whatever the system reading it.
inline bool safe_path(std::string_view p) {
    if (p.empty() || p.size() > 400) return false;
    std::size_t start = 0;
    while (start <= p.size()) {
        const auto slash = p.find('/', start);
        const auto part = p.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') return false;
        for (const char c : part)
            if (static_cast<unsigned char>(c) < 32 || std::string_view("\\:*?\"<>|").find(c) != std::string_view::npos) return false;
        if (start == 0 && part == kWorkDir) return false;
        if (slash == std::string_view::npos) break;
        start = slash + 1;
    }
    return true;
}

struct Manifest {
    Version version;
    std::map<std::string, std::string> files;  // path -> sha256
};

inline std::optional<Manifest> parse_manifest(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    const auto next = [&] {
        if (!std::getline(in, line)) return false;
        if (line.ends_with('\r')) line.pop_back();
        return true;
    };
    constexpr std::string_view head = "iraklia-files 1 ";
    if (!next() || !line.starts_with(head)) return std::nullopt;
    const auto version = parse_version(std::string_view(line).substr(head.size()));
    if (!version) return std::nullopt;
    Manifest m{*version, {}};
    while (next()) {
        if (line.empty()) continue;
        if (line.size() < 67 || line.substr(64, 2) != "  ") return std::nullopt;
        const auto hash = line.substr(0, 64), path = line.substr(66);
        if (hash.find_first_not_of("0123456789abcdef") != std::string::npos || !safe_path(path) || path == kManifest) return std::nullopt;
        if (!m.files.emplace(path, hash).second) return std::nullopt;
    }
    if (m.files.empty()) return std::nullopt;
    return m;
}

}  // namespace iraklia::update
