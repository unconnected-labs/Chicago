#include "audio/voice.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <utility>

#include <SDL3/SDL.h>
#include <opus.h>

namespace chicago {
namespace {

#ifdef SDL_PLATFORM_ANDROID
std::atomic<int> g_permission{0};  // 0 unasked or waiting, 1 given, -1 refused
void SDLCALL answered(void*, const char*, bool granted) { g_permission = granted ? 1 : -1; }
#endif

float level(const std::int16_t* samples, int count) {
    double sum = 0;
    for (int i = 0; i < count; ++i) sum += double(samples[i]) * samples[i];
    return count ? float(std::sqrt(sum / count) / 32768) : 0.0f;
}

}  // namespace

int Syllables::feed(const std::int16_t* samples, int count) {
    constexpr int kWindow = 480;  // 10 ms
    constexpr float kFloor = 0.008f;
    int out = kNone;
    for (int at = 0; at < count; at += kWindow) {
        env_ = (env_ + level(samples + at, std::min(kWindow, count - at))) / 2;
        ++since_;
        if (in_) {
            peak_ = std::max(peak_, env_);
            if (env_ < kFloor || env_ < peak_ * 0.55f) in_ = false, trough_ = env_;
        } else {
            trough_ = std::min(trough_, env_);
            // nobody says more than a dozen a second
            if (env_ > kFloor && env_ > trough_ * 1.6f && since_ >= 8) in_ = true, peak_ = env_, since_ = 0, out = kNew;
        }
        if (in_ && out == kNone) out = kStill;
    }
    return out;
}

int VoiceChat::beat(std::uint64_t who) {
    if (!who) return std::exchange(beat_, 0);
    const auto found = heard_.find(who);
    return found == heard_.end() ? 0 : std::exchange(found->second.beat, 0);
}

VoiceChat::VoiceChat() = default;

VoiceChat::~VoiceChat() {
    close();
    if (encoder_) opus_encoder_destroy(encoder_);
}

void VoiceChat::DecoderDeleter::operator()(OpusDecoder* d) const { opus_decoder_destroy(d); }

bool VoiceChat::loud(const std::int16_t* samples, int count) { return level(samples, count) > 0.008f; }  // -42 dB

std::vector<std::string> VoiceChat::microphones() {
    std::vector<std::string> out;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return out;
    int count = 0;
    SDL_AudioDeviceID* ids = SDL_GetAudioRecordingDevices(&count);
    for (int i = 0; i < count; ++i)
        if (const char* name = SDL_GetAudioDeviceName(ids[i]); name && *name) out.emplace_back(name);
    SDL_free(ids);
    return out;
}

void VoiceChat::use(const std::string& name) {
    if (name == name_) return;
    name_ = name;
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    asked_ = false;  // look again right away
    waiting_.clear();
}

void VoiceChat::open() {
    wanted_ = true;
    device();
}

void VoiceChat::device() {
    if (stream_ || std::getenv("CHICAGO_MUTE")) return;
#ifdef SDL_PLATFORM_ANDROID
    if (!asked_) {
        asked_ = true;
        SDL_RequestAndroidPermission("android.permission.RECORD_AUDIO", answered, nullptr);
    }
    if (g_permission != 1) return;
#else
    // none last time: look again in a bit, someone might plug one in
    if (asked_ && --retry_ > 0) return;
    asked_ = true;
    retry_ = 300;
#endif
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return SDL_Log("voice: %s", SDL_GetError());
#ifndef SDL_PLATFORM_ANDROID
    // pipewire happily opens "the default" when theres no mic at all, so count them first
    int mics = 0;
    SDL_free(SDL_GetAudioRecordingDevices(&mics));
    if (mics == 0) return SDL_Log("voice: no microphone");
#endif
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, kRate};
    SDL_AudioDeviceID chosen = SDL_AUDIO_DEVICE_DEFAULT_RECORDING;
    if (!name_.empty()) {
        int count = 0;
        SDL_AudioDeviceID* ids = SDL_GetAudioRecordingDevices(&count);
        for (int i = 0; i < count; ++i)
            if (const char* name = SDL_GetAudioDeviceName(ids[i]); name && name_ == name) chosen = ids[i];
        SDL_free(ids);
    }
    stream_ = SDL_OpenAudioDeviceStream(chosen, &spec, nullptr, nullptr);
    if (!stream_) return SDL_Log("voice: no microphone: %s", SDL_GetError());
    SDL_ResumeAudioStreamDevice(stream_);
}

