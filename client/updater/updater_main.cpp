// iraklia-update: replaces the game of its own folder by the latest release (docs/updates.md).
//
//     iraklia-update --pid <game> --status <name>
//
// Started by the game when the player clicks `Mettre à jour`. It downloads and checks everything while the game
// is still open, says it is ready, waits for the game to close, swaps the files (itself included), then starts
// the game again. If the folder needs administrator rights, it starts a second copy of itself with them
// (`--elevated`), which does the work; this one waits, then starts the game with the player's normal rights.
//
// The elevated copy trusts nothing it is given: the folder is its own, and it asks GitHub itself.
#include <cstdlib>
#include <fstream>
#include <string>

#include "archive.hpp"
#include "error.hpp"
#include "release.hpp"
#include "status.hpp"
#include "swap.hpp"
#include "system.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

namespace up = iraklia::update;
namespace fs = std::filesystem;
using up::Code;
using up::State;

struct Options {
    unsigned long pid = 0;
    std::string status;
    bool elevated = false;
};

// Kept in the game folder, last update only.
void log(const fs::path& game, const std::string& line, bool first = false) {
    std::ofstream out(game / "update.log", first ? std::ios::trunc : std::ios::app);
    out << line << '\n';
}

// Returns true once the new version is in place.
bool work(const fs::path& game, const Options& o, up::Status& status) {
    log(game, "update of the game", true);
    bool closing = false;
    try {
        up::Watch player(o.pid);
        up::recover(game);
        up::clean(game);
        const auto progress = [&](int percent) {
            status.set_percent(percent);
            return !status.cancelled();
        };
        status.set(State::downloading);
        const auto release = up::fetch_latest();
        log(game, "latest release: " + release.text);
        const auto installed = up::installed_manifest(game);
        if (installed && release.version < installed->version) throw up::Error(Code::release, "older than the installed version");
        const auto data = up::download(release.asset(release.package_name()), progress);
        status.set(State::unpacking);
        const auto fresh = up::stage(game, up::read_archive(data));
        if (fresh.version != release.version) throw up::Error(Code::archive, "wrong version in the archive");
        if (!fresh.files.contains(up::kGameExe) || !fresh.files.contains(up::kUpdaterExe)) throw up::Error(Code::archive, "no game in the archive");
        if (status.cancelled()) throw up::Error(Code::cancelled, "cancelled");
        closing = true;
        status.set(State::ready);
        if (o.pid && !player.wait(60)) throw up::Error(Code::busy, "the game did not close");
        up::swap(game, fresh, up::kGameExe);
        up::set_installed_version(game, release.text);
        log(game, "done");
    } catch (const up::Error& e) {
        log(game, std::string("failed: ") + e.what());
        if (!closing || e.code == Code::busy) status.fail(e.code);
        up::clean(game);
        return false;
    } catch (const std::exception& e) {
        log(game, std::string("failed: ") + e.what());
        if (!closing) status.fail(Code::write);
        return false;
    }
    if (!up::clean(game) && o.elevated) up::remove_later(game / up::kWorkDir);
    return true;
}

int run(const Options& o) {
    const auto self = up::own_executable();
    const auto game = self.parent_path();
    const auto status = up::Status::open(o.status);
    if (!status) return 2;
    if (o.elevated) return work(game, o, *status) ? 0 : 1;

    status->set(State::started);
    bool updated = false;
    if (up::writable(game)) updated = work(game, o, *status);
    else {
        status->set(State::elevating);
        const auto child = up::start_elevated(self, {"--pid", std::to_string(o.pid), "--status", o.status, "--elevated"});
        if (!child) {
#ifdef _WIN32
            status->fail(Code::refused);
#else
            status->fail(Code::write);
#endif
            return 1;
        }
        updated = child->wait() == 0;
        // stopped without a word (killed): the game must not wait forever
        if (!updated && status->state() != State::ready && status->state() != State::failed) status->fail(Code::updater);
    }
    // Closed for us: the game starts again, new or, after a failure, as it was. Still open: nothing to do.
    if (updated || status->state() == State::ready) return up::start(game / up::kGameExe, {}, game) ? (updated ? 0 : 1) : 3;
    return 1;
}

Options parse(const std::vector<std::string>& args) {
    Options o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--elevated") o.elevated = true;
        if (i + 1 < args.size() && args[i] == "--pid") o.pid = std::strtoul(args[i + 1].c_str(), nullptr, 10);
        if (i + 1 < args.size() && args[i] == "--status") o.status = args[i + 1];
    }
    return o;
}

}  // namespace

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> args;
    for (int i = 1; wide && i < count; ++i) {
        const auto s = fs::path(wide[i]).u8string();
        args.emplace_back(s.begin(), s.end());
    }
    LocalFree(wide);
#else
int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
#endif
    const auto o = parse(args);
    if (o.status.empty()) {  // started by hand: the game does it
        up::start(up::own_executable().parent_path() / up::kGameExe, {}, up::own_executable().parent_path());
        return 0;
    }
    return run(o);
}
