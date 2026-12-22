#include "swap.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>

#include "error.hpp"
#include "sha256.hpp"

namespace iraklia::update {

namespace fs = std::filesystem;

fs::path from_utf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

namespace {

// On Windows an antivirus may hold a file for a moment: a few tries before giving up.
void move(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    for (int i = 0; i < 20; ++i) {
        fs::rename(from, to, ec);
        if (!ec) return;
#ifndef _WIN32
        break;
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    throw Error(Code::write, "cannot move " + from.filename().string() + ": " + ec.message());
}

void write(const fs::path& p, const std::string& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out) throw Error(Code::write, "cannot write " + p.filename().string());
}

struct Paths {
    fs::path work, fresh, old, journal;
    explicit Paths(const fs::path& game) : work(game / kWorkDir), fresh(work / "new"), old(work / "old"), journal(work / "journal") {}
};

}  // namespace

std::optional<Manifest> installed_manifest(const fs::path& game) { return parse_manifest(read_file(game / kManifest)); }

Manifest stage(const fs::path& game, const std::vector<Entry>& entries) {
    const auto list = std::ranges::find(entries, std::string(kManifest), &Entry::path);
    if (list == entries.end()) throw Error(Code::archive, "no file list in the archive");
    auto manifest = parse_manifest(list->data);
    if (!manifest) throw Error(Code::archive, "unreadable file list in the archive");
    if (entries.size() != manifest->files.size() + 1) throw Error(Code::archive, "the archive does not match its file list");
    for (const auto& e : entries) {
        if (e.path == kManifest) continue;
        const auto f = manifest->files.find(e.path);
        if (f == manifest->files.end() || f->second != sha256(e.data)) throw Error(Code::archive, "unexpected content: " + e.path);
    }
    const Paths p(game);
    std::error_code ec;
    fs::remove_all(p.fresh, ec);
    for (const auto& e : entries) {
        const auto to = p.fresh / from_utf8(e.path);
        write(to, e.data);
        if (e.executable)
            fs::permissions(to, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
    }
    return *std::move(manifest);
}

void swap(const fs::path& game, const Manifest& fresh, const std::string& last) {
    const Paths p(game);
    const auto before = installed_manifest(game);

    std::vector<std::string> put;
    for (const auto& [path, hash] : fresh.files) if (path != last) put.push_back(path);
    put.push_back(kManifest);
    if (fresh.files.contains(last)) put.push_back(last);

    try {
        write(p.journal, "");
        std::ofstream journal(p.journal, std::ios::binary | std::ios::app);
        const auto note = [&](char what, const std::string& path) {
            journal << what << ' ' << path << '\n';
            if (!journal.flush()) throw Error(Code::write, "cannot write the journal");
        };
        std::error_code ec;
        if (before)
            for (const auto& [path, hash] : before->files)
                if (!fresh.files.contains(path) && fs::exists(game / from_utf8(path), ec)) {
                    note('R', path);
                    move(game / from_utf8(path), p.old / from_utf8(path));
                }
        for (const auto& path : put) {
            const auto target = game / from_utf8(path);
            if (fs::exists(fs::symlink_status(target, ec))) {
                note('R', path);
                move(target, p.old / from_utf8(path));
            } else {
                note('A', path);
            }
            move(p.fresh / from_utf8(path), target);
        }
        journal.close();
    } catch (const Error&) {
        recover(game);
        throw;
    }
    std::error_code ec;
    fs::remove(p.journal, ec);  // from here on, the new version is the installed one
    if (ec) {
        recover(game);
        throw Error(Code::write, "cannot finish");
    }
    if (before)  // folders left empty by the removed files
        for (const auto& [path, hash] : before->files)
            if (!fresh.files.contains(path))
                for (auto dir = (game / from_utf8(path)).parent_path(); dir != game && fs::is_empty(dir, ec) && !ec; dir = dir.parent_path())
                    if (!fs::remove(dir, ec)) break;
}

void recover(const fs::path& game) {
    const Paths p(game);
    std::error_code ec;
    if (!fs::exists(p.journal, ec)) return;
    std::vector<std::pair<char, std::string>> steps;
    {
        std::ifstream in(p.journal, std::ios::binary);
        for (std::string line; std::getline(in, line);)
            if (line.size() > 2 && (safe_path(line.substr(2)))) steps.emplace_back(line[0], line.substr(2));
    }
    for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
        const auto target = game / from_utf8(it->second), kept = p.old / from_utf8(it->second);
        if (it->first == 'A') {
            // never there before: only remove what we put (still in `new/`: not put yet)
            if (!fs::exists(p.fresh / from_utf8(it->second), ec) && fs::exists(target, ec)) move(target, p.fresh / from_utf8(it->second));
        } else if (fs::exists(kept, ec)) {
            if (fs::exists(target, ec)) move(target, p.fresh / from_utf8(it->second));
            move(kept, target);
        }
    }
    fs::remove(p.journal, ec);
    if (ec) throw Error(Code::write, "cannot remove the journal");
}

bool clean(const fs::path& game) {
    const Paths p(game);
    std::error_code ec;
    if (fs::exists(p.journal, ec)) return false;
    fs::remove_all(p.work, ec);
    return !fs::exists(p.work, ec);
}

}  // namespace iraklia::update
