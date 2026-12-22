// Iraklia server (docs/server.md). Same options as the Python server, plus --no-update and --version.
#include <atomic>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#else
#include <csignal>
#endif

#include "gamelog.hpp"
#include "hub.hpp"
#include "log.hpp"
#include "net.hpp"
#include "update.hpp"

namespace {

namespace fs = std::filesystem;
using namespace iraklia::server;

constexpr const char* kUsage =
    "usage: iraklia-server [--host HOST] [--port PORT] [--game-logs DIR | --no-game-logs] [--no-update]\n"
    "\n"
    "Iraklia server (WebSocket + MessagePack)\n"
    "\n"
    "  --host HOST      listen address (default 127.0.0.1: this computer only; 0.0.0.0: network)\n"
    "  --port PORT      default 39039\n"
    "  --game-logs DIR  game logs folder (default logs/games): games resume from them after a restart\n"
    "  --no-game-logs   do not record games\n"
    "  --no-update      do not look for a new version when starting\n"
    "  --version        print the version\n";

std::atomic<bool> stop{false};
std::atomic<bool> stopped{false};

struct Options {
    std::string host = "127.0.0.1";
    int port = 39039;
    std::optional<std::string> game_logs = "logs/games";
    bool update = true;
};

/// The options; or the exit code, if there is nothing to serve.
std::variant<Options, int> parse(const std::vector<std::string>& args) {
    Options o;
    const auto wrong = [](const std::string& why) {
        std::fprintf(stderr, "%s\niraklia-server: error: %s\n", kUsage, why.c_str());
        return 2;
    };
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::string name = args[i];
        std::optional<std::string> value;
        if (const auto eq = name.find('='); eq != name.npos) { value = name.substr(eq + 1); name.resize(eq); }
        const bool takes_value = name == "--host" || name == "--port" || name == "--game-logs";
        if (takes_value && !value) {
            if (++i == args.size()) return wrong(name + ": value missing");
            value = args[i];
        }
        if (!takes_value && value) return wrong("unknown option " + args[i]);
        if (name == "--host") o.host = *value;
        else if (name == "--game-logs") o.game_logs = *value;
        else if (name == "--no-game-logs") o.game_logs.reset();
        else if (name == "--no-update") o.update = false;
        else if (name == "--port") {
            const auto* end = value->data() + value->size();
            const auto r = std::from_chars(value->data(), end, o.port);
            if (r.ec != std::errc{} || r.ptr != end || o.port < 0 || o.port > 65535) return wrong("bad port " + *value);
        } else if (name == "--version") {
            std::puts(IRAKLIA_VERSION[0] ? IRAKLIA_VERSION : "dev");
            return 0;
        } else if (name == "--help" || name == "-h") {
            std::fputs(kUsage, stdout);
            return 0;
        } else return wrong("unknown option " + args[i]);
    }
    return o;
}

int run(const std::vector<std::string>& args, int argc, char** argv) {
    const auto parsed = parse(args);
    if (const auto* code = std::get_if<int>(&parsed)) return *code;
    const auto& o = std::get<Options>(parsed);
    if (o.update)
        if (const auto code = update_at_start(argc, argv)) return *code;
    log(Level::info, "iraklia", std::string("Iraklia ") + (IRAKLIA_VERSION[0] ? IRAKLIA_VERSION : "dev"));
    Lobby lobby;
    if (o.game_logs) {
        const fs::path folder(std::u8string(o.game_logs->begin(), o.game_logs->end()));
        lobby = Lobby(file_recorders(folder));
        std::error_code ec;
        if (fs::is_directory(folder, ec)) log(Level::info, "iraklia", "salons repris depuis les journaux : " + std::to_string(lobby.restore(load_resumable(folder))));
    }
    Hub hub(std::move(lobby));
    try {
        serve(hub, o.host, o.port, stop);
    } catch (const std::exception& e) {
        log(Level::error, "iraklia", e.what());
        return 1;
    }
    log(Level::info, "iraklia", "arrêt");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args;
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; wide && i < count; ++i) {
        const auto s = fs::path(wide[i]).u8string();
        args.emplace_back(s.begin(), s.end());
    }
    LocalFree(wide);
    SetConsoleCtrlHandler([](DWORD event) -> BOOL {
        stop = true;
        if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT)  // window closed: Windows kills us on return
            for (int i = 0; i < 40 && !stopped; ++i) Sleep(100);
        return TRUE;
    }, TRUE);
#else
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    struct sigaction action {};
    action.sa_handler = [](int) { stop = true; };
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
#endif
    const int code = run(args, argc, argv);
    stopped = true;
    return code;
}
