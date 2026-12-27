// voice chat's two ends: the microphone, gated and packed with Opus
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct SDL_AudioStream;
struct OpusEncoder;
struct OpusDecoder;

namespace chicago {

// picks the syllables out of a voice by how its loudness rises and dips, so a mouth can keep
// the talkers pace
class Syllables {
public:
    enum { kNone, kStill, kNew };  // whats in these samples: nothing, one going on, one starting
    int feed(const std::int16_t* samples, int count);

private:
    float env_ = 0, peak_ = 0, trough_ = 0;
    int since_ = 100;  // 10 ms windows from the last start
    bool in_ = false;
};

class VoiceChat {
public:
    static constexpr int kRate = 48000, kFrame = kRate / 50;  // 20 ms a packet
    static constexpr std::size_t kMostPacket = 400;

    VoiceChat();
    ~VoiceChat();
    VoiceChat(const VoiceChat&) = delete;
    VoiceChat& operator=(const VoiceChat&) = delete;

    // the microphones plugged in, by name
    static std::vector<std::string> microphones();
    // which of them to listen to, "" or one thats gone: the systems default
    void use(const std::string& name);
    // the microphone is opened when first wanted and shut when voice is off
    void open();
    void close();
    bool open_already() const { return wanted_; }
    // what has been heard since the last call, as packets to send: while `talking` (a key held)
    std::vector<std::vector<std::uint8_t>> capture(bool talking, bool open_mic);
    bool no_mic() const { return wanted_ && asked_ && !stream_; }  // looked, found none
    // the Syllables of what was captured or decoded since the last ask, 0 is our own voice
    int beat(std::uint64_t who);
    void feed(const std::int16_t* samples, int count);

    // one speaker's packet as samples
    std::vector<std::int16_t> decode(std::uint64_t who, const std::uint8_t* data, std::size_t size);
    static bool loud(const std::int16_t* samples, int count);
    void forget(std::uint64_t who) { heard_.erase(who); }
    void clear() { heard_.clear(); }
    std::vector<std::uint64_t> speakers() const;

private:
    struct DecoderDeleter { void operator()(OpusDecoder* d) const; };
    struct Speaker {
        std::unique_ptr<OpusDecoder, DecoderDeleter> decoder;
        int next = -1;  // the number expected
        Syllables syllables;
        int beat = 0;
    };
    OpusEncoder* encoder_ = nullptr;
    SDL_AudioStream* stream_ = nullptr;
    bool wanted_ = false, asked_ = false;
    std::vector<std::int16_t> waiting_;  // not yet a frame
    std::map<std::uint64_t, Speaker> heard_;
    std::uint16_t number_ = 0;
    int retry_ = 0;
    Syllables mine_;
    int beat_ = 0, gate_ = 0;  // gate: frames left of the open mic staying open
    std::string name_;
    void device();
};

}  // namespace chicago
