// Sonde du son dans le navigateur (lancée par tests/web_audio.py) : vérifie sf::SoundBuffer et sf::Sound
// du portage Web Audio (client/web/sfml/Audio.cpp) et écrit ses constats dans window.audioProbe.
// La page attend un clic (window.irakliaGesture) pour vérifier qu'aucun son ne part avant un geste.
#include <SFML/Audio/Sound.hpp>
#include <SFML/Audio/SoundBuffer.hpp>

#include <emscripten.h>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <list>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::ostringstream report;

void note(const std::string& key, const std::string& value) {
    report << (report.tellp() > 0 ? "," : "") << '"' << key << "\":" << value;
}
std::string status(const sf::Sound& s) {
    switch (s.getStatus()) {
        case sf::Sound::Status::Playing: return "\"playing\"";
        case sf::Sound::Status::Paused: return "\"paused\"";
        default: return "\"stopped\"";
    }
}

// WAV PCM 16 bits mono : `ms` millisecondes de sinusoïde à 440 Hz
std::vector<std::uint8_t> wav(int rate, int ms, int bits = 16) {
    const int frames = rate * ms / 1000, bytes = bits / 8;
    std::vector<std::uint8_t> out;
    auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
    auto u16 = [&](std::uint16_t v) { out.push_back(static_cast<std::uint8_t>(v)); out.push_back(static_cast<std::uint8_t>(v >> 8)); };
    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    u32(36 + frames * bytes);
    out.insert(out.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    u32(16); u16(1); u16(1); u32(rate); u32(rate * bytes); u16(bytes); u16(bits);
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    u32(frames * bytes);
    for (int i = 0; i < frames; ++i) {
        const double v = std::sin(i * 2 * 3.14159265 * 440 / rate) * 0.5;
        if (bits == 8) out.push_back(static_cast<std::uint8_t>(128 + v * 127));
        else u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(v * 32767)));
    }
    return out;
}

}  // namespace

int main() {
    // Chargement depuis un fichier du système de fichiers virtuel, comme le client (assets/sounds)
    {
        const auto bytes = wav(22050, 500);
        std::ofstream("/bip.wav", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        std::ofstream("/faux.ogg", std::ios::binary) << "OggS pas vraiment";
    }
    std::vector<sf::SoundBuffer> buffers(1);  // comme audio.cpp : un vecteur de tampons
    note("load_wav", buffers[0].loadFromFile("/bip.wav") ? "true" : "false");
    note("duration", std::to_string(buffers[0].getDuration().asSeconds()));
    note("rate", std::to_string(buffers[0].getSampleRate()));
    sf::SoundBuffer ogg;
    note("load_ogg", ogg.loadFromFile("/faux.ogg") ? "true" : "false");
    sf::SoundBuffer vorbis;  // un vrai son du client, préchargé par CMakeLists.txt
    note("load_real_ogg", vorbis.loadFromFile("/batiment.ogg") ? "true" : "false");
    note("ogg_rate", std::to_string(vorbis.getSampleRate()));
    note("ogg_duration", std::to_string(vorbis.getDuration().asSeconds()));
    sf::SoundBuffer missing;
    note("load_missing", missing.loadFromFile("/absent.wav") ? "true" : "false");
    sf::SoundBuffer eight;
    const auto b8 = wav(8000, 250, 8);
    note("load_8bit", eight.loadFromMemory(b8.data(), b8.size()) ? "true" : "false");
    note("duration_8bit", std::to_string(eight.getDuration().asSeconds()));
    buffers.emplace_back(eight);  // réallocation : les tampons sont copiés
    note("vector_copy_duration", std::to_string(buffers[0].getDuration().asSeconds()));

    std::list<sf::Sound> voices;
    sf::Sound& ogg_voice = voices.emplace_back(vorbis);  // joué plus bas, après le geste
    sf::Sound& early = voices.emplace_back(buffers[0]);
    early.play();
    emscripten_sleep(100);
    note("before_gesture", status(early));

    EM_ASM({ window.audioProbeWaiting = true; });
    while (!EM_ASM_INT({ return window.irakliaGesture ? 1 : 0; })) emscripten_sleep(50);
    emscripten_sleep(100);  // laisse l'AudioContext démarrer

    sf::Sound& fast = voices.emplace_back(buffers[0]);
    fast.setVolume(50);
    fast.setPitch(2.f);  // 0,5 s jouées en 0,25 s
    fast.play();
    emscripten_sleep(50);
    note("after_gesture", status(fast));
    note("gain", std::to_string(EM_ASM_DOUBLE({
        const v = [...Module.irakliaAudio.voices.values()].pop();
        return v ? v.gain.gain.value : -1;
    })));
    note("rate_js", std::to_string(EM_ASM_DOUBLE({
        const v = [...Module.irakliaAudio.voices.values()].pop();
        return v ? v.src.playbackRate.value : -1;
    })));
    emscripten_sleep(450);
    note("fast_ended", status(fast));

    ogg_voice.play();
    emscripten_sleep(50);
    note("ogg_playing", status(ogg_voice));
    ogg_voice.stop();

    sf::Sound& slow = voices.emplace_back(buffers[0]);
    slow.play();
    emscripten_sleep(200);
    slow.pause();
    note("paused", status(slow));
    note("paused_at", std::to_string(slow.getPlayingOffset().asSeconds()));
    slow.play();
    emscripten_sleep(50);
    note("resumed", status(slow));
    note("resumed_at", std::to_string(slow.getPlayingOffset().asSeconds()));
    slow.setVolume(20);
    note("live_gain", std::to_string(EM_ASM_DOUBLE({
        const v = [...Module.irakliaAudio.voices.values()].pop();
        return v ? v.gain.gain.value : -1;
    })));
    slow.stop();
    note("stopped", status(slow));

    // Comme audio.cpp : les sons terminés sont retirés de la liste
    voices.remove_if([](const sf::Sound& s) { return s.getStatus() == sf::Sound::Status::Stopped; });
    note("voices_left", std::to_string(voices.size()));

    const std::string json = "{" + report.str() + "}";
    EM_ASM({ window.audioProbe = JSON.parse(UTF8ToString($0)); }, json.c_str());
    return 0;
}
