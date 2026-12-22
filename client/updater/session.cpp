#include "session.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <thread>

#include "archive.hpp"
#include "release.hpp"
#include "sha256.hpp"
#include "swap.hpp"

namespace iraklia::update {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct Session::Job {
    std::atomic<bool> done{false}, stop{false};
    std::atomic<int> percent{0};
    // written before `done`
    Code error = Code::none;
    std::string version;
    bool close = false;  // the installer was started
};

Session::Session(const std::string& version, fs::path game, fs::path state)
    : version_(parse_version(version)), game_(std::move(game)), state_(std::move(state)) {
    if (!version_) return;
    try {
        const auto j = nlohmann::json::parse(read_file(state_ / "update-pending.json"));
        const auto to = parse_version(j.at("to").get<std::string>());
        attempts_ = std::max(0, j.at("attempts").get<int>());
        if (to && *version_ >= *to) {
            previous_ = Previous::updated;
            attempts_ = 0;
            std::error_code ec;
            fs::remove(state_ / "update-pending.json", ec);
        } else {
            previous_ = Previous::failed;
        }
    } catch (const nlohmann::json::exception&) {  // no update asked
    }
}

Session::~Session() {
    if (repairing_) repairing_->stop = true;
}

void Session::save_pending(int attempts) {
    std::ofstream out(state_ / "update-pending.json", std::ios::trunc);
    out << nlohmann::json{{"to", new_version_}, {"attempts", attempts}}.dump(1);
}

void Session::check() {
    if (!version_ || checking_) return;
    checking_ = std::make_shared<Job>();
    std::thread([job = checking_, own = *version_] {
        try {
            const auto r = fetch_latest();
            r.asset(r.package_name());  // nothing to offer without a file for this system
            if (r.version > own) job->version = r.text;
        } catch (const std::exception&) {  // offline, GitHub down…: the game starts as usual
        }
        job->done = true;
    }).detach();
}

void Session::fail(Code c) {
    updater_.reset();
    status_.reset();
    error_ = c;
    step_ = Step::failed;
}

void Session::begin() {
    if (new_version_.empty() || (step_ != Step::available && step_ != Step::failed)) return;
    step_ = Step::working;
    activity_ = Activity::starting;
    percent_ = 0;
    error_ = Code::none;
    if (other_instance(own_executable())) return fail(Code::busy);
    const auto manifest = installed_manifest(game_);
    if (!manifest || attempts_ >= 2) {  // not one of our packages, or it keeps failing: by hand
        open_page(kReleasePage);
        std::error_code ec;
        fs::remove(state_ / "update-pending.json", ec);
        attempts_ = 0;
        step_ = Step::idle;
        return;
    }
#ifndef _WIN32
    if (!writable(game_)) {  // no administrator prompt on Linux
        open_page(kReleasePage);
        step_ = Step::idle;
        return;
    }
#endif
    const auto listed = manifest->files.find(kUpdaterExe);
    const bool intact = listed != manifest->files.end() && sha256(read_file(game_ / kUpdaterExe)) == listed->second;
    if ((!intact || attempts_ > 0) && !repaired_) return repair();
    launch();
}

void Session::launch() {
    activity_ = Activity::starting;
    percent_ = 0;
    status_ = Status::create();
    if (!status_) return fail(Code::updater);
    updater_ = start(game_ / kUpdaterExe, {"--pid", std::to_string(own_pid()), "--status", status_->name()}, game_);
    started_ = Clock::now();
    if (!updater_) broken();
}

void Session::broken() {
    if (updater_) updater_->kill();
    updater_.reset();
    status_.reset();
    if (!repaired_) return repair();
    save_pending(++attempts_);
    fail(Code::updater);
}

// A published updater may be broken: the game takes the one of the latest release. In a folder that needs
// administrator rights, the official installer puts everything back (it asks for them itself).
void Session::repair() {
    repaired_ = true;
    activity_ = Activity::repairing;
    repairing_ = std::make_shared<Job>();
    std::thread([job = repairing_, game = game_, state = state_] {
        try {
            const auto progress = [&](int p) {
                job->percent = p;
                return !job->stop;
            };
            const auto r = fetch_latest();
            if (writable(game)) {
                const auto entries = read_archive(download(r.asset(r.package_name()), progress));
                const auto e = std::ranges::find(entries, std::string(kUpdaterExe), &Entry::path);
                if (e == entries.end()) throw Error(Code::archive, "no updater in the archive");
                const auto fresh = game / (std::string(kUpdaterExe) + ".new"), aside = game / (std::string(kUpdaterExe) + ".old");
                {
                    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
                    out.write(e->data.data(), static_cast<std::streamsize>(e->data.size()));
                    out.close();
                    if (!out) throw Error(Code::write, "cannot write the updater");
                }
                std::error_code ec;
                fs::permissions(fresh, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
                fs::remove(aside, ec);
                fs::rename(game / kUpdaterExe, aside, ec);  // may be missing
                fs::rename(fresh, game / kUpdaterExe, ec);
                if (ec) throw Error(Code::write, "cannot replace the updater");
                fs::remove(aside, ec);
            } else {
                const auto data = download(r.asset(r.setup_name()), progress);
                const auto setup = state / r.setup_name();
                {
                    std::ofstream out(setup, std::ios::binary | std::ios::trunc);
                    out.write(data.data(), static_cast<std::streamsize>(data.size()));
                    out.close();
                    if (!out) throw Error(Code::write, "cannot write the installer");
                }
                if (!open_program(setup)) throw Error(Code::refused, "installer not started");
                job->close = true;
            }
        } catch (const Error& e) {
            job->error = e.code;
        } catch (const std::exception&) {
            job->error = Code::updater;
        }
        job->done = true;
    }).detach();
}

void Session::cancel() {
    if (step_ != Step::working) return;
    if (repairing_) repairing_->stop = true;
    if (status_) status_->cancel();
}

void Session::dismiss() {
    if (step_ == Step::available || step_ == Step::failed) step_ = Step::idle;
}

void Session::poll() {
    if (!version_) return;
    const auto now = Clock::now();
    if (checking_ && checking_->done && new_version_.empty() && !checking_->version.empty()) {
        new_version_ = checking_->version;
        step_ = Step::available;
    }
    // What the last update could not delete: its own running file (Windows). Only by the game it started.
    if (previous_ == Previous::updated && cleans_left_ > 0 && now >= next_clean_ && step_ != Step::working && step_ != Step::close) {
        --cleans_left_;
        next_clean_ = now + std::chrono::seconds(2);
        if (clean(game_)) cleans_left_ = 0;
    }
    if (step_ != Step::working) return;

    if (repairing_) {
        percent_ = repairing_->percent;
        if (!repairing_->done) return;
        const auto job = std::exchange(repairing_, nullptr);
        if (job->error != Code::none) return fail(job->error);
        if (job->close) { step_ = Step::close; return; }
        return launch();
    }
    if (!status_ || !updater_) return;
    const bool running = updater_->running();  // read before its state: what it said last counts
    percent_ = status_->percent();
    switch (status_->state()) {
        case State::none:
            if (!running || now - started_ > std::chrono::seconds(10)) broken();
            return;
        case State::started: activity_ = Activity::starting; break;
        case State::elevating: activity_ = Activity::elevating; break;
        case State::downloading: activity_ = Activity::downloading; break;
        case State::unpacking: activity_ = Activity::unpacking; break;
        case State::ready:
            save_pending(attempts_ + 1);  // read back at the next launch: updated or not
            step_ = Step::close;
            return;
        case State::failed: return fail(status_->error());
    }
    if (!running) broken();
}

}  // namespace iraklia::update
