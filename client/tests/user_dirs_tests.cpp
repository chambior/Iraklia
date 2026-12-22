// The player's files go to the user's folders, never next to the executable (1.2).
#include "user_dirs.hpp"

#include <cstdio>
#include <iterator>

namespace fs = std::filesystem;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

static void set_env(const char* name, const fs::path& value) {
#ifdef _WIN32
    _wputenv_s(std::wstring(name, name + std::char_traits<char>::length(name)).c_str(), value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

static std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

int main() {
    const fs::path root = fs::temp_directory_path() / fs::path(u8"iraklia-user-dirs-été");
    fs::remove_all(root);
#ifdef _WIN32
    set_env("APPDATA", root / "roaming");
    set_env("LOCALAPPDATA", root / "local");
    const fs::path config = root / "roaming" / "Iraklia", state = root / "local" / "Iraklia";
#else
    set_env("HOME", root);
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("XDG_STATE_HOME");
    CHECK(iraklia::config_dir() == root / ".config" / "iraklia");
    CHECK(iraklia::state_dir() == root / ".local" / "state" / "iraklia");
    CHECK((fs::status(iraklia::config_dir()).permissions() & fs::perms::others_all) == fs::perms::none);
    set_env("XDG_CONFIG_HOME", "relative");  // ignored, as the XDG specification asks
    CHECK(iraklia::config_dir() == root / ".config" / "iraklia");
    set_env("XDG_CONFIG_HOME", root / "conf");
    set_env("XDG_STATE_HOME", root / "state");
    const fs::path config = root / "conf" / "iraklia", state = root / "state" / "iraklia";
#endif
    CHECK(iraklia::config_dir() == config && fs::is_directory(config));
    CHECK(iraklia::state_dir() == state && fs::is_directory(state));

    CHECK(iraklia::write_file(config / "a.json", "one, longer"));
    CHECK(iraklia::write_file(config / "a.json", "two"));
    CHECK(read(config / "a.json") == "two");
    CHECK(!fs::exists(config / "a.json.tmp"));
    fs::remove_all(root);
    std::puts("ok");
}
