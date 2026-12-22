#include "gamelog.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "log.hpp"

namespace iraklia::server {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

std::string line_of(const Fields& fields) {
    std::string out = "{";
    for (const auto& [key, value] : fields) {
        if (out.size() > 1) out += ',';
        // texts are checked UTF-8 when they come in; `replace`: a line is never lost
        out += json(key).dump() + ':' + value.dump(-1, ' ', false, json::error_handler_t::replace);
    }
    return out + "}\n";
}

/// Adds a line at the end of the file. The logs hold the seat tokens: readable only by the server's account.
void append(const fs::path& path, std::string line, bool check_end) {
    std::error_code ec;
#ifdef _WIN32
    fs::create_directories(path.parent_path(), ec);
    if (check_end && fs::file_size(path, ec) > 0 && !ec) {
        std::ifstream in(path, std::ios::binary);
        in.seekg(-1, std::ios::end);
        if (in.get() != '\n') line.insert(0, 1, '\n');  // last line cut short by a crash: close it
    }
    std::ofstream out(path, std::ios::binary | std::ios::app);
    out << line;
    out.close();
    if (!out) throw std::runtime_error("écriture impossible");
#else
    if (!fs::exists(path.parent_path(), ec)) {
        fs::create_directories(path.parent_path(), ec);
        fs::permissions(path.parent_path(), fs::perms::owner_all, ec);
    }
    const int fd = ::open(path.c_str(), O_RDWR | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) throw std::runtime_error("ouverture impossible");
    ::fchmod(fd, 0600);
    char last = '\n';
    if (check_end)
        if (const off_t size = ::lseek(fd, 0, SEEK_END); size > 0 && ::pread(fd, &last, 1, size - 1) == 1 && last != '\n') line.insert(0, 1, '\n');
    const char* p = line.data();
    std::size_t left = line.size();
    while (left > 0) {
        const auto n = ::write(fd, p, left);
        if (n <= 0) break;
        p += n;
        left -= static_cast<std::size_t>(n);
    }
    ::close(fd);
    if (left > 0) throw std::runtime_error("écriture impossible");
#endif
}

Recorder recorder(fs::path path, bool resumed) {
    return [path = std::move(path), resumed](const Fields& fields) {
        try {
            append(path, line_of(fields), resumed);
        } catch (const std::exception& e) {  // full disk…: the game goes on
            log(Level::error, "iraklia.gamelog", "journal non écrit : " + path.filename().string() + " : " + e.what());
        }
    };
}

/// The readable lines of a log; lines cut short (crash in the middle of a write) are skipped.
std::vector<json> read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("illisible");
    std::vector<json> out;
    for (std::string line; std::getline(in, line);) {
        auto entry = json::parse(line, nullptr, /*allow_exceptions=*/false);
        if (entry.is_object()) out.push_back(std::move(entry));
    }
    return out;
}

bool finished(const std::vector<json>& entries) {
    return std::ranges::any_of(entries, [](const json& e) {
        const auto events = e.find("events");
        return events != e.end() && events->dump(-1, ' ', false, json::error_handler_t::replace).find("GameWon") != std::string::npos;
    });
}

}  // namespace

std::function<Recorder(const std::string&)> file_recorders(fs::path directory) {
    return [directory = std::move(directory)](const std::string& room) {
        std::string safe = room;
        for (char& c : safe)
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) c = '_';
        const std::time_t t = static_cast<std::time_t>(now());
        std::tm utc{};
#ifdef _WIN32
        gmtime_s(&utc, &t);
#else
        gmtime_r(&t, &utc);
#endif
        char stamp[32];
        std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &utc);
        return recorder(directory / (std::string(stamp) + "-" + safe + ".jsonl"), false);
    };
}

double timestamp(const json& entry) {
    const auto t = entry.find("t");
    if (t == entry.end()) return 0;
    if (t->is_number()) return t->get<double>();
    return t->is_string() ? std::strtod(t->get_ref<const std::string&>().c_str(), nullptr) : 0;
}

std::vector<Resumable> load_resumable(const fs::path& directory) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".jsonl") files.push_back(it->path());
    std::ranges::sort(files);
    struct Found { std::string room; Resumable log; };
    std::vector<Found> latest;
    for (const auto& path : files) {
        try {
            auto entries = read(path);
            if (entries.empty() || finished(entries)) continue;
            const auto room = entries[0].find("room");
            if (room == entries[0].end() || !room->is_string()) continue;
            const bool started = std::ranges::any_of(entries, [](const json& e) { return e.contains("kind") && e["kind"] == "start"; });
            if (now() - timestamp(entries.back()) > (started ? kIdleHoursStarted : kIdleHoursWaiting) * 3600) continue;
            const auto name = room->get<std::string>();
            Resumable log{std::move(entries), recorder(path, true)};
            if (const auto same = std::ranges::find(latest, name, &Found::room); same != latest.end()) same->log = std::move(log);
            else latest.push_back({name, std::move(log)});
        } catch (const std::exception& e) {  // a damaged file does not block the others
            log(Level::error, "iraklia.gamelog", "journal ignoré : " + path.filename().string() + " : " + e.what());
        }
    }
    std::vector<Resumable> out;
    for (auto& f : latest) out.push_back(std::move(f.log));
    return out;
}

}  // namespace iraklia::server
