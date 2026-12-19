#include "audio.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <list>
#include <optional>
#include <random>
#include <unordered_map>

#include <SFML/Audio/Sound.hpp>
#include <SFML/Audio/SoundBuffer.hpp>

namespace iraklia {

namespace {
constexpr std::array<const char*, 3> kExtensions = {".wav", ".ogg", ".flac"};
}

// Browser: the SFML port in client/web provides SoundBuffer and Sound on Web Audio (sound after the
// user's first gesture; before that, sounds stay "Stopped"), the same code runs there.
struct Audio::Impl {
    // A catalog sound as it will be played: its variants and their randomness rules.
    struct Entry {
        std::vector<sf::SoundBuffer> buffers;  // empty: silent (the sound set has nothing for it)
        float volume = 1.f;                    // multiplies the category volume
        float pitch_semitones = 0.f;           // random pitch, ± semitones
        float pitch_fraction = 0.f;            // or ± fraction (Gameboy sounds, catalog)
        float gain_db = 0.f;                   // random volume between gain_db (negative) and 0 dB
        bool no_repeat = false;                // never the same variant twice in a row
        int last = -1;
    };
    struct Pending {
        float at;  // seconds, on the `now` clock
        const snd::SoundDef* def;
        const sf::SoundBuffer* buffer;
        float pitch;
        float gain;
    };
    std::unordered_map<std::string, Entry> entries;
    std::vector<Pending> pending;
    std::list<sf::Sound> voices;  // playing sounds (a list: sf::Sound objects must not move)
    std::mt19937 rng{std::random_device{}()};
    float now = 0.f;
    // spoken quote: its buffer first (the sound holds a reference to it, destroyed before it)
    std::unique_ptr<sf::SoundBuffer> narration_buffer;
    std::optional<sf::Sound> narration;
};

Audio::Audio() : impl_(std::make_unique<Impl>()) {}
Audio::~Audio() = default;

// Two kinds of folders. With a `sounds.json` (the real sounds): for each catalog id, the
// list of its files (names without extension) and its rules; `"files": []` makes it silent. Without (Gameboy sounds):
// `<id>.wav`, or `<id>_1`, `<id>_2`..., with the catalog's rules. A sound is left to the next folder if it has no
// entry, or if none of its files loads (unknown format, damaged file).
int Audio::load(const std::vector<std::string>& dirs) {
    impl_->voices.clear();  // playing sounds hold a reference to their buffer
    impl_->pending.clear();
    impl_->entries.clear();
    int loaded = 0;
    const auto load_file = [&](std::vector<sf::SoundBuffer>& into, const std::filesystem::path& path) {
        if (!std::filesystem::exists(path)) return false;
        sf::SoundBuffer buffer;
        if (!buffer.loadFromFile(path)) {
            std::printf("son illisible : %s\n", path.string().c_str());
            return false;
        }
        into.push_back(std::move(buffer));
        ++loaded;
        return true;
    };
    const auto load_any = [&](std::vector<sf::SoundBuffer>& into, const std::filesystem::path& stem) {
        for (const char* ext : kExtensions)
            if (load_file(into, std::filesystem::path(stem.string() + ext))) return true;
        return false;
    };
    for (const auto& dir : dirs) {
        nlohmann::json manifest;
        if (std::ifstream in(std::filesystem::path(dir) / "sounds.json"); in) {
            try { manifest = nlohmann::json::parse(in); } catch (const std::exception& ex) {
                std::printf("sounds.json illisible (%s) : %s\n", dir.c_str(), ex.what());
            }
        }
        for (const auto& def : snd::kSounds) {
            const std::string id(def.id);
            if (impl_->entries.contains(id)) continue;  // already taken from a previous folder
            Impl::Entry e;
            if (manifest.is_object()) {
                if (!manifest.contains(id) || !manifest[id].is_object()) continue;
                const auto& m = manifest[id];
                const auto files = m.value("files", nlohmann::json::array());
                for (const auto& f : files)
                    if (f.is_string()) load_any(e.buffers, std::filesystem::path(dir) / f.get<std::string>());
                if (!files.empty() && e.buffers.empty()) continue;  // nothing readable here: next folder
                e.volume = m.value("volume", 1.f);
                e.pitch_semitones = m.value("pitch", 0.f);
                e.gain_db = m.value("gain_db", 0.f);
                e.no_repeat = m.value("no_repeat", false);
            } else {
                if (!load_any(e.buffers, std::filesystem::path(dir) / id))
                    for (int k = 1; k <= 9; ++k)
                        if (!load_any(e.buffers, std::filesystem::path(dir) / (id + "_" + std::to_string(k)))) break;
                if (e.buffers.empty()) continue;
                e.volume = def.volume;
                e.pitch_fraction = def.pitch_jitter;
            }
            impl_->entries.emplace(id, std::move(e));
        }
    }
    return loaded;
}

bool Audio::has(std::string_view id) const {
    const auto it = impl_->entries.find(std::string(id));
    return it != impl_->entries.end() && !it->second.buffers.empty();
}

std::vector<float> Audio::play(const std::vector<snd::Cue>& cues, bool in_turn) {
    // Variant, pitch and volume drawn now: each chosen sound's duration places the following ones.
    std::vector<const sf::SoundBuffer*> chosen;
    std::vector<float> pitches, gains;
    auto& rng = impl_->rng;
    const auto uniform = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    for (const auto& cue : cues) {
        const sf::SoundBuffer* buffer = nullptr;
        float pitch = cue.pitch, gain = 1.f;
        if (const auto it = impl_->entries.find(cue.id); it != impl_->entries.end() && !it->second.buffers.empty() && sound_enabled(cue.id)) {
            auto& e = it->second;
            const int n = static_cast<int>(e.buffers.size());
            int k = std::uniform_int_distribution<int>(0, n - 1)(rng);
            if (e.no_repeat && n > 1 && k == e.last) k = (k + 1 + std::uniform_int_distribution<int>(0, n - 2)(rng)) % n;
            e.last = k;
            buffer = &e.buffers[static_cast<std::size_t>(k)];
            if (e.pitch_semitones > 0.f) pitch *= std::exp2(uniform(-e.pitch_semitones, e.pitch_semitones) / 12.f);
            else if (e.pitch_fraction > 0.f) pitch *= 1.f + uniform(-e.pitch_fraction, e.pitch_fraction);
            gain = e.volume * (e.gain_db < 0.f ? std::pow(10.f, uniform(e.gain_db, 0.f) / 20.f) : 1.f);
        }
        chosen.push_back(buffer);
        pitches.push_back(pitch);
        gains.push_back(gain);
    }
    auto times = snd::cue_times(cues, [&](std::size_t i) {
        return chosen[i] ? chosen[i]->getDuration().asSeconds() / pitches[i] : 0.f;
    });
    if (in_turn) {  // after the start of the last already scheduled sound (a batch does not jump ahead of the previous one)
        float last = impl_->now;
        for (const auto& p : impl_->pending) last = std::max(last, p.at + 0.05f);
        for (auto& t : times) t += last - impl_->now;
    }
    for (std::size_t i = 0; i < cues.size(); ++i)
        if (chosen[i]) impl_->pending.push_back({impl_->now + times[i], snd::find_sound(cues[i].id), chosen[i], pitches[i], gains[i]});
    return times;
}

void Audio::update(float dt) {
    impl_->now += dt;
    if (impl_->narration) impl_->narration->setVolume(std::min(100.f, master_ * volume(snd::Category::voices) * 100.f));
    impl_->voices.remove_if([](const sf::Sound& s) { return s.getStatus() == sf::Sound::Status::Stopped; });
    auto& p = impl_->pending;
    for (auto it = p.begin(); it != p.end();) {
        if (it->at > impl_->now) { ++it; continue; }
        const float v = master_ * (it->def ? volume(it->def->category) * sound_volume(it->def->id) : 1.f) * it->gain;
        if (v > 0.001f && impl_->voices.size() < 48) {
            auto& s = impl_->voices.emplace_back(*it->buffer);
            s.setVolume(std::min(100.f, v * 100.f));
            s.setPitch(it->pitch);
            s.play();
        }
        it = p.erase(it);
    }
}

void Audio::cancel_pending() { impl_->pending.clear(); }

bool Audio::narrating() const {
    return impl_->narration && impl_->narration->getStatus() != sf::Sound::Status::Stopped;
}

void Audio::stop_narration() {
    impl_->narration.reset();
    impl_->narration_buffer.reset();
}

bool Audio::narrate(const std::string& path) {
    const float v = master_ * volume(snd::Category::voices);
    if (narrating() || v <= 0.001f || !std::filesystem::exists(path)) return false;
    stop_narration();
    auto buffer = std::make_unique<sf::SoundBuffer>();
    if (!buffer->loadFromFile(path)) return false;
    impl_->narration_buffer = std::move(buffer);
    impl_->narration.emplace(*impl_->narration_buffer);
    impl_->narration->setVolume(std::min(100.f, v * 100.f));
    impl_->narration->play();
    return true;
}

}  // namespace iraklia
