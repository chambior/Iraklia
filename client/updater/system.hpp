// What the update needs from the system: processes, administrator rights, web page.
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace iraklia::update {

#ifdef _WIN32
inline constexpr const char* kGameExe = "iraklia-client.exe";
inline constexpr const char* kUpdaterExe = "iraklia-update.exe";
#else
inline constexpr const char* kGameExe = "iraklia-client";
inline constexpr const char* kUpdaterExe = "iraklia-update";
#endif

std::filesystem::path own_executable();
unsigned long own_pid();

// Can files be created there without more rights? (Tried for real.)
bool writable(const std::filesystem::path& dir);

class Process {
public:
    virtual ~Process() = default;
    virtual bool running() = 0;
    virtual int wait() = 0;  // exit code
    virtual void kill() = 0;
};

// Starts a program without a window of its own; nullptr on failure. Arguments are UTF-8.
std::unique_ptr<Process> start(const std::filesystem::path& exe, const std::vector<std::string>& args, const std::filesystem::path& cwd);

// Windows: the same with administrator rights (the system asks the player); nullptr if refused. Linux: nullptr.
std::unique_ptr<Process> start_elevated(const std::filesystem::path& exe, const std::vector<std::string>& args);

// Waits for the end of the process that started us (or `pid`). False after `seconds`.
class Watch {
public:
    explicit Watch(unsigned long pid);
    ~Watch();
    Watch(const Watch&) = delete;
    Watch& operator=(const Watch&) = delete;
    bool wait(int seconds);

private:
    unsigned long pid_;
    void* handle_ = nullptr;
};

// Is the same program running elsewhere, from the same file?
bool other_instance(const std::filesystem::path& exe);

void open_page(const std::string& url);
// Windows: opens a program as a double-click does (an installer asks for administrator rights by itself).
bool open_program(const std::filesystem::path& exe);

// Windows: version shown in the installed programs list, if `game` was installed by our installer.
void set_installed_version(const std::filesystem::path& game, const std::string& version);
// Windows: deletes at the next restart what is still in use (needs administrator rights).
void remove_later(const std::filesystem::path& dir);

}  // namespace iraklia::update
