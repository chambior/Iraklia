#include "http.hpp"

#include <algorithm>
#include <cstdint>

#include "error.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#else
#include <dlfcn.h>
#endif

namespace iraklia::update {

namespace {
#ifdef IRAKLIA_UPDATE_TEST
constexpr bool kPlainHttp = true;  // local test server
#else
constexpr bool kPlainHttp = false;
#endif
constexpr const char* kUserAgent = "Iraklia-updater";
}  // namespace

#ifdef _WIN32

namespace {
struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET handle) : h(handle) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
[[noreturn]] void fail(const char* step) {
    throw Error(Code::network, std::string(step) + ": error " + std::to_string(GetLastError()));
}
}  // namespace

std::string http_get(const std::string& url, std::size_t max_size, const std::function<bool(int)>& progress) {
    const std::wstring wide(url.begin(), url.end());  // our URLs are ASCII
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256], path[2048];
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) fail("address");
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && !kPlainHttp) throw Error(Code::network, "not an https address");

    const std::wstring agent(kUserAgent, kUserAgent + std::char_traits<char>::length(kUserAgent));
    const Handle session(WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
    if (!session.h) fail("open");
    WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 20000);
    const Handle connection(WinHttpConnect(session.h, host, parts.nPort, 0));
    if (!connection.h) fail("connect");
    // Redirections (GitHub sends to its storage) never go from https to http: WinHTTP's default policy.
    const Handle request(WinHttpOpenRequest(connection.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request.h) fail("request");
    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0)) fail("send");
    if (!WinHttpReceiveResponse(request.h, nullptr)) fail("answer");
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr)) fail("status");
    if (status != 200) throw Error(Code::network, "http status " + std::to_string(status));
    std::uint64_t total = 0;
    wchar_t length[32];
    size = sizeof(length);
    if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, nullptr, length, &size, nullptr)) total = _wcstoui64(length, nullptr, 10);
    if (total > max_size) throw Error(Code::network, "file too large");

    std::string data;
    data.reserve(static_cast<std::size_t>(total));
    std::string buffer(1 << 16, '\0');
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(request.h, buffer.data(), static_cast<DWORD>(buffer.size()), &got)) fail("read");
        if (got == 0) break;
        if (data.size() + got > max_size) throw Error(Code::network, "file too large");
        data.append(buffer, 0, got);
        if (progress && !progress(total ? static_cast<int>(data.size() * 100 / total) : 0)) throw Error(Code::cancelled, "cancelled");
    }
    if (total && data.size() != total) throw Error(Code::network, "download cut");
    return data;
}

#else

namespace {

// The few libcurl functions used (stable ABI since 7.x): no header or link needed to build the game.
using curl_t = void;
struct Curl {
    curl_t* (*init)() = nullptr;
    int (*setopt)(curl_t*, int, ...) = nullptr;
    int (*perform)(curl_t*) = nullptr;
    void (*cleanup)(curl_t*) = nullptr;
    const char* (*error)(int) = nullptr;
};

const Curl& curl() {
    static const Curl c = [] {
        Curl f;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4"}) {
            void* lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (!lib) continue;
            f.init = reinterpret_cast<decltype(f.init)>(dlsym(lib, "curl_easy_init"));
            f.setopt = reinterpret_cast<decltype(f.setopt)>(dlsym(lib, "curl_easy_setopt"));
            f.perform = reinterpret_cast<decltype(f.perform)>(dlsym(lib, "curl_easy_perform"));
            f.cleanup = reinterpret_cast<decltype(f.cleanup)>(dlsym(lib, "curl_easy_cleanup"));
            f.error = reinterpret_cast<decltype(f.error)>(dlsym(lib, "curl_easy_strerror"));
            if (f.init && f.setopt && f.perform && f.cleanup && f.error) return f;
        }
        return Curl{};
    }();
    return c;
}

// Option numbers of curl/curl.h
enum : int {
    kWriteData = 10001, kUrl = 10002, kWriteFunction = 20011, kUserAgentOpt = 10018, kLowSpeedLimit = 19, kLowSpeedTime = 20,
    kNoProgress = 43, kFailOnError = 45, kFollowLocation = 52, kMaxRedirs = 68, kConnectTimeout = 78, kNoSignal = 99,
    kProtocols = 181, kRedirProtocols = 182, kXferInfoData = 10057, kXferInfoFunction = 20219
};

struct Transfer {
    std::string data;
    std::size_t max_size = 0;
    const std::function<bool(int)>* progress = nullptr;
    bool cancelled = false;
};

std::size_t on_data(char* p, std::size_t size, std::size_t count, void* user) {
    auto& t = *static_cast<Transfer*>(user);
    if (t.data.size() + size * count > t.max_size) return 0;  // stops the transfer
    t.data.append(p, size * count);
    return size * count;
}

int on_progress(void* user, long long total, long long now, long long, long long) {
    auto& t = *static_cast<Transfer*>(user);
    if (*t.progress && !(*t.progress)(total > 0 ? static_cast<int>(now * 100 / total) : 0)) t.cancelled = true;
    return t.cancelled ? 1 : 0;
}

}  // namespace

std::string http_get(const std::string& url, std::size_t max_size, const std::function<bool(int)>& progress) {
    const Curl& c = curl();
    if (!c.init) throw Error(Code::network, "libcurl not found");
    curl_t* h = c.init();
    if (!h) throw Error(Code::network, "libcurl");
    Transfer t;
    t.max_size = max_size;
    t.progress = &progress;
    constexpr long kHttp = 1, kHttps = 2;
    const long protocols = kPlainHttp ? kHttp | kHttps : kHttps;
    c.setopt(h, kUrl, url.c_str());
    c.setopt(h, kUserAgentOpt, kUserAgent);
    c.setopt(h, kProtocols, protocols);
    c.setopt(h, kRedirProtocols, protocols);
    c.setopt(h, kFollowLocation, 1L);
    c.setopt(h, kMaxRedirs, 5L);
    c.setopt(h, kFailOnError, 1L);
    c.setopt(h, kNoSignal, 1L);
    c.setopt(h, kConnectTimeout, 10L);
    c.setopt(h, kLowSpeedLimit, 100L);
    c.setopt(h, kLowSpeedTime, 20L);
    c.setopt(h, kWriteFunction, &on_data);
    c.setopt(h, kWriteData, static_cast<void*>(&t));
    c.setopt(h, kNoProgress, 0L);
    c.setopt(h, kXferInfoFunction, &on_progress);
    c.setopt(h, kXferInfoData, static_cast<void*>(&t));
    const int result = c.perform(h);
    c.cleanup(h);
    if (t.cancelled) throw Error(Code::cancelled, "cancelled");
    if (result != 0) throw Error(Code::network, c.error(result));
    return std::move(t.data);
}

#endif

}  // namespace iraklia::update
