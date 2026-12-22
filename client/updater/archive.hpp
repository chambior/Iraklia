// Reads our release archives (.zip on Windows, .tar.gz on Linux) in memory. The archive's checksum has already
// been checked; its paths are checked again here all the same (safe_path).
#pragma once

#include <string>
#include <vector>

namespace iraklia::update {

struct Entry {
    std::string path;  // without the archive's top folder
    std::string data;
    bool executable = false;
};

// Throws Error (archive).
std::vector<Entry> read_archive(const std::string& data);

}  // namespace iraklia::update
