// Stands for the game in update_e2e.py: same update code (client/updater/session.hpp), no window.
// Its version is in version.txt next to it. `--go`: asks for the update, as a click would.
#include "session.hpp"
#include "swap.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>

int main(int argc, char** argv) {
    using iraklia::update::Session;
    using namespace std::chrono_literals;
#ifdef _MSC_VER
#pragma warning(suppress : 4996)
#endif
    const char* folder = std::getenv("IRAKLIA_E2E_STATE");
    if (!folder) return 9;
    const std::filesystem::path state(folder);  // in the system's own encoding
    const auto game = iraklia::update::own_executable().parent_path();
    const auto say = [&](const std::string& s) { std::ofstream(state / "said.txt", std::ios::app) << s << '\n'; };
    const auto version = iraklia::update::read_file(game / "version.txt");
    const bool go = argc > 1 && !std::strcmp(argv[1], "--go");

    Session s(version, game, state);
    static const char* previous[] = {"none", "updated", "failed"};
    say("start " + version + " " + previous[static_cast<int>(s.previous())]);
    // What it was doing, if it gets stuck: only the changes, with their time
    std::string last;
    const auto t0 = std::chrono::steady_clock::now();
    const auto trace = [&](const std::string& what) {
        if (what == last) return;
        last = what;
        std::ofstream(state / "trace.txt", std::ios::app)
            << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() << " ms: " << what << '\n';
    };
    const auto wait = [&](auto until, std::chrono::seconds limit) {
        for (const auto end = std::chrono::steady_clock::now() + limit; std::chrono::steady_clock::now() < end; std::this_thread::sleep_for(16ms)) {
            s.poll();
            trace("step " + std::to_string(static_cast<int>(s.step())) + " activity " + std::to_string(static_cast<int>(s.activity())));
            if (until()) return true;
        }
        return false;
    };
    if (!go) {  // started again by the updater: time to clean up, as a real game does
        wait([&] { return !std::filesystem::exists(game / ".update"); }, 8s);
        say("end");
        return 0;
    }
    s.check();
    if (!wait([&] { return s.step() == Session::Step::available; }, 4s)) { say("nothing"); return 0; }
    say("available " + s.new_version());
    trace("begin");
    s.begin();
    trace("begun");
    if (argc > 2 && !std::strcmp(argv[2], "--cancel")) s.cancel();
    if (!wait([&] { return s.step() == Session::Step::close || s.step() == Session::Step::failed; }, 60s)) { say("stuck"); return 1; }
    if (s.step() == Session::Step::failed) say("failed " + std::to_string(static_cast<int>(s.error())));
    else say("close");
    return 0;
}
