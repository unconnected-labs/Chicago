#include "audio/audio.hpp"
#include "core/packs.hpp"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <SDL3/SDL_log.h>
#include <fmod.h>
#include <fmod_errors.h>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <mutex>

#include "audio/voice_filter.hpp"

namespace chicago {
namespace {

bool ok(FMOD_RESULT result, const char* what) {
    if (result == FMOD_OK) return true;
    SDL_Log("FMOD: %s failed: %s", what, FMOD_ErrorString(result));
    return false;
}

}  // namespace

Audio::Audio() {
    if (!ok(FMOD_System_Create(&system_, FMOD_VERSION), "System_Create")) return;
    // tests and captures: everything runs as usual, nothing reaches the speakers
    if (std::getenv("CHICAGO_MUTE")) ok(FMOD_System_SetOutput(system_, FMOD_OUTPUTTYPE_NOSOUND), "setOutput");
    if (!ok(FMOD_System_Init(system_, 32, FMOD_INIT_NORMAL, nullptr), "init")) {
        FMOD_System_Release(system_);
        system_ = nullptr;
        return;
    }
    // new groups are children of the master group, like buses sending to Master
    ok(FMOD_System_GetMasterChannelGroup(system_, &buses_[kMaster]), "getMasterChannelGroup");
    const char* names[] = {"Master", "SFX", "FadeBypass", "Music", "Guitar"};
    for (int i = kSfx; i < kBusCount; ++i) ok(FMOD_System_CreateChannelGroup(system_, names[i], &buses_[i]), "createChannelGroup");
}

// a speaker's sound: a ring the network fills and FMOD's mixer empties
struct Audio::Speaker {
    static constexpr std::size_t kSize = 48000, kStart = 2880;  // a second, 60 ms in hand before it plays
    std::mutex lock;
    std::int16_t ring[kSize];
    std::size_t head = 0, held = 0;
    bool playing = false;
    FMOD_SOUND* sound = nullptr;
    FMOD_CHANNEL* channel = nullptr;