void VoiceChat::close() {
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    wanted_ = asked_ = false;
    waiting_.clear();
    mine_ = {};
    beat_ = gate_ = 0;
}

void VoiceChat::feed(const std::int16_t* samples, int count) { waiting_.insert(waiting_.end(), samples, samples + count); }

std::vector<std::vector<std::uint8_t>> VoiceChat::capture(bool talking, bool open_mic) {
    std::vector<std::vector<std::uint8_t>> out;
    if (!wanted_) return out;
    device();  // the permission may only now have come
    if (stream_) {
        std::int16_t chunk[kFrame];
        for (int got; (got = SDL_GetAudioStreamData(stream_, chunk, sizeof(chunk))) > 0;) feed(chunk, got / 2);
    }
    if (!encoder_) {
        int error = 0;
        encoder_ = opus_encoder_create(kRate, 1, OPUS_APPLICATION_VOIP, &error);
        if (error != OPUS_OK) return out;
        opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(20000));
        opus_encoder_ctl(encoder_, OPUS_SET_INBAND_FEC(1));
        opus_encoder_ctl(encoder_, OPUS_SET_PACKET_LOSS_PERC(5));
    }
    // never more than a fifth of a second behind
    if (waiting_.size() > std::size_t(kFrame) * 10) waiting_.erase(waiting_.begin(), waiting_.end() - kFrame * 10);
    std::size_t used = 0;
    for (; waiting_.size() - used >= std::size_t(kFrame); used += kFrame) {
        const std::int16_t* frame = waiting_.data() + used;
        const bool heard = loud(frame, kFrame);
        if (gate_ > 0) --gate_;
        if (open_mic && heard) gate_ = 20;  // 0.4 s past the last of it
        if (!talking && gate_ == 0) continue;
        beat_ = std::max(beat_, mine_.feed(frame, kFrame));
        std::vector<std::uint8_t> packet(kMostPacket);
        const int size = opus_encode(encoder_, frame, kFrame, packet.data() + 2, int(kMostPacket) - 2);
        if (size <= 0) continue;
        packet[0] = std::uint8_t(number_ & 255), packet[1] = std::uint8_t(number_ >> 8);
        ++number_;
        packet.resize(std::size_t(size) + 2);
        out.push_back(std::move(packet));
    }
    waiting_.erase(waiting_.begin(), waiting_.begin() + std::ptrdiff_t(used));
    return out;
}

std::vector<std::int16_t> VoiceChat::decode(std::uint64_t who, const std::uint8_t* data, std::size_t size) {
    std::vector<std::int16_t> out;
    if (size < 3 || size > kMostPacket) return out;
    // only 20 ms packets are sent
    if (opus_packet_get_nb_samples(data + 2, opus_int32(size - 2), kRate) != kFrame) return out;
    if (heard_.size() >= 64 && !heard_.count(who)) return out;
    Speaker& s = heard_[who];
    if (!s.decoder) {
        int error = 0;
        s.decoder.reset(opus_decoder_create(kRate, 1, &error));
        if (error != OPUS_OK) return heard_.erase(who), out;
    }
    const int number = data[0] | data[1] << 8;
    const int gap = s.next < 0 ? 0 : std::int16_t(std::uint16_t(number - s.next));
    if (gap < 0) return out;  // late: already past
    s.next = (number + 1) & 0xffff;
    // a few lost are guessed at, the last of them from this one's spare copy
    for (int lost = std::min(gap, 5); lost > 0; --lost) {
        std::int16_t pcm[kFrame];
        const int got = opus_decode(s.decoder.get(), lost == 1 ? data + 2 : nullptr,
                                    lost == 1 ? opus_int32(size - 2) : 0, pcm, kFrame, lost == 1 ? 1 : 0);
        if (got > 0) out.insert(out.end(), pcm, pcm + got);
    }
    std::int16_t pcm[kFrame];
    const int got = opus_decode(s.decoder.get(), data + 2, opus_int32(size - 2), pcm, kFrame, 0);
    if (got > 0) out.insert(out.end(), pcm, pcm + got);
    s.beat = std::max(s.beat, s.syllables.feed(out.data(), int(out.size())));
    return out;
}

std::vector<std::uint64_t> VoiceChat::speakers() const {
    std::vector<std::uint64_t> out;
    for (const auto& [who, s] : heard_) out.push_back(who);
    return out;
}

}  // namespace chicago
