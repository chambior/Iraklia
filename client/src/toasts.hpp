// Toasts: announcements and notifications that slide in from the board's right edge, stack up, then
// fade away on their own (instead of windows to close). Pure logic (timing, stacking,
// animation): main.cpp draws them with ImGui, tests/toasts_tests.cpp checks them without a window.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace iraklia {

struct Toast {
    enum class Kind { info, turn, announce, error };
    Kind kind = Kind::info;
    std::string text;
    std::uint64_t id = 0;   // stable ImGui id (window "##toast<id>")
    float age = 0.f;        // seconds since arrival (frozen while hovered)
    float life = 4.f;       // total duration, entry and exit included
    float y = -1.f;         // displayed vertical offset (eases toward `target`; -1: not yet placed)
    float height = 0.f;     // height measured at the previous draw (0: unknown)
    int count = 1;          // same message repeated: "(x2)" instead of a second toast
    bool hovered = false;   // hovered: does not age
    bool closing = false;   // closed by a click: plays its exit even under the mouse
    // What the toast is about, illustrated on hover: the creature card, the board's islands and hexes.
    std::string creature;
    std::vector<int> islands;
    std::vector<std::array<int, 2>> cells;
    float screen_x = 0.f, screen_y = 0.f;  // top-left corner on screen, measured at the previous draw
    int cycle = 0;                         // game round on arrival (history)
    bool logged = false;                   // already copied to the history
    std::uint64_t group = 0;               // server update that produced it (0: none)
    bool undone = false;                   // the move it describes was undone (greyed out in the history)
};

class Toasts {
public:
    static constexpr float kEnter = 0.28f;    // entry slide
    static constexpr float kExit = 0.45f;     // exit fade and slide
    static constexpr float kGap = 8.f;        // gap between two toasts
    static constexpr std::size_t kMax = 5;    // beyond this, the oldest leave
    static constexpr std::size_t kHistory = 200;  // toasts kept for the history window

    static float default_life(Toast::Kind kind) {
        switch (kind) {
            case Toast::Kind::error: return 9.f;
            case Toast::Kind::announce: return 8.f;
            case Toast::Kind::turn: return 6.f;
            case Toast::Kind::info: break;
        }
        return 4.f;
    }

    /// Adds a toast at the bottom of the stack; an identical message still shown is restarted ("x2").
    /// Returns the displayed toast, to attach an illustration. Each new toast goes into the history.
    Toast& push(Toast::Kind kind, const std::string& text, float life = 0.f) {
        if (life <= 0.f) life = default_life(kind);
        for (Toast& t : items_) {
            if (t.kind == kind && t.text == text && !t.closing && t.age < t.life - kExit) {
                ++t.count;
                t.age = std::min(t.age, kEnter);  // stays shown, without replaying the entry
                t.life = life;
                return t;
            }
        }
        Toast t;
        t.kind = kind;
        t.text = text;
        t.life = life;
        t.id = next_id_++;
        t.group = current_group_;
        items_.push_back(std::move(t));
        while (items_.size() > kMax) {  // the oldest leave (into the history if not there yet)
            if (!items_.front().logged) remember(items_.front());
            items_.erase(items_.begin());
        }
        return items_.back();
    }

    /// Keeps a copy of a toast (with its illustration) in the history, most recent last.
    void remember(const Toast& t) {
        history_.push_back(t);
        if (history_.size() > kHistory) history_.erase(history_.begin());
    }
    const std::vector<Toast>& history() const { return history_; }

    /// Toasts pushed until `end_group` describe a single server update (one move).
    /// Returns its number. Only updates that carry events open a group.
    std::uint64_t begin_group() {
        current_group_ = ++next_group_;
        groups_.push_back(current_group_);
        if (groups_.size() > kHistory) groups_.erase(groups_.begin());
        return current_group_;
    }
    void end_group() { current_group_ = 0; }

