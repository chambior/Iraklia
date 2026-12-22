#include "log.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>

namespace iraklia::server {

double now() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

void log(Level level, const std::string& name, const std::string& text) {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const std::time_t seconds = static_cast<std::time_t>(ms / 1000);
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &seconds);
#else
    localtime_r(&seconds, &t);
#endif
    char when[32];
    std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &t);
    static constexpr const char* names[] = {"INFO", "WARNING", "ERROR"};
    std::string line = text;
    for (char& c : line)
        if (static_cast<unsigned char>(c) < 32) c = ' ';  // one line per message, whatever a player sends
    std::fprintf(stderr, "%s,%03d %s %s : %s\n", when, static_cast<int>(ms % 1000), names[static_cast<int>(level)], name.c_str(), line.c_str());
    std::fflush(stderr);
}

}  // namespace iraklia::server
