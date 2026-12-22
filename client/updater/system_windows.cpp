#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <sddl.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include "manifest.hpp"
#include "status.hpp"
#include "swap.hpp"
#include "system.hpp"

namespace iraklia::update {

namespace fs = std::filesystem;

namespace {

std::wstring widen(const std::string& s) { return from_utf8(s).wstring(); }

// Quotes one argument the way CommandLineToArgvW and the C runtime read it back.
std::wstring quote(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    std::size_t slashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L'"';
}

std::wstring join(const std::vector<std::string>& args) {
    std::wstring out;
    for (const auto& a : args) out += (out.empty() ? L"" : L" ") + quote(widen(a));
    return out;
}

class WinProcess : public Process {
public:
    explicit WinProcess(HANDLE h) : h_(h) {}
    ~WinProcess() override { CloseHandle(h_); }
    bool running() override { return WaitForSingleObject(h_, 0) == WAIT_TIMEOUT; }
    int wait() override {
        WaitForSingleObject(h_, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(h_, &code);
        return static_cast<int>(code);
    }
    void kill() override {
        TerminateProcess(h_, 1);
        WaitForSingleObject(h_, 5000);
    }

private:
    HANDLE h_;
};

std::wstring image_of(DWORD pid) {
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return {};
    wchar_t path[32768];
    DWORD size = 32768;
    const bool ok = QueryFullProcessImageNameW(p, 0, path, &size);
    CloseHandle(p);
    return ok ? std::wstring(path, size) : std::wstring{};
}

}  // namespace

fs::path own_executable() {
    static wchar_t path[32768];
    const DWORD size = GetModuleFileNameW(nullptr, path, 32768);
    return fs::path(std::wstring(path, size));
}

unsigned long own_pid() { return GetCurrentProcessId(); }

bool writable(const fs::path& dir) {
    const auto probe = dir / (L".iraklia-write-test-" + std::to_wstring(GetCurrentProcessId()));
    const HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

std::unique_ptr<Process> start(const fs::path& exe, const std::vector<std::string>& args, const fs::path& cwd) {
    std::wstring line = quote(exe.wstring());
    if (!args.empty()) line += L" " + join(args);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    DWORD type = 0;
    if (!GetBinaryTypeW(exe.c_str(), &type) || type != SCS_64BIT_BINARY) return nullptr;
    // For a damaged program, Windows may open a message box and make us wait until it is closed: only the error.
    DWORD mode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &mode);
    const BOOL started = CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS | CREATE_DEFAULT_ERROR_MODE, nullptr,
                                        cwd.c_str(), &si, &pi);
    SetThreadErrorMode(mode, nullptr);
    if (!started) return nullptr;
    AllowSetForegroundWindow(pi.dwProcessId);  // so that the administrator prompt, then the game, come to the front
    CloseHandle(pi.hThread);
    return std::make_unique<WinProcess>(pi.hProcess);
}

std::unique_ptr<Process> start_elevated(const fs::path& exe, const std::vector<std::string>& args) {
    const auto parameters = join(args);
    const auto dir = exe.parent_path();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = parameters.c_str();
    info.lpDirectory = dir.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) return nullptr;
    return std::make_unique<WinProcess>(info.hProcess);
}

Watch::Watch(unsigned long pid) : pid_(pid), handle_(OpenProcess(SYNCHRONIZE, FALSE, pid)) {}
Watch::~Watch() { if (handle_) CloseHandle(handle_); }
bool Watch::wait(int seconds) {
    if (!handle_) return image_of(pid_).empty();  // already closed, or not ours to watch
    return WaitForSingleObject(handle_, static_cast<DWORD>(seconds) * 1000) == WAIT_OBJECT_0;
}

bool other_instance(const fs::path& exe) {
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    bool found = false;
    const auto name = exe.filename().wstring(), full = exe.wstring();
    for (BOOL more = Process32FirstW(list, &e); more && !found; more = Process32NextW(list, &e))
        if (e.th32ProcessID != GetCurrentProcessId() && _wcsicmp(e.szExeFile, name.c_str()) == 0)
            found = _wcsicmp(image_of(e.th32ProcessID).c_str(), full.c_str()) == 0;
    CloseHandle(list);
    return found;
}

void open_page(const std::string& url) { ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

bool open_program(const fs::path& exe) {
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, exe.parent_path().c_str(), SW_SHOWNORMAL)) > 32;
}

void set_installed_version(const fs::path& game, const std::string& version) {
    // Key written by Inno Setup (tools/installer.iss, AppId)
    constexpr const wchar_t* kKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{6F0E3B52-7C1D-4E0B-9B43-1A5C0D7E2F61}_is1";
    for (const HKEY root : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER}) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(root, kKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) continue;
        wchar_t dir[4096];
        DWORD size = sizeof(dir);
        std::error_code ec;
        if (RegGetValueW(key, nullptr, L"InstallLocation", RRF_RT_REG_SZ, nullptr, dir, &size) == ERROR_SUCCESS && fs::equivalent(dir, game, ec)) {
            const auto v = widen(version);
            RegSetValueExW(key, L"DisplayVersion", 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()), static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
        }
        RegCloseKey(key);
    }
}

void remove_later(const fs::path& dir) {
    std::error_code ec;
    std::vector<fs::path> left;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) left.push_back(it->path());
    for (auto p = left.rbegin(); p != left.rend(); ++p) MoveFileExW(p->c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    MoveFileExW(dir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
}

// --- Status -------------------------------------------------------------------------------------------

std::unique_ptr<Status> Status::map(const std::string& name, bool create) {
    const auto wide = widen(name);
    HANDLE h = nullptr;
    if (create) {
        // The player, the administrators (the updater may run under another account) and the system.
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, FALSE};
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;OW)(A;;GA;;;BA)(A;;GA;;;SY)", SDDL_REVISION_1, &sa.lpSecurityDescriptor, nullptr))
            return nullptr;
        h = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(Shared), wide.c_str());
        const bool taken = GetLastError() == ERROR_ALREADY_EXISTS;
        LocalFree(sa.lpSecurityDescriptor);
        if (h && taken) { CloseHandle(h); return nullptr; }
    } else {
        h = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, wide.c_str());
    }
    if (!h) return nullptr;
    void* p = MapViewOfFile(h, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Shared));
    if (!p) { CloseHandle(h); return nullptr; }
    std::unique_ptr<Status> s(new Status);
    s->name_ = name;
    s->handle_ = h;
    s->owner_ = create;
    s->shared_ = static_cast<Shared*>(p);  // zeroed by the system
    return s;
}

std::unique_ptr<Status> Status::create() {
    static int count = 0;
    return map("Local\\IrakliaUpdate-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()) + "-" + std::to_string(++count), true);
}

std::unique_ptr<Status> Status::open(const std::string& name) { return name.starts_with("Local\\IrakliaUpdate-") ? map(name, false) : nullptr; }

Status::~Status() {
    if (shared_) UnmapViewOfFile(shared_);
    if (handle_) CloseHandle(handle_);
}

}  // namespace iraklia::update
#endif
