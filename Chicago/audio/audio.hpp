#pragma once
#include <cstdint>
#include <utility>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <array>

// FMOD's c interface: its c++ one only links with microsoft's compiler
using FMOD_MODE = unsigned int;
struct FMOD_SYSTEM; struct FMOD_SOUND; struct FMOD_CHANNEL; struct FMOD_CHANNELGROUP;

namespace chicago {

// thin wrapper over FMOD core
class Audio {
public:
    // the buses of default_bus_layout.tres that the settings can change
    enum Bus { kMaster, kSfx, kFadeBypass, kMusic, kGuitar, kBusCount };

    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    int load(const std::string& path, bool looping = false);  // -1 on failure
    // pan: -1 is all left, 1 all right, 0 in the middle
    void loop(int sound, float volume_db, bool on, float pitch = 1, Bus bus = kSfx, float pan = 0);  // starts or stops a looping sound
    void set_music(const std::string& path);  // streamed, looping
    void play(int sound, float volume_db, Bus bus = kSfx, float pitch = 1, float pan = 0);
    void set_bus(Bus bus, float linear);
    // just the stretch of a sound from `from` lasting `seconds`
    void play_part(int sound, float from, float seconds, float volume_db, Bus bus, int voice = -1, float pitch = 1,
                   float pan = 0);
    // how far into its soud a voice is, in seconds
    float position(int voice) const;
    void play_music(float volume_db);
    void stop_music();
    // one song played through once, streamed
    void play_song(const std::string& path, float volume_db);
    bool song_playing() const;
    void update();
    void suspend(bool on);  // silent while the app is off screen
    std::size_t memory() const;  // bytes FMOD holds
    // a voice letter: kept as samples, so each time it is said it can be filtered for how far off
    // the speaker is
    int load_voice(const std::string& path);  // -1 on failure
    // voice chat: 48 kHz mono as it arrives, one stream a speaker
    void speaker_push(std::uint64_t who, const std::int16_t* samples, std::size_t count, float gain, float pan = 0);
    void speaker_drop(std::uint64_t who);
    void speakers_clear();
    // on master and cut at 5 kHz like voice_audio.tscn, unless told otherwise
    void say(int voice, float multiplier, float pitch, Bus bus = kMaster, float cutoff = 5000, float pan = 0);

private:
    FMOD_CHANNEL* start(FMOD_SOUND* sound, float volume_db, Bus bus, float pitch = 1, float pan = 0);
    std::map<int, FMOD_CHANNEL*> loops_, parts_;
    std::map<std::pair<std::string, bool>, int> loaded_;

    FMOD_SYSTEM* system_ = nullptr;
    FMOD_SOUND* music_ = nullptr;
    FMOD_SOUND* song_ = nullptr;
    FMOD_CHANNEL* song_channel_ = nullptr;
    std::vector<FMOD_SOUND*> sounds_;
    // streamed files, read off the drive once and played from here after
    std::map<std::string, std::vector<char>> files_;
    FMOD_SOUND* stream(const std::string& path, FMOD_MODE mode);
    struct Voice { std::vector<std::int16_t> samples; int channels = 0, rate = 0; };
    struct Speaker;
    std::map<std::uint64_t, std::unique_ptr<Speaker>> speakers_;
    std::vector<Voice> voices_;
    std::vector<std::pair<FMOD_SOUND*, FMOD_CHANNEL*>> spoken_;  // released when done
    std::array<FMOD_CHANNELGROUP*, kBusCount> buses_{};
};

}  // namespace chicago
