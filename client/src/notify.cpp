// Taskbar flashing (Windows): kept separate so that <windows.h> does not touch the rest.
#include "notify.hpp"

#include "i18n.hpp"

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>

namespace iraklia {

void flash_taskbar(sf::WindowHandle window) {
    FLASHWINFO info{};
    info.cbSize = sizeof(info);
    info.hwnd = static_cast<HWND>(window);
    info.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;  // until the window comes back to the foreground
    FlashWindowEx(&info);
}

namespace {

std::string utf8(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

BOOL CALLBACK collect(HMONITOR handle, HDC, LPRECT, LPARAM out) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(handle, &info)) return TRUE;
    Monitor m;
    m.id = utf8(info.szDevice);
    m.position = {info.rcMonitor.left, info.rcMonitor.top};
    m.size = {static_cast<unsigned>(info.rcMonitor.right - info.rcMonitor.left),
              static_cast<unsigned>(info.rcMonitor.bottom - info.rcMonitor.top)};
    m.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    // Windows number: the end of "\\.\DISPLAY2"
    const auto digit = m.id.find_first_of("0123456789");
    const std::string number = digit == std::string::npos ? m.id : m.id.substr(digit);
    m.label = i18n::trf(m.primary ? "Écran {} — {} × {} (principal)" : "Écran {} — {} × {}",
                        {number, i18n::num(m.size.x), i18n::num(m.size.y)});
    reinterpret_cast<std::vector<Monitor>*>(out)->push_back(std::move(m));
    return TRUE;
}

}  // namespace

std::vector<Monitor> monitors() {
    std::vector<Monitor> list;
    EnumDisplayMonitors(nullptr, nullptr, collect, reinterpret_cast<LPARAM>(&list));
    std::sort(list.begin(), list.end(), [](const Monitor& a, const Monitor& b) {
        return a.id.size() != b.id.size() ? a.id.size() < b.id.size() : a.id < b.id;  // DISPLAY2 before DISPLAY10
    });
    if (list.empty()) list.push_back({"desktop", i18n::tr("Écran"), {0, 0}, sf::VideoMode::getDesktopMode().size, true});
    return list;
}

std::string monitor_of(sf::WindowHandle window) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(MonitorFromWindow(static_cast<HWND>(window), MONITOR_DEFAULTTOPRIMARY), &info)) return {};
    return utf8(info.szDevice);
}

}  // namespace iraklia
#endif
