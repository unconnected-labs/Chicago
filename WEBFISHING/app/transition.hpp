// Scenes/Singletons/SceneTransition: a circle closes to the dark blue
#pragma once
#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

#include "audio/audio.hpp"
#include "render/renderer.hpp"
#include "hud/ui.hpp"

namespace chicago {

class Transition {
public:
    Transition(Audio& audio, const std::string& game_dir)
        : audio_(audio),
          in_(audio.load(game_dir + "Sounds/guitar_in.ogg")),
          out_(audio.load(game_dir + "Sounds/guitar_out.ogg")) {}

    bool busy() const { return stage_ != Stage::Idle; }
    // _change_scene: false if one is already under way
    bool start(std::function<void()> action, float delay = 0.3f, bool intro = true, bool outro = true) {
        if (busy()) return false;
        action_ = std::move(action);
        delay_ = delay;
        outro_ = outro;
        time_ = 0;
        stage_ = intro ? Stage::Closing : Stage::Holding;
        circle_ = intro ? kOpen : 0;
        if (intro) audio_.play(in_, -8);
        return true;
    }
    void update(float dt) {
        if (stage_ == Stage::Idle) return;
        time_ += dt;
        if (stage_ == Stage::Closing) {
            circle_ = kOpen * std::max(0.0f, 1 - time_ / 0.5f);
            if (time_ >= 0.6f) stage_ = Stage::Holding, time_ = 0;
        } else if (stage_ == Stage::Holding) {
            if (time_ < delay_) return;
            const auto action = std::exchange(action_, nullptr);
            time_ = 0;
            stage_ = outro_ ? Stage::Opening : Stage::Idle;
            if (outro_) audio_.play(out_, -8);
            else circle_ = kOpen;
            if (action) action();
        } else {
            // loading may have taken a while: that is not part of the fade
            circle_ = kOpen * std::min(1.0f, time_ / 0.5f);
            if (time_ >= 0.6f) stage_ = Stage::Idle;
        }
    }
    void draw(std::vector<Quad>& out, float width, float height) const {
        if (stage_ == Stage::Idle || circle_ >= kOpen) return;
        out.push_back({Renderer::kWhite, 0, 0, width, height, kInk, 1.0f, circle_});
    }

private:
    static constexpr float kOpen = 1.05f;
    enum class Stage { Idle, Closing, Holding, Opening };
    Audio& audio_;
    std::function<void()> action_;
    Stage stage_ = Stage::Idle;
    float circle_ = kOpen, time_ = 0, delay_ = 0;
    bool outro_ = true;
    int in_, out_;
};

}  // namespace chicago
