#include "audio.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <random>
#include <unordered_map>

#ifndef __EMSCRIPTEN__
#include <SFML/Audio/Sound.hpp>
#include <SFML/Audio/SoundBuffer.hpp>

#include <list>
#endif

namespace iraklia {

namespace {
constexpr std::array<const char*, 3> kExtensions = {".wav", ".ogg", ".flac"};
}

#ifndef __EMSCRIPTEN__

struct Audio::Impl {
    struct Pending {
        float at;  // secondes, sur l'horloge `now`
        const snd::SoundDef* def;
        const sf::SoundBuffer* buffer;
        float pitch;
    };
    std::unordered_map<std::string, std::vector<sf::SoundBuffer>> buffers;  // id -> variantes
    std::vector<Pending> pending;
    std::list<sf::Sound> voices;  // sons en cours (une liste : les sf::Sound ne doivent pas bouger)
    std::mt19937 rng{std::random_device{}()};
    float now = 0.f;
};

Audio::Audio() : impl_(std::make_unique<Impl>()) {}
Audio::~Audio() = default;

int Audio::load(const std::string& dir) {
    int loaded = 0;
    const auto load_file = [&](const std::string& id, const std::filesystem::path& path) {
        if (!std::filesystem::exists(path)) return false;
        sf::SoundBuffer buffer;
        if (!buffer.loadFromFile(path)) {
            std::printf("son illisible : %s\n", path.string().c_str());
            return false;
        }
        impl_->buffers[id].push_back(std::move(buffer));
        ++loaded;
        return true;
    };
    for (const auto& def : snd::kSounds) {
        const std::string id(def.id);
        for (const char* ext : kExtensions) {
            if (load_file(id, std::filesystem::path(dir) / (id + ext))) break;  // un seul fichier, sans variante
            for (int k = 1; k <= 9; ++k)
                if (!load_file(id, std::filesystem::path(dir) / (id + "_" + std::to_string(k) + ext))) break;
            if (impl_->buffers.contains(id)) break;
        }
    }
    return loaded;
}

bool Audio::has(std::string_view id) const { return impl_->buffers.contains(std::string(id)); }

std::vector<float> Audio::play(const std::vector<snd::Cue>& cues) {
    // Variante et hauteur tirées maintenant : la durée de chaque son choisi place les suivants.
    std::vector<const sf::SoundBuffer*> chosen;
    std::vector<float> pitches;
    for (const auto& cue : cues) {
        const auto* def = snd::find_sound(cue.id);
        const auto it = impl_->buffers.find(cue.id);
        const sf::SoundBuffer* buffer = nullptr;
        if (def && it != impl_->buffers.end() && !it->second.empty())
            buffer = &it->second[std::uniform_int_distribution<std::size_t>(0, it->second.size() - 1)(impl_->rng)];
        float pitch = cue.pitch;
        if (def && def->pitch_jitter > 0.f) pitch *= 1.f + std::uniform_real_distribution<float>(-def->pitch_jitter, def->pitch_jitter)(impl_->rng);
        chosen.push_back(buffer);
        pitches.push_back(pitch);
    }
    const auto times = snd::cue_times(cues, [&](std::size_t i) {
        return chosen[i] ? chosen[i]->getDuration().asSeconds() / pitches[i] : 0.f;
    });
    for (std::size_t i = 0; i < cues.size(); ++i)
        if (chosen[i]) impl_->pending.push_back({impl_->now + times[i], snd::find_sound(cues[i].id), chosen[i], pitches[i]});
    return times;
}

void Audio::update(float dt) {
    impl_->now += dt;
    impl_->voices.remove_if([](const sf::Sound& s) { return s.getStatus() == sf::Sound::Status::Stopped; });
    auto& p = impl_->pending;
    for (auto it = p.begin(); it != p.end();) {
        if (it->at > impl_->now) { ++it; continue; }
        const float v = master_ * volume(it->def->category) * it->def->volume;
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

#else  // navigateur : muet, mais les instants restent calculés (animations)

struct Audio::Impl {};
Audio::Audio() : impl_(std::make_unique<Impl>()) {}
Audio::~Audio() = default;
int Audio::load(const std::string&) { return 0; }
bool Audio::has(std::string_view) const { return false; }
std::vector<float> Audio::play(const std::vector<snd::Cue>& cues) { return snd::cue_times(cues, [](std::size_t) { return 0.f; }); }
void Audio::update(float) {}
void Audio::cancel_pending() {}

#endif

}  // namespace iraklia
