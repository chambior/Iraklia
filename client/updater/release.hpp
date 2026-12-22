// Latest release published on GitHub, and its files.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "version.hpp"

namespace iraklia::update {

inline constexpr const char* kReleasePage = "https://github.com/chambior/Iraklia/releases/latest";

struct Asset {
    std::string name, url, sha256;  // sha256: computed by GitHub when the file was uploaded
};

struct Release {
    Version version;
    std::string text;  // "1.2.0"
    std::vector<Asset> assets;

    // Throws Error (release) if the file or its checksum is missing.
    const Asset& asset(const std::string& name) const;
    std::string package_name() const;  // this system's archive
    std::string server_name() const;   // the same for the server (server/native)
    std::string setup_name() const;    // Windows installer
};

// Reads GitHub's answer; throws Error (release). Files outside our repository's downloads are ignored.
Release parse_release(const std::string& json);

using Progress = std::function<bool(int percent)>;  // false: stop

Release fetch_latest();
// Downloads the file and checks it against its checksum.
std::string download(const Asset& asset, const Progress& progress);

}  // namespace iraklia::update
