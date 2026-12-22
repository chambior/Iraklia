#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <thread>

#include "status.hpp"
#include "swap.hpp"
#include "system.hpp"

namespace iraklia::update {

namespace fs = std::filesystem;

namespace {

class UnixProcess : public Process {
public:
    explicit UnixProcess(pid_t pid) : pid_(pid) {}
    bool running() override {
        if (!done_) {
            int status = 0;
            const pid_t r = waitpid(pid_, &status, WNOHANG);
            if (r == pid_) finish(status);
            else if (r < 0 && errno != EINTR) done_ = true;
        }
        return !done_;
    }
    int wait() override {
        while (!done_) {
            int status = 0;
            const pid_t r = waitpid(pid_, &status, 0);
            if (r == pid_) finish(status);
            else if (r < 0 && errno != EINTR) done_ = true;
        }
        return code_;
    }
    void kill() override {
        if (running()) ::kill(pid_, SIGKILL);
        wait();
    }

private:
    void finish(int status) {
        done_ = true;
        code_ = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
    pid_t pid_;
    bool done_ = false;
    int code_ = 1;
};

}  // namespace

fs::path own_executable() {
    std::error_code ec;
    auto p = fs::read_symlink("/proc/self/exe", ec);
    return p;
}

unsigned long own_pid() { return static_cast<unsigned long>(getpid()); }

bool writable(const fs::path& dir) {
    const auto probe = dir / (".iraklia-write-test-" + std::to_string(getpid()));
    const int fd = open(probe.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    close(fd);
    unlink(probe.c_str());
    return true;
}

std::unique_ptr<Process> start(const fs::path& exe, const std::vector<std::string>& args, const fs::path& cwd) {
    std::vector<std::string> all{exe.string()};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& a : all) argv.push_back(a.data());
    argv.push_back(nullptr);
    int fds[2];  // tells whether exec worked: closed by it, written otherwise
    if (pipe2(fds, O_CLOEXEC) != 0) return nullptr;
    const pid_t pid = fork();
    if (pid == 0) {
        setsid();  // survives the game and its terminal
        if (chdir(cwd.c_str()) == 0) execv(exe.c_str(), argv.data());
        const char failed = 1;
        [[maybe_unused]] const auto n = write(fds[1], &failed, 1);
        _exit(127);
    }
    close(fds[1]);
    char failed = 0;
    const bool ok = pid > 0 && read(fds[0], &failed, 1) == 0;
    close(fds[0]);
    if (ok) return std::make_unique<UnixProcess>(pid);
    if (pid > 0) waitpid(pid, nullptr, 0);
    return nullptr;
}

std::unique_ptr<Process> start_elevated(const fs::path&, const std::vector<std::string>&) { return nullptr; }

Watch::Watch(unsigned long pid) : pid_(pid) {}
Watch::~Watch() = default;
bool Watch::wait(int seconds) {
    const auto pid = static_cast<pid_t>(pid_);
    const bool parent = getppid() == pid;
    for (int i = 0; i < seconds * 20; ++i) {
        // parent: seen as soon as it ends, even if nobody has collected it yet
        if (parent ? getppid() != pid : (kill(pid, 0) != 0 && errno == ESRCH)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

bool other_instance(const fs::path& exe) {
    std::error_code ec;
    for (fs::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (name.find_first_not_of("0123456789") != std::string::npos || name == std::to_string(getpid())) continue;
        std::error_code unreadable;
        if (fs::read_symlink(it->path() / "exe", unreadable) == exe && !unreadable) return true;
    }
    return false;
}

void open_page(const std::string& url) {
    const pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) {
            setsid();
            execlp("xdg-open", "xdg-open", url.c_str(), static_cast<char*>(nullptr));
            _exit(127);
        }
        _exit(0);
    }
    if (pid > 0) waitpid(pid, nullptr, 0);
}

bool open_program(const fs::path&) { return false; }
void set_installed_version(const fs::path&, const std::string&) {}
void remove_later(const fs::path&) {}

// --- Status: a small file in the temporary folder ------------------------------------------------------

std::unique_ptr<Status> Status::map(const std::string& name, bool create) {
    std::string path = name;
    const int fd = create ? mkstemp(path.data()) : ::open(path.c_str(), O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return nullptr;
    void* p = MAP_FAILED;
    if (!create || ftruncate(fd, sizeof(Shared)) == 0) p = mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) {
        if (create) unlink(path.c_str());
        return nullptr;
    }
    std::unique_ptr<Status> s(new Status);
    s->name_ = path;
    s->owner_ = create;
    s->shared_ = static_cast<Shared*>(p);
    return s;
}

std::unique_ptr<Status> Status::create() {
    std::error_code ec;
    const auto dir = fs::temp_directory_path(ec);
    return map(((ec ? fs::path("/tmp") : dir) / "iraklia-update-XXXXXX").string(), true);
}

std::unique_ptr<Status> Status::open(const std::string& name) { return map(name, false); }

Status::~Status() {
    if (shared_) munmap(shared_, sizeof(Shared));
    if (owner_) unlink(name_.c_str());
}

}  // namespace iraklia::update
#endif
