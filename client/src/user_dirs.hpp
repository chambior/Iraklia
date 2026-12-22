// Where the client keeps the player's files (1.2): not next to the executable, which may be in Program Files
// and is replaced by updates.
//   Windows: %APPDATA%\Iraklia (settings, session, window layout), %LOCALAPPDATA%\Iraklia (logs, update state)
//   Linux:   $XDG_CONFIG_HOME/iraklia (~/.config), $XDG_STATE_HOME/iraklia (~/.local/state)
//   Browser: the current directory (client/web/persist.pre.js keeps these files in IndexedDB)
#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace iraklia {

namespace user_dirs_detail {

inline std::filesystem::path env_dir(const char* name) {
#ifdef _WIN32
    std::wstring wide(name, name + std::char_traits<char>::length(name));  // ASCII names
    std::size_t size = 0;
    wchar_t buffer[1024];
    if (_wgetenv_s(&size, buffer, wide.c_str()) != 0 || size == 0) return {};
    const std::filesystem::path p(buffer);
#else
    const char* value = std::getenv(name);
    if (!value) return {};
    const std::filesystem::path p(value);
#endif
    return p.is_absolute() ? p : std::filesystem::path{};  // XDG: a relative path is ignored
}

// The folder, created if needed; the current directory if that is impossible (the game still runs).
inline std::filesystem::path ensure(const std::filesystem::path& dir) {
    if (dir.empty()) return {};
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (!std::filesystem::is_directory(dir, ec)) return {};
#ifndef _WIN32
    // the session holds the seat token: readable by the player only
    std::filesystem::permissions(dir, std::filesystem::perms::owner_all, ec);
#endif
    return dir;
}

inline std::filesystem::path pick([[maybe_unused]] const char* windows, [[maybe_unused]] const char* xdg,
                                  [[maybe_unused]] const char* home_fallback) {
#if defined(__EMSCRIPTEN__)
    return {};
#elif defined(_WIN32)
    const auto base = env_dir(windows);
    return base.empty() ? base : base / "Iraklia";
#else
    if (const auto base = env_dir(xdg); !base.empty()) return base / "iraklia";
    const auto home = env_dir("HOME");
    return home.empty() ? home : home / home_fallback / "iraklia";
#endif
}

}  // namespace user_dirs_detail

// Settings, session, ImGui window layout.
inline std::filesystem::path config_dir() {
    return user_dirs_detail::ensure(user_dirs_detail::pick("APPDATA", "XDG_CONFIG_HOME", ".config"));
}

// Logs and update state.
inline std::filesystem::path state_dir() {
    return user_dirs_detail::ensure(user_dirs_detail::pick("LOCALAPPDATA", "XDG_STATE_HOME", ".local/state"));
}

// Writes the whole file or leaves the old one: two games may run at once (the last one to save wins).
inline bool write_file(const std::filesystem::path& path, const std::string& text) {
#ifndef __EMSCRIPTEN__
    auto temp = path;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) return false;
    }
    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    if (!ec) return true;
    std::filesystem::remove(temp, ec);
#endif
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    return static_cast<bool>(out.flush());
}

}  // namespace iraklia