    /// Turn undo: the `count` moves before the current group (the undo itself) are
    /// undone. Their toasts, shown or in the history, are marked `undone`, and
    /// those moves no longer count for a later undo. Returns the number of toasts marked.
    std::size_t mark_undone(std::size_t count) {
        std::erase(groups_, current_group_);  // the undo is not a move
        std::vector<std::uint64_t> undone;
        while (undone.size() < count && !groups_.empty()) {
            undone.push_back(groups_.back());
            groups_.pop_back();
        }
        std::vector<std::uint64_t> marked;  // ids (a shown toast and its history copy: only one)
        const auto mark = [&](Toast& t) {
            if (t.group == 0 || std::ranges::find(undone, t.group) == undone.end()) return;
            t.undone = true;
            if (std::ranges::find(marked, t.id) == marked.end()) marked.push_back(t.id);
        };
        for (Toast& t : items_) mark(t);
        for (Toast& t : history_) mark(t);
        return marked.size();
    }

    /// Dismisses a toast (click): it plays its exit instead of vanishing at once.
    void dismiss(std::uint64_t id) {
        for (Toast& t : items_)
            if (t.id == id) {
                t.age = std::max(t.age, t.life - kExit);
                t.closing = true;
            }
    }

    /// Persistent toasts (Civilization 5 style, a setting in the history menu): once in, they
    /// stay until closed (right click: `dismiss`). Otherwise, they fade away on their own.
    void set_persistent(bool on) { persistent_ = on; }
    bool persistent() const { return persistent_; }

    /// Advances time: ages toasts not hovered, removes finished ones, moves each toward its
    /// place in the stack (the following ones slide up smoothly when one leaves).
    void update(float dt) {
        for (Toast& t : items_)  // on its first frame, each toast (and its illustration) goes into the history
            if (!t.logged) { t.logged = true; remember(t); }
        for (Toast& t : items_) {
            if (t.closing) t.age += dt;
            else if (persistent_) t.age = std::max(t.age, std::min(t.age + dt, kEnter));  // enters, then stays
            else if (!t.hovered) t.age += dt;
        }
        std::erase_if(items_, [](const Toast& t) { return t.age >= t.life; });
        float target = 0.f;
        const float k = 1.f - std::exp(-dt * 14.f);  // exponential follow, independent of frame rate
        for (Toast& t : items_) {
            if (t.y < 0.f) t.y = target;  // arrival: straight to its place (the entry slides in x)
            else t.y += (target - t.y) * k;
            target += (t.height > 0.f ? t.height : 40.f) + kGap;
        }
    }

    const std::vector<Toast>& items() const { return items_; }
    std::vector<Toast>& items() { return items_; }
    bool empty() const { return items_.empty(); }

    /// Horizontal offset from 0 (in place) to 1 (off screen, to the right): slides on entry and exit.
    static float slide(const Toast& t) {
        if (t.age < kEnter) return 1.f - ease_out(t.age / kEnter);
        const float out = t.life - t.age;
        if (out < kExit) return 1.f - ease_out(std::max(out, 0.f) / kExit);
        return 0.f;
    }
    /// Opacity: full except during entry and exit.
    static float alpha(const Toast& t) {
        const float in = std::clamp(t.age / kEnter, 0.f, 1.f);
        const float out = std::clamp((t.life - t.age) / kExit, 0.f, 1.f);
        return std::min(in, out);
    }
    /// Remaining time, from 1 to 0: the bar at the bottom of the toast.
    static float remaining(const Toast& t) { return std::clamp(1.f - t.age / t.life, 0.f, 1.f); }

    static float ease_out(float x) {  // cubic: fast then slowing
        x = std::clamp(x, 0.f, 1.f);
        const float u = 1.f - x;
        return 1.f - u * u * u;
    }

private:
    std::vector<Toast> items_;
    std::vector<Toast> history_;
    std::uint64_t next_id_ = 1;
    bool persistent_ = false;
    std::vector<std::uint64_t> groups_;  // server updates received, most recent last
    std::uint64_t current_group_ = 0;
    std::uint64_t next_group_ = 0;
};

}  // namespace iraklia