    static FMOD_RESULT F_CALL read(FMOD_SOUND* sound, void* data, unsigned bytes) {
        void* mine = nullptr;
        FMOD_Sound_GetUserData(sound, &mine);
        auto* out = static_cast<std::int16_t*>(data);
        const std::size_t count = bytes / 2;
        std::memset(data, 0, bytes);
        if (auto* s = static_cast<Speaker*>(mine)) {
            const std::lock_guard<std::mutex> hold(s->lock);
            if (!s->playing && s->held >= kStart) s->playing = true;
            if (s->playing) {
                const std::size_t take = std::min(count, s->held);
                for (std::size_t i = 0; i < take; ++i) out[i] = s->ring[(s->head + i) % kSize];
                s->head = (s->head + take) % kSize;
                s->held -= take;
                if (s->held == 0) s->playing = false;  // run dry: gather again
            }
        }
        return FMOD_OK;
    }
};

void Audio::speaker_push(std::uint64_t who, const std::int16_t* samples, std::size_t count, float gain, float pan) {
    if (!system_) return;
    std::unique_ptr<Speaker>& s = speakers_[who];
    if (!s) {
        s = std::make_unique<Speaker>();
        FMOD_CREATESOUNDEXINFO info{};
        info.cbsize = sizeof(info);
        info.numchannels = 1;
        info.defaultfrequency = 48000;
        info.format = FMOD_SOUND_FORMAT_PCM16;
        info.length = 48000 * 2;  // bytes before it loops
        info.decodebuffersize = 960;
        info.pcmreadcallback = Speaker::read;
        info.userdata = s.get();
        if (!ok(FMOD_System_CreateSound(system_, nullptr, FMOD_OPENUSER | FMOD_LOOP_NORMAL | FMOD_CREATESTREAM, &info,
                                        &s->sound), "createSound (voice)"))
            s->sound = nullptr;
        else
            ok(FMOD_System_PlaySound(system_, s->sound, buses_[kMaster], 0, &s->channel), "playSound (voice)");
    }
    if (s->channel) FMOD_Channel_SetVolume(s->channel, gain), FMOD_Channel_SetPan(s->channel, pan);
    const std::lock_guard<std::mutex> hold(s->lock);
    for (std::size_t i = 0; i < count; ++i) {
        s->ring[(s->head + s->held) % Speaker::kSize] = samples[i];
        if (s->held < Speaker::kSize) ++s->held;
        else s->head = (s->head + 1) % Speaker::kSize;
    }
    // fallen behind: skip to what is being said now
    if (s->held > Speaker::kStart * 4) {
        s->head = (s->head + s->held - Speaker::kStart) % Speaker::kSize;
        s->held = Speaker::kStart;
    }
}

void Audio::speaker_drop(std::uint64_t who) {
    const auto found = speakers_.find(who);
    if (found == speakers_.end()) return;
    if (found->second->channel) FMOD_Channel_Stop(found->second->channel);
    if (found->second->sound) FMOD_Sound_Release(found->second->sound);  // waits for the reader
    speakers_.erase(found);
}

void Audio::speakers_clear() {
    while (!speakers_.empty()) speaker_drop(speakers_.begin()->first);
}

Audio::~Audio() {
    speakers_clear();
    for (FMOD_SOUND* sound : sounds_) FMOD_Sound_Release(sound);
    for (const auto& [sound, channel] : spoken_) FMOD_Sound_Release(sound);
    if (music_) FMOD_Sound_Release(music_);
    if (system_) FMOD_System_Release(system_);
}

int Audio::load(const std::string& original, bool looping) {
    const std::string path = packs::resolve(original);
    // asked for again (a shop's voice, each visit), it is the one already held
    const auto key = std::make_pair(path, looping);
    if (const auto held = loaded_.find(key); held != loaded_.end()) return held->second;
    FMOD_SOUND* sound = nullptr;
    // the long loops are streamed, not held
    std::error_code error;
    const bool streamed = (looping || path.find("/Guitar/") != std::string::npos) &&
                          std::filesystem::file_size(path, error) > 100'000 && !error;
    const bool packed = original.find("/.chicago_export/guitar/") != std::string::npos;
    const FMOD_MODE mode = (looping ? FMOD_LOOP_NORMAL : FMOD_DEFAULT) | (streamed ? FMOD_CREATESTREAM : FMOD_DEFAULT) |
                           (packed ? FMOD_CREATECOMPRESSEDSAMPLE : FMOD_DEFAULT);
    if (!system_) return -1;
    if (streamed) sound = stream(path, mode);
    else if (!ok(FMOD_System_CreateSound(system_, path.c_str(), mode, nullptr, &sound), "createSound")) sound = nullptr;
    if (!sound) return -1;
    sounds_.push_back(sound);
    return loaded_[key] = int(sounds_.size()) - 1;
}

FMOD_SOUND* Audio::stream(const std::string& path, FMOD_MODE mode) {
    auto found = files_.find(path);
    if (found == files_.end()) {
        std::ifstream in(path, std::ios::binary);
        std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
        if (bytes.empty()) return nullptr;
        found = files_.emplace(path, std::move(bytes)).first;
    }
    FMOD_CREATESOUNDEXINFO info{};
    info.cbsize = sizeof(info);
    info.length = unsigned(found->second.size());
    FMOD_SOUND* sound = nullptr;
    if (!ok(FMOD_System_CreateStream(system_, found->second.data(), mode | FMOD_OPENMEMORY_POINT, &info, &sound), "createStream"))
        return nullptr;
    return sound;
}

void Audio::set_music(const std::string& path) {
    // streamed, so the track is not held decoded
    if (system_) music_ = stream(packs::resolve(path), FMOD_LOOP_NORMAL);
}

void Audio::set_bus(Bus bus, float linear) {
    if (buses_[bus]) FMOD_ChannelGroup_SetVolume(buses_[bus], linear);
}

FMOD_CHANNEL* Audio::start(FMOD_SOUND* sound, float volume_db, Bus bus, float pitch, float pan) {
    FMOD_CHANNEL* channel = nullptr;
    if (!sound || !ok(FMOD_System_PlaySound(system_, sound, buses_[bus], true, &channel), "playSound")) return nullptr;
    FMOD_Channel_SetVolume(channel, std::pow(10.0f, volume_db / 20.0f));
    if (pan != 0) FMOD_Channel_SetPan(channel, pan);
    float frequency = 0;
    if (pitch != 1 && FMOD_Channel_GetFrequency(channel, &frequency) == FMOD_OK) FMOD_Channel_SetFrequency(channel, frequency * pitch);
    FMOD_Channel_SetPaused(channel, false);
    return channel;
}

void Audio::loop(int sound, float volume_db, bool on, float pitch, Bus bus, float pan) {
    auto found = loops_.find(sound);
    if (on && found == loops_.end() && sound >= 0 && sound < int(sounds_.size()))
        loops_[sound] = start(sounds_[sound], volume_db, bus);
    else if (!on && found != loops_.end()) {
        if (found->second) FMOD_Channel_Stop(found->second);
        loops_.erase(found);
    }
    if (const auto playing = loops_.find(sound); playing != loops_.end() && playing->second) {
        FMOD_Channel_SetVolume(playing->second, std::pow(10.0f, volume_db / 20));
        FMOD_Channel_SetPan(playing->second, pan);
        float rate = 0;
        if (FMOD_Sound_GetDefaults(sounds_[sound], &rate, nullptr) == FMOD_OK) FMOD_Channel_SetFrequency(playing->second, rate * pitch);
    }
}

void Audio::play(int sound, float volume_db, Bus bus, float pitch, float pan) {
    if (sound >= 0 && sound < int(sounds_.size())) start(sounds_[sound], volume_db, bus, pitch, pan);
}

float Audio::position(int voice) const {
    const auto found = parts_.find(voice);
    FMOD_BOOL playing = false;
    unsigned at = 0;
    // a finished or reused channel answers with an error
    if (found == parts_.end() || FMOD_Channel_IsPlaying(found->second, &playing) != FMOD_OK || !playing ||
        FMOD_Channel_GetPosition(found->second, &at, FMOD_TIMEUNIT_MS) != FMOD_OK)
        return -1;
    return float(at) / 1000;
}

void Audio::play_part(int sound, float from, float seconds, float volume_db, Bus bus, int voice, float pitch, float pan) {
    if (sound < 0 || sound >= int(sounds_.size())) return;
    FMOD_CHANNEL* channel = start(sounds_[sound], volume_db, bus, pitch, pan);
    if (!channel) return;
    if (voice >= 0) {
        if (const auto old = parts_.find(voice); old != parts_.end()) FMOD_Channel_Stop(old->second);
        parts_[voice] = channel;
    }
    FMOD_Channel_SetPosition(channel, unsigned(from * 1000), FMOD_TIMEUNIT_MS);
    int rate = 48000;
    FMOD_System_GetSoftwareFormat(system_, &rate, nullptr, nullptr);
    unsigned long long clock = 0;
    if (FMOD_Channel_GetDSPClock(channel, nullptr, &clock) == FMOD_OK)
        FMOD_Channel_SetDelay(channel, 0, clock + static_cast<unsigned long long>(seconds / pitch * float(rate)), true);
}

// one piece of music at a time: whatever was playing gives way
void Audio::play_music(float volume_db) {
    stop_music();
    start(music_, volume_db, kMusic);
}

void Audio::play_song(const std::string& path, float volume_db) {
    if (!system_) return;
    stop_music();
    if (song_) FMOD_Sound_Release(song_), song_ = nullptr;
    song_ = stream(path, FMOD_LOOP_OFF);
    if (!song_) return;
    song_channel_ = start(song_, volume_db, kMusic, 1);
}

bool Audio::song_playing() const {
    FMOD_BOOL playing = false;
    return song_channel_ && FMOD_Channel_IsPlaying(song_channel_, &playing) == FMOD_OK && playing;
}

void Audio::stop_music() {
    // music is the only thing on its bus
    if (buses_[kMusic]) FMOD_ChannelGroup_Stop(buses_[kMusic]);
}

std::size_t Audio::memory() const {
    int now = 0, most = 0;
    FMOD_Memory_GetStats(&now, &most, false);
    return std::size_t(now);
}

int Audio::load_voice(const std::string& original) {
    const std::string path = packs::resolve(original);
    FMOD_SOUND* sound = nullptr;
    if (!system_ || !ok(FMOD_System_CreateSound(system_, path.c_str(), FMOD_CREATESAMPLE, nullptr, &sound), "createSound"))
        return -1;
    Voice voice;
    float rate = 0;
    unsigned bytes = 0, got = 0, rest = 0;
    FMOD_SOUND_FORMAT format{};
    void *first = nullptr, *second = nullptr;
    FMOD_Sound_GetFormat(sound, nullptr, &format, &voice.channels, nullptr);
    FMOD_Sound_GetDefaults(sound, &rate, nullptr);
    FMOD_Sound_GetLength(sound, &bytes, FMOD_TIMEUNIT_PCMBYTES);
    voice.rate = int(rate);
    if (format == FMOD_SOUND_FORMAT_PCM16 && ok(FMOD_Sound_Lock(sound, 0, bytes, &first, &second, &got, &rest), "lock")) {
        voice.samples.resize(got / 2);
        std::memcpy(voice.samples.data(), first, voice.samples.size() * 2);
        FMOD_Sound_Unlock(sound, first, second, got, rest);
    }
    FMOD_Sound_Release(sound);
    if (voice.samples.empty()) return -1;
    voices_.push_back(std::move(voice));
    return int(voices_.size()) - 1;
}

void Audio::say(int id, float multiplier, float pitch, Bus bus, float cutoff, float pan) {
    std::erase_if(spoken_, [](const auto& s) {
        FMOD_BOOL playing = false;
        if (s.second && FMOD_Channel_IsPlaying(s.second, &playing) == FMOD_OK && playing) return false;
        FMOD_Sound_Release(s.first);
        return true;
    });
    if (!system_ || id < 0 || id >= int(voices_.size())) return;
    const Voice& voice = voices_[std::size_t(id)];
    // Godot filters what it has already pitched, so the cutoff moves with it
    std::vector<std::int16_t> heard =
        godot_distance(voice.samples, voice.channels, voice.rate, multiplier, cutoff / pitch);
    FMOD_CREATESOUNDEXINFO info{};
    info.cbsize = sizeof info;
    info.length = unsigned(heard.size() * 2);
    info.numchannels = voice.channels;
    info.defaultfrequency = voice.rate;
    info.format = FMOD_SOUND_FORMAT_PCM16;
    FMOD_SOUND* sound = nullptr;
    if (!ok(FMOD_System_CreateSound(system_, reinterpret_cast<const char*>(heard.data()), FMOD_OPENMEMORY | FMOD_OPENRAW, &info,
                                 &sound),
            "createSound"))
        return;
    spoken_.emplace_back(sound, start(sound, 0, bus, pitch, pan));
}

void Audio::suspend(bool on) {
    if (!system_) return;
    on ? FMOD_System_MixerSuspend(system_) : FMOD_System_MixerResume(system_);
}

void Audio::update() {
    if (system_) FMOD_System_Update(system_);
}

}  // namespace chicago
