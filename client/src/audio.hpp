// Sound playback (1.0.6): files from client/assets/sounds, randomly picked variants, pitch, volume per
// category, and scheduled sounds (bursts, sequences). What to play is decided by sound_plan.hpp.
// Browser: same code, on the SFML port in client/web (Web Audio, sound after the first user gesture).
#pragma once

#include "sound_plan.hpp"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace iraklia {

class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // Loads the catalog's sounds: for each, the first folder in `dirs` that has it (the real sounds, then the
    // Gameboy sounds as a fallback). First forgets loaded sounds and stops playing ones. Returns the file count.
    int load(const std::vector<std::string>& dirs);
    // Schedules a list of sounds; returns each one's start time (seconds from now), to sync an
    // animation with it. `in_turn`: the list waits until already scheduled sounds have started (event
    // batches keep their order); otherwise it starts right away (buttons).
    std::vector<float> play(const std::vector<snd::Cue>& cues, bool in_turn = false);
    void play(std::string_view id) { play(std::vector<snd::Cue>{{std::string(id)}}); }
    // Advances the clock: starts sounds that are due.
    void update(float dt);
    // Forgets scheduled sounds not yet started (going back, new game).
    void cancel_pending();
    bool has(std::string_view id) const;
    // Spoken quote (1.0.7): one file at a time, on its own channel, at the Voice category volume. False (nothing
    // plays) if a quote is already playing (never two at once), if Voice is muted or if the file fails to
    // load.
    bool narrate(const std::string& path);
    bool narrating() const;
    void stop_narration();

    void set_volume(snd::Category c, float v) { volumes_[static_cast<std::size_t>(c)] = v; }
    float volume(snd::Category c) const { return volumes_[static_cast<std::size_t>(c)]; }
    void set_master(float v) { master_ = v; }
    float master() const { return master_; }
    // Sound on or off (default: snd::on_by_default).
    void set_sound_enabled(std::string_view id, bool on) { enabled_[std::string(id)] = on; }
    // Resets every sound's volume and checkbox to the defaults.
    void reset_sounds() { sound_volumes_.clear(); enabled_.clear(); }
    bool sound_enabled(std::string_view id) const {
        const auto it = enabled_.find(std::string(id));
        return it == enabled_.end() ? snd::on_by_default(id) : it->second;
    }
    // A sound's own volume (snd::default_sound_volume by default), multiplied by its category's.
    void set_sound_volume(std::string_view id, float v) { sound_volumes_[std::string(id)] = v; }
    float sound_volume(std::string_view id) const {
        const auto it = sound_volumes_.find(std::string(id));
        return it == sound_volumes_.end() ? snd::default_sound_volume(id) : it->second;
    }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::array<float, snd::kCategories> volumes_ = snd::kCategoryDefaults;
    float master_ = 0.8f;
    std::unordered_map<std::string, float> sound_volumes_;
    std::unordered_map<std::string, bool> enabled_;
};

}  // namespace iraklia
