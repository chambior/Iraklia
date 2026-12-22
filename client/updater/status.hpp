// What the updater tells the game while it prepares the update (and the player's `Annuler`), in memory shared
// between the two: on Windows the updater may run as administrator, sometimes under another account, so no file
// in the player's folders.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "error.hpp"

namespace iraklia::update {

enum class State : std::uint32_t {
    none = 0,
    started,      // the updater runs
    elevating,    // Windows asks the player for administrator rights
    downloading,  // percent
    unpacking,
    ready,        // everything is checked and written: it waits for the game to close
    failed,       // error; the game was not touched
};

class Status {
public:
    // The game creates it and gives its name to the updater. Both return nullptr on failure.
    static std::unique_ptr<Status> create();
    static std::unique_ptr<Status> open(const std::string& name);
    ~Status();
    Status(const Status&) = delete;
    Status& operator=(const Status&) = delete;

    const std::string& name() const { return name_; }
    void set(State s) { shared_->state = static_cast<std::uint32_t>(s); }
    State state() const { return static_cast<State>(shared_->state.load()); }
    void set_percent(int p) { shared_->percent = static_cast<std::uint32_t>(p < 0 ? 0 : p); }
    int percent() const { return static_cast<int>(shared_->percent.load() % 101); }
    void fail(Code c) { shared_->error = static_cast<std::uint32_t>(c); set(State::failed); }
    Code error() const { return static_cast<Code>(shared_->error.load()); }
    void cancel() { shared_->cancel = 1; }
    bool cancelled() const { return shared_->cancel != 0; }

private:
    struct Shared {
        std::atomic<std::uint32_t> state, percent, error, cancel;
    };
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    Status() = default;
    static std::unique_ptr<Status> map(const std::string& name, bool create);

    std::string name_;
    Shared* shared_ = nullptr;
    void* handle_ = nullptr;
    bool owner_ = false;
};

}  // namespace iraklia::update
