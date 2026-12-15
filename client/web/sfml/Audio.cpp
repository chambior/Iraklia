// SFML Audio pour le navigateur : sf::SoundBuffer et sf::Sound au-dessus de Web Audio (le client n'utilise
// ni sf::Music, ni l'enregistrement, ni la spatialisation). Les en-têtes sont ceux de SFML 3.0.2.
//
// - SoundBuffer garde ses échantillons 16 bits comme SFML ; loadFromFile / loadFromMemory / loadFromStream
//   lisent le WAV (PCM 8, 16, 24 ou 32 bits, ou flottant 32 bits) et l'OGG Vorbis (libvorbisfile, port
//   Emscripten), décodés en entier au chargement. FLAC n'est pas lu : le chargement échoue proprement
//   (message dans sf::err()).
// - Sound : chaque play() crée une AudioBufferSourceNode (hauteur = playbackRate, comme en natif où la
//   hauteur change aussi la vitesse) reliée à un GainNode (volume 0..100 -> gain 0..1).
// - Le navigateur n'autorise le son qu'après un geste de l'utilisateur : l'AudioContext est créé au
//   premier clic, toucher ou touche du clavier. Avant, play() ne fait rien et le son reste « Stopped ».
// - SoundSource n'a pas de données membres dans SFML : son état (volume, hauteur…) vit dans Sound::Impl,
//   que getSound() renvoie.
#include <SFML/Audio/AudioResource.hpp>
#include <SFML/Audio/Sound.hpp>
#include <SFML/Audio/SoundBuffer.hpp>
#include <SFML/Audio/SoundSource.hpp>
#include <SFML/System/Err.hpp>
#include <SFML/System/Exception.hpp>
#include <SFML/System/InputStream.hpp>

#include <emscripten.h>
#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <ostream>

// ---------------------------------------------------------------------------------------------------
// Côté JavaScript : un AudioContext partagé et les voix en cours, par numéro de sf::Sound.
// ---------------------------------------------------------------------------------------------------
EM_JS(void, web_audio_install, (), {
    if (Module.irakliaAudio) return;
    const A = Module.irakliaAudio = {ctx: null, voices: new Map()};
    const unlock = () => {
        try {
            if (!A.ctx) A.ctx = new (window.AudioContext || window.webkitAudioContext)();
            if (A.ctx.state !== 'running') A.ctx.resume();
        } catch (e) {}
    };
    for (const t of ['pointerdown', 'keydown', 'touchend']) window.addEventListener(t, unlock, {capture: true});
});

// Joue `frames` images de `channels` canaux entrelacés (int16) depuis `offset` secondes. 0 : pas de son
// possible (contexte pas encore débloqué).
EM_JS(int, web_audio_play, (int id, const std::int16_t* samples, int frames, int channels, int rate, float volume,
                            float pitch, int loop, double offset), {
    const A = Module.irakliaAudio;
    if (!A || !A.ctx || A.ctx.state !== 'running' || frames <= 0) return 0;
    const old = A.voices.get(id);
    if (old) { old.src.onended = null; try { old.src.stop(); } catch (e) {} A.voices.delete(id); }
    const buf = A.ctx.createBuffer(channels, frames, rate);
    const base = samples >> 1;
    for (let c = 0; c < channels; ++c) {
        const d = buf.getChannelData(c);
        for (let i = 0; i < frames; ++i) d[i] = HEAP16[base + i * channels + c] / 32768;
    }
    const src = A.ctx.createBufferSource();
    src.buffer = buf;
    src.loop = !!loop;
    src.playbackRate.value = pitch;
    const gain = A.ctx.createGain();
    gain.gain.value = volume / 100;
    src.connect(gain).connect(A.ctx.destination);
    const v = {src: src, gain: gain, start: A.ctx.currentTime, offset: offset, rate: pitch, duration: buf.duration};
    src.onended = () => { if (A.voices.get(id) === v) A.voices.delete(id); };
    src.start(0, Math.min(offset, buf.duration));
    A.voices.set(id, v);
    return 1;
});

EM_JS(int, web_audio_playing, (int id), {
    const A = Module.irakliaAudio;
    return A && A.voices.has(id) ? 1 : 0;
});

