// The game's side of an update (docs/updates.md): looks for a new version at launch, starts the updater when
// the player asks, follows it, and repairs it if it does not work. No text here: main.cpp shows it.
#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "error.hpp"
#include "status.hpp"
#include "system.hpp"
#include "version.hpp"

namespace iraklia::update {

class Session {
public:
    enum class Step {
        idle,       // nothing to say
        available,  // new_version(): offer it
        working,    // see activity()
        close,      // the game must close now: the updater (or the installer) takes over
        failed,     // error(); `dismiss` or `begin` again
    };
    enum class Activity { starting, repairing, elevating, downloading, unpacking };
    enum class Previous { none, updated, failed };  // what happened to the update asked before this launch

    // `version`: this game's; empty (development): no update. `state`: folder for update-pending.json.
    Session(const std::string& version, std::filesystem::path game, std::filesystem::path state);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    void check();  // asks GitHub, in the background; silent if there is no answer
    void begin();  // the player clicked
    void cancel();
    void dismiss();  // until the next launch
    void poll();     // every frame

    Step step() const { return step_; }
    Activity activity() const { return activity_; }
    int percent() const { return percent_; }
    Code error() const { return error_; }
    const std::string& new_version() const { return new_version_; }
    Previous previous() const { return previous_; }

private:
    struct Job;  // background work; it outlives the session if the game closes first
    void launch();
    void repair();
    void fail(Code c);
    void broken();  // the updater does not answer
    void save_pending(int attempts);

    std::optional<Version> version_;
    std::filesystem::path game_, state_;
    Step step_ = Step::idle;
    Activity activity_ = Activity::starting;
    int percent_ = 0;
    Code error_ = Code::none;
    std::string new_version_;
    Previous previous_ = Previous::none;
    int attempts_ = 0;       // updates that did not succeed, across launches
    bool repaired_ = false;  // once per launch
    std::shared_ptr<Job> checking_, repairing_;
    std::unique_ptr<Status> status_;
    std::unique_ptr<Process> updater_;
    std::chrono::steady_clock::time_point started_{}, next_clean_{};
    int cleans_left_ = 5;
};

}  // namespace iraklia::update
