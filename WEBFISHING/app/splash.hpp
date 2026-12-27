// timing of Scenes/Menus/Splash and the scene transition around it
#pragma once
#include <algorithm>
#include <array>

namespace chicago {

struct Card {
    float start;  // seconds into the "main" animaton
    float fade;   // fade in and fade out length
    float hold;   // fully visible length

    constexpr float end() const { return start + fade + hold + fade; }

    constexpr float alpha(float t) const {
        if (t <= start || t >= end()) return 0.0f;
        return std::min({(t - start) / fade, (end() - t) / fade, 1.0f});
    }
};

inline constexpr std::array<Card, 3> kCards{{
    {0.5f, 0.5f, 1.5f},  // lamedeveloper (splash1.png)
    {4.0f, 0.5f, 1.5f},  // made with Chicago
    {7.0f, 0.5f, 1.5f},  // the FMOD credit
}};

inline constexpr float kStartDelay = 0.2f;
inline constexpr int kLoadSteps = 21;  // the original preloads 21 particle materials, one per frame
inline constexpr float kSettleDelay = 0.5f;
inline constexpr float kAnimationLength = 9.6f;
inline constexpr float kSkipDelay = 1.0f;   // 60 physics ticks
inline constexpr float kCutLength = 1.0f;   // plain navy: 0.9 s before the scene change, 0.1 s after
inline constexpr float kRevealLength = 0.6f;

// circle size t seconds into the "Out" animation played backwards
constexpr float reveal_circle(float t) {
    const float position = std::clamp(kRevealLength - t, 0.0f, 0.5f);
    return 1.05f * (1.0f - position / 0.5f);
}

class Splash {
public:
    enum class Phase { Delay, Loading, Settle, Cards, Cut, Reveal, Done };

    // call once per frame
    void update(float dt) {
        total_ += dt;
        time_ += dt;
        switch (phase_) {
        case Phase::Delay: if (time_ >= kStartDelay) enter(Phase::Loading); break;
        case Phase::Loading:
            if (loaded_ < kLoadSteps) ++loaded_;
            else enter(Phase::Settle);
            break;
        case Phase::Settle: if (time_ >= kSettleDelay) enter(Phase::Cards); break;
        case Phase::Cards: if (time_ >= kAnimationLength) enter(Phase::Cut); break;
        case Phase::Cut: if (time_ >= kCutLength) enter(Phase::Reveal); break;
        case Phase::Reveal: if (time_ >= kRevealLength) enter(Phase::Done); break;
        case Phase::Done: break;
        }
    }

    void skip() {
        if (phase_ == Phase::Cards && total_ > kSkipDelay) enter(Phase::Cut);
    }

    Phase phase() const { return phase_; }
    float time() const { return time_; }    // within the current phase
    float total() const { return total_; }  // since the start
    float progress() const { return float(loaded_) / kLoadSteps; }
    bool bar_visible() const { return phase_ <= Phase::Settle; }
    float card_alpha(const Card& card) const { return phase_ == Phase::Cards ? card.alpha(time_) : 0.0f; }

    // size of the transition circle drawn over everything
    float circle() const {
        if (phase_ == Phase::Cut) return 0.0f;
        if (phase_ == Phase::Reveal) return reveal_circle(time_);
        return reveal_circle(total_);  // opening at start-up
    }

private:
    void enter(Phase next) {
        phase_ = next;
        time_ = 0.0f;
    }

    Phase phase_ = Phase::Delay;
    float time_ = 0.0f;
    float total_ = 0.0f;
    int loaded_ = 0;
};

}  // namespace chicago