// Position de lecture (secondes dans le tampon), -1 si la voix ne joue pas.
EM_JS(double, web_audio_position, (int id), {
    const A = Module.irakliaAudio;
    const v = A && A.voices.get(id);
    if (!v) return -1;
    let p = v.offset + (A.ctx.currentTime - v.start) * v.rate;
    if (v.src.loop && v.duration > 0) p %= v.duration;
    return Math.min(p, v.duration);
});

EM_JS(void, web_audio_stop, (int id), {
    const A = Module.irakliaAudio;
    const v = A && A.voices.get(id);
    if (!v) return;
    v.src.onended = null;
    try { v.src.stop(); } catch (e) {}
    A.voices.delete(id);
});

EM_JS(void, web_audio_set, (int id, float volume, float pitch, int loop), {
    const A = Module.irakliaAudio;
    const v = A && A.voices.get(id);
    if (!v) return;
    // la position se recale pour que web_audio_position reste juste après un changement de hauteur
    v.offset = v.offset + (A.ctx.currentTime - v.start) * v.rate;
    v.start = A.ctx.currentTime;
    v.rate = pitch;
    v.gain.gain.value = volume / 100;
    v.src.playbackRate.value = pitch;
    v.src.loop = !!loop;
});

namespace sf {

namespace web {
// Propriétés communes de SoundSource (SFML les garde dans le son miniaudio).
struct SourceState {
    int id = 0;
    float pitch = 1.f, pan = 0.f, volume = 100.f;
    bool looping = false;  // propre à Sound, gardé ici pour que les réglages s'appliquent tout de suite
    bool spatialization = false, relative = false;
    Vector3f position, direction{0.f, 0.f, -1.f}, velocity;
    SoundSource::Cone cone{degrees(360), degrees(360), 1.f};
    float doppler = 1.f, directional = 1.f, min_distance = 1.f;
    float max_distance = std::numeric_limits<float>::max(), min_gain = 0.f, max_gain = 1.f, attenuation = 1.f;
};

namespace {
int next_sound_id() {
    static int id = 0;
    return ++id;
}

std::uint32_t le32(const std::uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (std::uint32_t{p[3]} << 24); }
std::uint16_t le16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

// Décode un WAV en échantillons 16 bits entrelacés. Faux (et message) si le format n'est pas pris en charge.
bool decode_wav(const std::uint8_t* d, std::size_t n, std::vector<std::int16_t>& out, unsigned& channels,
                unsigned& rate) {
    if (n < 12 || std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "WAVE", 4) != 0) return false;
    unsigned format = 0, bits = 0;
    channels = 0;
    rate = 0;
    const std::uint8_t* data = nullptr;
    std::size_t data_size = 0;
    for (std::size_t at = 12; at + 8 <= n;) {
        const std::uint32_t size = le32(d + at + 4);
        const std::uint8_t* body = d + at + 8;
        const std::size_t avail = std::min<std::size_t>(size, n - at - 8);
        if (std::memcmp(d + at, "fmt ", 4) == 0 && avail >= 16) {
            format = le16(body);
            channels = le16(body + 2);
            rate = le32(body + 4);
            bits = le16(body + 14);
            if (format == 0xFFFE && avail >= 26) format = le16(body + 24);  // WAVE_FORMAT_EXTENSIBLE
        } else if (std::memcmp(d + at, "data", 4) == 0) {
            data = body;
            data_size = avail;
        }
        at += 8 + size + (size & 1U);
    }
    const bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    const bool flt = format == 3 && bits == 32;
    if (!data || channels == 0 || channels > 8 || rate == 0 || !(pcm || flt)) {
        err() << "Son : WAV non pris en charge (format " << format << ", " << bits << " bits, " << channels
              << " canaux)" << std::endl;
        return false;
    }
    const std::size_t step = bits / 8;
    const std::size_t count = data_size / step / channels * channels;
    out.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* s = data + i * step;
        std::int32_t v = 0;
        if (flt) {
            float f;
            std::memcpy(&f, s, 4);
            v = static_cast<std::int32_t>(std::clamp(f, -1.f, 1.f) * 32767.f);
        } else if (bits == 8) {
            v = (static_cast<std::int32_t>(s[0]) - 128) << 8;
        } else if (bits == 16) {
            v = static_cast<std::int16_t>(le16(s));
        } else if (bits == 24) {
            v = static_cast<std::int32_t>((s[0] << 8) | (s[1] << 16) | (std::uint32_t{s[2]} << 24)) >> 16;
        } else {
            v = static_cast<std::int32_t>(le32(s)) >> 16;
        }
        out[i] = static_cast<std::int16_t>(v);
    }
    return true;
}

// Décode un OGG Vorbis entier en échantillons 16 bits entrelacés.
struct Memory {
    const std::uint8_t* data;
    std::size_t size, at = 0;
};
std::size_t mem_read(void* ptr, std::size_t size, std::size_t count, void* source) {
    auto& m = *static_cast<Memory*>(source);
    const std::size_t n = std::min(size * count, m.size - m.at);
    std::memcpy(ptr, m.data + m.at, n);
    m.at += n;
    return size ? n / size : 0;
}
int mem_seek(void* source, ogg_int64_t offset, int whence) {
    auto& m = *static_cast<Memory*>(source);
    const ogg_int64_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? static_cast<ogg_int64_t>(m.at)
                                                                         : static_cast<ogg_int64_t>(m.size);
    const ogg_int64_t to = base + offset;
    if (to < 0 || to > static_cast<ogg_int64_t>(m.size)) return -1;
    m.at = static_cast<std::size_t>(to);
    return 0;
}
long mem_tell(void* source) { return static_cast<long>(static_cast<Memory*>(source)->at); }

bool decode_ogg(const std::uint8_t* d, std::size_t n, std::vector<std::int16_t>& out, unsigned& channels,
                unsigned& rate) {
    if (n < 4 || std::memcmp(d, "OggS", 4) != 0) return false;
    Memory mem{d, n};
    OggVorbis_File vf;
    const ov_callbacks callbacks{mem_read, mem_seek, nullptr, mem_tell};
    if (ov_open_callbacks(&mem, &vf, nullptr, 0, callbacks) != 0) {
        err() << "Son : OGG illisible (pas du Vorbis ?)" << std::endl;
        return false;
    }
    const vorbis_info* info = ov_info(&vf, -1);
    channels = info ? static_cast<unsigned>(info->channels) : 0;
    rate = info ? static_cast<unsigned>(info->rate) : 0;
    out.clear();
    if (const ogg_int64_t total = ov_pcm_total(&vf, -1); total > 0) out.reserve(static_cast<std::size_t>(total) * channels);
    char chunk[8192];
    int section = 0;
    bool ok = channels > 0 && channels <= 8 && rate > 0;
    while (ok) {
        const long got = ov_read(&vf, chunk, sizeof chunk, 0 /* petit-boutiste */, 2, 1, &section);
        if (got == 0) break;
        if (got < 0) {
            if (got == OV_HOLE) continue;  // trou dans le flux : on continue, comme libvorbisfile le conseille
            ok = false;
            break;
        }
        const auto* s = reinterpret_cast<const std::int16_t*>(chunk);
        out.insert(out.end(), s, s + got / 2);
    }
    ov_clear(&vf);
    if (!ok || out.empty()) err() << "Son : OGG Vorbis endommagé ou vide" << std::endl;
    return ok && !out.empty();
}

std::vector<SoundChannel> channel_map(unsigned channels) {
    if (channels == 1) return {SoundChannel::Mono};
    if (channels == 2) return {SoundChannel::FrontLeft, SoundChannel::FrontRight};
    return std::vector<SoundChannel>(channels, SoundChannel::Unspecified);
}
}  // namespace
}  // namespace web

