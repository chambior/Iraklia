#include "release.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>

#include "error.hpp"
#include "http.hpp"
#include "sha256.hpp"

namespace iraklia::update {

namespace {

constexpr std::size_t kMaxJson = 4u << 20, kMaxPackage = 500u << 20;

#ifdef IRAKLIA_UPDATE_TEST
// Test builds only (never in a release): the releases come from a local server (client/tests/update_e2e.py).
#ifdef _MSC_VER
#pragma warning(disable : 4996)
#endif
std::string api_url() {
    const char* url = std::getenv("IRAKLIA_UPDATE_API");
    return url ? url : "http://127.0.0.1:39040/latest";
}
constexpr const char* kDownloads = "http://127.0.0.1:";
#else
std::string api_url() { return "https://api.github.com/repos/chambior/Iraklia/releases/latest"; }
constexpr const char* kDownloads = "https://github.com/chambior/Iraklia/releases/download/";
#endif

}  // namespace

const Asset& Release::asset(const std::string& name) const {
    for (const auto& a : assets)
        if (a.name == name) return a;
    throw Error(Code::release, "no file " + name + " with a checksum in release " + text);
}

#ifdef _WIN32
constexpr const char* kSystem = "-windows-x64.zip";
#else
constexpr const char* kSystem = "-linux-x64.tar.gz";
#endif

std::string Release::package_name() const { return "Iraklia-" + text + kSystem; }

std::string Release::server_name() const { return "Iraklia-server-" + text + kSystem; }

std::string Release::setup_name() const { return "Iraklia-" + text + "-windows-x64-setup.exe"; }

Release parse_release(const std::string& text) {
    try {
        const auto j = nlohmann::json::parse(text);
        Release r;
        const auto tag = j.at("tag_name").get<std::string>();
        const auto version = parse_version(tag);
        if (!version) throw Error(Code::release, "unreadable version " + tag);
        r.version = *version;
        r.text = tag.starts_with('v') ? tag.substr(1) : tag;
        for (const auto& a : j.at("assets")) {
            Asset asset{a.at("name").get<std::string>(), a.at("browser_download_url").get<std::string>(), {}};
            const auto digest = a.find("digest");
            if (digest == a.end() || !digest->is_string()) continue;
            const auto d = digest->get<std::string>();
            if (!d.starts_with("sha256:") || d.size() != 7 + 64 || !asset.url.starts_with(kDownloads)) continue;
            asset.sha256 = d.substr(7);
            r.assets.push_back(std::move(asset));
        }
        return r;
    } catch (const nlohmann::json::exception& e) {
        throw Error(Code::release, std::string("unreadable release: ") + e.what());
    }
}

Release fetch_latest() { return parse_release(http_get(api_url(), kMaxJson, {})); }

std::string download(const Asset& asset, const Progress& progress) {
    auto data = http_get(asset.url, kMaxPackage, progress);
    if (sha256(data) != asset.sha256) throw Error(Code::checksum, asset.name + ": wrong checksum");
    return data;
}

}  // namespace iraklia::update
