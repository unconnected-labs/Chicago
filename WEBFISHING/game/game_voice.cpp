// voice chat: what goes out from the microphone, what comes in and how loud
#include <algorithm>
#include <cmath>

#include "game/game_internal.hpp"

namespace chicago {
namespace {

constexpr int kSweepEvery = 5 * 60, kWaitFor = 45 * 60;  // ticks

}  // namespace

bool Game::voice_on() const {
    return active_ && options_.choice[kVoice] == 1 && session_.connected() && !session_.offline();
}

bool Game::mic_there() const { return !paused_ && !hidden_ && !in_menu() && voice_on(); }

bool Game::mic_shown() const { return !touch_ && mic_there(); }

Rect Game::mic_button() const { return {width_ / 2 + 222, height_ - 108, 56, 56}; }

void Game::toggle_voice_mute() {
    if (options_.choice[kVoice] != 1 || options_.choice[kVoiceMode] != 1) return;
    voice_muted_ = !voice_muted_;
    saves_.set_voice_muted(voice_muted_);
}

void Game::step_voice() {
    if (++sweep_wait_ >= kSweepEvery) sweep_wait_ = 0, sweep_players();
    if (!voice_on()) {
        ptt_held_ = false;
        if (talk_.open_already()) talk_.close();
        audio_.speakers_clear();
        talk_.clear();
        return;
    }
    talk_.use(options_.mic);
    const bool open_mic = options_.choice[kVoiceMode] == 1;
    if (!mic_shown()) mic_held_ = false;
    const bool held_down =
        mic_held_ || (!typing_ && !paused_ &&
                      (held("chicago_talk") || (!open_mic && held("chicago_mute")) || (touch_ && touch_->talking())));
    ptt_held_ = !open_mic && held_down;
    // push to talk is muted by not holding it, the mute is only for open mic
    if (open_mic && voice_muted_) {
        if (talk_.open_already()) talk_.close();
    } else if (open_mic || held_down) {
        talk_.open();
    }
    for (const std::vector<std::uint8_t>& packet : talk_.capture(held_down, open_mic)) session_.send_voice(packet);
    if (const int beat = talk_.beat(0)) speech_->voice(0, beat == Syllables::kNew);
}

void Game::voice_heard(std::uint64_t who, const std::string& packet) {
    if (!voice_on() || silenced(who)) return;
    const std::vector<std::int16_t> samples =
        talk_.decode(who, reinterpret_cast<const std::uint8_t*>(packet.data()), packet.size());
    if (samples.empty()) return;
    // only those in the same place are heard: from nearby, full to 4 units and gone by 40
    float gain = 0, side = 0;
    if (const auto found = others_.find(who); found != others_.end() && found->second.placed &&
                                             found->second.zone == zone_) {
        const float far = length(found->second.position - body_.position);
        gain = options_.choice[kVoiceReach] == 1 ? 1.0f : std::clamp((40 - far) / 36, 0.0f, 1.0f);
        gain *= gain;
        side = pan(found->second.position);
    }
    gain *= float(options_.slider[kVoiceVolume]) / 100;
    audio_.speaker_push(who, samples.data(), samples.size(), gain, side);
    if (const int beat = talk_.beat(who); beat && gain > 0.01f) speech_->voice(who, beat == Syllables::kNew);
}

void Game::forget_player(std::uint64_t who) {
    others_.erase(who);
    their_props_.erase(who);
    speech_->forget(who);
    talk_.forget(who);
    audio_.speaker_drop(who);
    muted_.erase(who);
    unmet_.erase(who);
    met_.erase(who);
}

// the list of who is blocked stays, so they can be unblocked
void Game::sweep_players() {
    std::set<std::uint64_t> here{0};
    for (const NetPlayer& p : session_.players()) here.insert(p.id), met_.insert(p.id);
    if (session_.host_id()) here.insert(session_.host_id());
    std::set<std::uint64_t> held_for;
    for (const auto& [id, r] : others_) held_for.insert(id);
    for (const std::uint64_t id : speech_->speakers()) held_for.insert(id);
    for (const std::uint64_t id : talk_.speakers()) held_for.insert(id);
    for (const std::uint64_t id : muted_) held_for.insert(id);
    for (const std::uint64_t id : met_) held_for.insert(id);
    for (const std::uint64_t id : held_for) {
        if (here.count(id)) {
            unmet_.erase(id);
        } else if (met_.count(id) || (unmet_[id] += kSweepEvery) >= kWaitFor) {
            forget_player(id);
        }
    }
    posed_.resize(std::min(posed_.size(), others_.size()));
    posed_.shrink_to_fit();
}

// joining or leaving: nothing of the last lobby is kept
void Game::forget_lobby() {
    voice_muted_ = saves_.voice_muted();
    others_.clear();
    their_props_.clear();
    sent_props_.clear();
    speech_->clear();
    talk_.close();
    talk_.clear();
    audio_.speakers_clear();
    muted_.clear();
    unmet_.clear(), met_.clear();
    posed_.clear();
    posed_.shrink_to_fit();
    sweep_wait_ = 0;
}

}  // namespace chicago