// --- AudioResource : pas de périphérique miniaudio, seulement le déblocage du contexte Web Audio -----
AudioResource::AudioResource() { web_audio_install(); }

// --- SoundBuffer --------------------------------------------------------------------------------------
SoundBuffer::SoundBuffer(const SoundBuffer& copy)
    : m_samples(copy.m_samples), m_sampleRate(copy.m_sampleRate), m_channelMap(copy.m_channelMap),
      m_duration(copy.m_duration) {}

SoundBuffer::SoundBuffer(const std::filesystem::path& filename) {
    if (!loadFromFile(filename)) throw Exception("Failed to open sound buffer from file");
}

SoundBuffer::SoundBuffer(const void* data, std::size_t sizeInBytes) {
    if (!loadFromMemory(data, sizeInBytes)) throw Exception("Failed to open sound buffer from memory");
}

SoundBuffer::SoundBuffer(InputStream& stream) {
    if (!loadFromStream(stream)) throw Exception("Failed to open sound buffer from stream");
}

SoundBuffer::SoundBuffer(const std::int16_t* samples, std::uint64_t sampleCount, unsigned int channelCount,
                         unsigned int sampleRate, const std::vector<SoundChannel>& channelMap) {
    if (!loadFromSamples(samples, sampleCount, channelCount, sampleRate, channelMap))
        throw Exception("Failed to load sound buffer from samples");
}

