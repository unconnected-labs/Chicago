// voice chat's two ends: the microphone, gated and packed with Opus
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

struct SDL_AudioStream;
struct OpusEncoder;
struct OpusDecoder;

namespace chicago {

class VoiceChat {
public:
    static constexpr int kRate = 48000, kFrame = kRate / 50;  // 20 ms a packet
    static constexpr std::size_t kMostPacket = 400;

    VoiceChat();
    ~VoiceChat();
    VoiceChat(const VoiceChat&) = delete;
    VoiceChat& operator=(const VoiceChat&) = delete;

    // the microphone is opened when first wanted and shut when voice is off
    void open();
    void close();
    bool open_already() const { return wanted_; }
    // what has been heard since the last call, as packets to send: while `talking` (a key held)
    std::vector<std::vector<std::uint8_t>> capture(bool talking, bool open_mic);
    bool no_mic() const { return wanted_ && asked_ && !stream_; }  // looked, found none
    bool speaking() const { return speaking_ > 0; }  // our own voice, for the mouth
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
    };
    OpusEncoder* encoder_ = nullptr;
    SDL_AudioStream* stream_ = nullptr;
    bool wanted_ = false, asked_ = false;
    std::vector<std::int16_t> waiting_;  // not yet a frame
    std::map<std::uint64_t, Speaker> heard_;
    std::uint16_t number_ = 0;
    int retry_ = 0;
    int speaking_ = 0, gate_ = 0;  // frames left: mouth moving, open mic staying open
    void device();
};

}  // namespace chicago
