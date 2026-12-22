#include "update.hpp"

#include <cstdlib>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <unistd.h>
#endif

#include "archive.hpp"
#include "error.hpp"
#include "log.hpp"
#include "release.hpp"
#include "swap.hpp"
#include "system.hpp"

namespace iraklia::server {

namespace {

namespace up = iraklia::update;
constexpr const char* kLog = "iraklia.update";
#ifdef _WIN32
constexpr const char* kServerExe = "iraklia-server.exe";
#else
constexpr const char* kServerExe = "iraklia-server";
#endif

/// Runs the new version in our place. Returns only if it cannot (Linux), or when it has ended (Windows).
std::optional<int> run_again(const std::filesystem::path& exe, [[maybe_unused]] char** argv) {
#ifdef _WIN32
    SetEnvironmentVariableW(L"IRAKLIA_SERVER_UPDATED", L"1");
    // If this process is stopped, the new one stops with it.
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    std::wstring line = GetCommandLineW();
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    SetConsoleCtrlHandler([](DWORD) -> BOOL { return TRUE; }, TRUE);  // Ctrl+C: the new one stops, we follow
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
        log(Level::error, kLog, "la nouvelle version ne démarre pas : erreur " + std::to_string(GetLastError()));
        return 1;
    }
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    return static_cast<int>(code);
#else
    ::setenv("IRAKLIA_SERVER_UPDATED", "1", 1);
    ::execv(exe.c_str(), argv);
    log(Level::error, kLog, std::string("la nouvelle version ne démarre pas : ") + std::strerror(errno));
    return 1;
#endif
}

bool just_updated() {
#ifdef _WIN32
    return GetEnvironmentVariableW(L"IRAKLIA_SERVER_UPDATED", nullptr, 0) > 0;
#else
    return std::getenv("IRAKLIA_SERVER_UPDATED") != nullptr;
#endif
}

}  // namespace

std::optional<int> update_at_start([[maybe_unused]] int argc, char** argv) {
    const auto own = up::parse_version(IRAKLIA_VERSION);
    if (!own) return std::nullopt;  // development version
    const auto exe = up::own_executable();
    const auto folder = exe.parent_path();
    try {
        up::recover(folder);  // power cut during the last update
        up::clean(folder);
        if (just_updated() || !up::installed_manifest(folder)) return std::nullopt;  // once; not one of our packages
        const auto release = up::fetch_latest();
        if (!(release.version > *own)) return std::nullopt;
        if (!up::writable(folder)) {
            log(Level::warning, kLog, "version " + release.text + " disponible, mais le dossier du serveur n'est pas modifiable : " + up::kReleasePage);
            return std::nullopt;
        }
        log(Level::info, kLog, "mise à jour : " + std::string(IRAKLIA_VERSION) + " -> " + release.text);
        const auto fresh = up::stage(folder, up::read_archive(up::download(release.asset(release.server_name()), {})));
        if (fresh.version != release.version || !fresh.files.contains(kServerExe)) throw up::Error(up::Code::archive, "not this version of the server");
        up::swap(folder, fresh, kServerExe);
        up::clean(folder);  // Windows: this program is still in use, removed at the next start
    } catch (const std::exception& e) {  // no network, damaged file…: the files are as before
        log(Level::warning, kLog, std::string("pas de mise à jour : ") + e.what());
        return std::nullopt;
    }
    return run_again(folder / kServerExe, argv);
}

}  // namespace iraklia::server