SoundBuffer::~SoundBuffer() {
    const SoundList sounds = m_sounds;  // detachBuffer modifie m_sounds
    for (Sound* sound : sounds) sound->detachBuffer();
}

bool SoundBuffer::loadFromFile(const std::filesystem::path& filename) {
    std::ifstream in(filename, std::ios::binary);
    if (!in) {
        err() << "Son introuvable : " << filename.string() << std::endl;
        return false;
    }
    const std::vector<char> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (!loadFromMemory(bytes.data(), bytes.size())) {
        err() << "  (fichier " << filename.string() << ")" << std::endl;
        return false;
    }
    return true;
}

bool SoundBuffer::loadFromMemory(const void* data, std::size_t sizeInBytes) {
    // Le déblocage par un geste doit être en place dès le chargement des sons : sinon le premier clic
    // (qui crée souvent le premier sf::Sound) arrive avant l'écouteur et ce son-là est perdu.
    web_audio_install();
    std::vector<std::int16_t> samples;
    unsigned channels = 0, rate = 0;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    const bool riff = sizeInBytes >= 4 && std::memcmp(bytes, "RIFF", 4) == 0;
    const bool ogg = sizeInBytes >= 4 && std::memcmp(bytes, "OggS", 4) == 0;
    if (!riff && !ogg) {
        err() << "Son : format non pris en charge dans le navigateur (WAV et OGG Vorbis seulement)" << std::endl;
        return false;
    }
    if (riff ? !web::decode_wav(bytes, sizeInBytes, samples, channels, rate)
             : !web::decode_ogg(bytes, sizeInBytes, samples, channels, rate))
        return false;
    m_samples = std::move(samples);
    return update(channels, rate, web::channel_map(channels));
}

bool SoundBuffer::loadFromStream(InputStream& stream) {
    if (!stream.seek(0)) return false;
    std::vector<std::uint8_t> bytes;
    std::uint8_t chunk[4096];
    for (;;) {
        const std::optional<std::size_t> got = stream.read(chunk, sizeof chunk);
        if (!got) return false;
        if (*got == 0) break;
        bytes.insert(bytes.end(), chunk, chunk + *got);
    }
    return loadFromMemory(bytes.data(), bytes.size());
}

bool SoundBuffer::loadFromSamples(const std::int16_t* samples, std::uint64_t sampleCount, unsigned int channelCount,
                                  unsigned int sampleRate, const std::vector<SoundChannel>& channelMap) {
    if (!samples || !sampleCount || !channelCount || !sampleRate || channelMap.size() != channelCount) {
        err() << "Son : échantillons invalides" << std::endl;
        return false;
    }
    m_samples.assign(samples, samples + sampleCount);
    return update(channelCount, sampleRate, channelMap);
}

bool SoundBuffer::saveToFile(const std::filesystem::path&) const {
    err() << "Son : SoundBuffer::saveToFile n'existe pas dans le navigateur" << std::endl;
    return false;
}

const std::int16_t* SoundBuffer::getSamples() const { return m_samples.empty() ? nullptr : m_samples.data(); }
std::uint64_t SoundBuffer::getSampleCount() const { return m_samples.size(); }
unsigned int SoundBuffer::getSampleRate() const { return m_sampleRate; }
unsigned int SoundBuffer::getChannelCount() const { return static_cast<unsigned int>(m_channelMap.size()); }
std::vector<SoundChannel> SoundBuffer::getChannelMap() const { return m_channelMap; }
Time SoundBuffer::getDuration() const { return m_duration; }

SoundBuffer& SoundBuffer::operator=(const SoundBuffer& right) {
    if (this == &right) return *this;
    m_samples = right.m_samples;
    m_sampleRate = right.m_sampleRate;
    m_channelMap = right.m_channelMap;
    m_duration = right.m_duration;
    return *this;  // les sons attachés restent attachés (ils lisent les échantillons à chaque play)
}

bool SoundBuffer::update(unsigned int channelCount, unsigned int sampleRate, const std::vector<SoundChannel>& channelMap) {
    if (!channelCount || !sampleRate || channelMap.size() != channelCount) return false;
    m_sampleRate = sampleRate;
    m_channelMap = channelMap;
    m_duration = seconds(static_cast<float>(m_samples.size()) / static_cast<float>(sampleRate) /
                         static_cast<float>(channelCount));
    return true;
}

void SoundBuffer::attachSound(Sound* sound) const { m_sounds.insert(sound); }
void SoundBuffer::detachSound(Sound* sound) const { m_sounds.erase(sound); }

// --- SoundSource ----------------------------------------------------------------------------------------
namespace {
web::SourceState& state(const SoundSource& s, void* p) {
    (void)s;
    return *static_cast<web::SourceState*>(p);
}
}  // namespace
#define IRAKLIA_STATE state(*this, getSound())

namespace {
// Réglage pendant la lecture : envoyé tout de suite à la voix (sans effet si elle ne joue pas).
void push(const web::SourceState& s) { web_audio_set(s.id, s.volume, s.pitch, s.looping); }
}  // namespace

void SoundSource::setPitch(float pitch) {
    IRAKLIA_STATE.pitch = pitch;
    push(IRAKLIA_STATE);
}
void SoundSource::setPan(float pan) { IRAKLIA_STATE.pan = pan; }
void SoundSource::setVolume(float volume) {
    IRAKLIA_STATE.volume = std::clamp(volume, 0.f, 100.f);
    push(IRAKLIA_STATE);
}
void SoundSource::setSpatializationEnabled(bool enabled) { IRAKLIA_STATE.spatialization = enabled; }
void SoundSource::setPosition(const Vector3f& position) { IRAKLIA_STATE.position = position; }
void SoundSource::setDirection(const Vector3f& direction) { IRAKLIA_STATE.direction = direction; }
void SoundSource::setCone(const Cone& cone) { IRAKLIA_STATE.cone = cone; }
void SoundSource::setVelocity(const Vector3f& velocity) { IRAKLIA_STATE.velocity = velocity; }
void SoundSource::setDopplerFactor(float factor) { IRAKLIA_STATE.doppler = factor; }
void SoundSource::setDirectionalAttenuationFactor(float factor) { IRAKLIA_STATE.directional = factor; }
void SoundSource::setRelativeToListener(bool relative) { IRAKLIA_STATE.relative = relative; }
void SoundSource::setMinDistance(float distance) { IRAKLIA_STATE.min_distance = distance; }
void SoundSource::setMaxDistance(float distance) { IRAKLIA_STATE.max_distance = distance; }
void SoundSource::setMinGain(float gain) { IRAKLIA_STATE.min_gain = gain; }
void SoundSource::setMaxGain(float gain) { IRAKLIA_STATE.max_gain = gain; }
void SoundSource::setAttenuation(float attenuation) { IRAKLIA_STATE.attenuation = attenuation; }
void SoundSource::setEffectProcessor(EffectProcessor) {
    err() << "Son : les effets (EffectProcessor) n'existent pas dans le navigateur" << std::endl;
}
float SoundSource::getPitch() const { return IRAKLIA_STATE.pitch; }
float SoundSource::getPan() const { return IRAKLIA_STATE.pan; }
float SoundSource::getVolume() const { return IRAKLIA_STATE.volume; }
bool SoundSource::isSpatializationEnabled() const { return IRAKLIA_STATE.spatialization; }
Vector3f SoundSource::getPosition() const { return IRAKLIA_STATE.position; }
Vector3f SoundSource::getDirection() const { return IRAKLIA_STATE.direction; }
SoundSource::Cone SoundSource::getCone() const { return IRAKLIA_STATE.cone; }
Vector3f SoundSource::getVelocity() const { return IRAKLIA_STATE.velocity; }
float SoundSource::getDopplerFactor() const { return IRAKLIA_STATE.doppler; }
float SoundSource::getDirectionalAttenuationFactor() const { return IRAKLIA_STATE.directional; }
bool SoundSource::isRelativeToListener() const { return IRAKLIA_STATE.relative; }
float SoundSource::getMinDistance() const { return IRAKLIA_STATE.min_distance; }
float SoundSource::getMaxDistance() const { return IRAKLIA_STATE.max_distance; }
float SoundSource::getMinGain() const { return IRAKLIA_STATE.min_gain; }
float SoundSource::getMaxGain() const { return IRAKLIA_STATE.max_gain; }
float SoundSource::getAttenuation() const { return IRAKLIA_STATE.attenuation; }

SoundSource& SoundSource::operator=(const SoundSource& right) {
    if (this == &right) return *this;
    web::SourceState& me = IRAKLIA_STATE;
    const int id = me.id;
    const bool looping = me.looping;
    me = state(right, right.getSound());
    me.id = id;
    me.looping = looping;  // propriété de Sound, copiée par Sound::operator=
    return *this;
}

// --- Sound ------------------------------------------------------------------------------------------------
struct Sound::Impl : web::SourceState {
    const SoundBuffer* buffer = nullptr;
    bool paused = false;
    double offset = 0;  // secondes dans le tampon (pause, setPlayingOffset)
};

Sound::Sound(const SoundBuffer& buffer) : m_impl(std::make_unique<Impl>()) {
    m_impl->id = web::next_sound_id();
    setBuffer(buffer);
}

Sound::Sound(const Sound& copy) : SoundSource(copy), m_impl(std::make_unique<Impl>()) {
    SoundSource::operator=(copy);
    m_impl->looping = copy.m_impl->looping;  // (operator= de SoundSource ne copie pas la boucle)
    m_impl->id = web::next_sound_id();
    if (copy.m_impl->buffer) setBuffer(*copy.m_impl->buffer);
}

Sound::~Sound() {
    web_audio_stop(m_impl->id);
    if (m_impl->buffer) m_impl->buffer->detachSound(this);
}

void Sound::play() {
    Impl& s = *m_impl;
    if (!s.buffer || s.buffer->getSampleCount() == 0) return;
    const unsigned ch = s.buffer->getChannelCount();
    const int frames = static_cast<int>(s.buffer->getSampleCount() / ch);
    // un son qui joue déjà repart du début (s.offset vaut 0 hors pause), comme en natif
    (void)web_audio_play(s.id, s.buffer->getSamples(), frames, static_cast<int>(ch),
                                        static_cast<int>(s.buffer->getSampleRate()), s.volume, s.pitch, s.looping,
                                        s.offset);
    s.paused = false;
    s.offset = 0;
}

void Sound::pause() {
    Impl& s = *m_impl;
    const double at = web_audio_position(s.id);
    if (at < 0) return;
    web_audio_stop(s.id);
    s.offset = at;
    s.paused = true;
}

void Sound::stop() {
    web_audio_stop(m_impl->id);
    m_impl->paused = false;
    m_impl->offset = 0;
}

void Sound::setBuffer(const SoundBuffer& buffer) {
    if (m_impl->buffer) {
        stop();
        m_impl->buffer->detachSound(this);
    }
    m_impl->buffer = &buffer;
    m_impl->buffer->attachSound(this);
}

void Sound::setLooping(bool loop) {
    m_impl->looping = loop;
    push(*m_impl);
}

void Sound::setPlayingOffset(Time timeOffset) {
    Impl& s = *m_impl;
    const bool playing = web_audio_playing(s.id) != 0;
    s.offset = std::max(0.0, static_cast<double>(timeOffset.asSeconds()));
    if (playing) {
        s.paused = true;  // play() repart de s.offset
        play();
    }
}

void Sound::setEffectProcessor(EffectProcessor effectProcessor) { SoundSource::setEffectProcessor(std::move(effectProcessor)); }

const SoundBuffer& Sound::getBuffer() const { return *m_impl->buffer; }

bool Sound::isLooping() const { return m_impl->looping; }

Time Sound::getPlayingOffset() const {
    const double at = web_audio_position(m_impl->id);
    return seconds(static_cast<float>(at >= 0 ? at : m_impl->offset));
}

Sound::Status Sound::getStatus() const {
    if (m_impl->paused) return Status::Paused;
    return web_audio_playing(m_impl->id) ? Status::Playing : Status::Stopped;
}

Sound& Sound::operator=(const Sound& right) {
    if (this == &right) return *this;
    SoundSource::operator=(right);
    stop();
    m_impl->looping = right.m_impl->looping;
    if (right.m_impl->buffer) setBuffer(*right.m_impl->buffer);
    return *this;
}

void Sound::detachBuffer() {
    stop();
    m_impl->buffer = nullptr;
}

void* Sound::getSound() const { return static_cast<web::SourceState*>(m_impl.get()); }

}  // namespace sf
