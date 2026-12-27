// Scenes/Menus/Loading Menu: "creating world..." and a tip that changes
#pragma once
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "render/renderer.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"

namespace chicago {

class Loading {
public:
    Loading(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {}
    bool shown() const { return shown_; }
    void show(const std::string& label);
    void label(const std::string& text) { label_ = text; }
    void hide() { shown_ = false; }
    float time() const { return time_; }  // since it was shown
    void update(float dt);
    // `cancel` adds the buton that gives up joining
    void draw(std::vector<Quad>& out, float scale, float width, float height, bool cancel, float mouse_x,
              float mouse_y, bool held);
    bool cancel_at(float x, float y) const { return cancel_.contains(x, y); }  // window pixels

private:
    void new_tip();
    Renderer& renderer_;
    std::string game_, label_, tip_;
    std::unique_ptr<Font> font_;
    float scale_ = 0, time_ = 0, tip_time_ = 0;
    bool shown_ = false, changed_ = false;
    std::vector<std::size_t> used_;
    std::mt19937 random_{std::random_device{}()};
    Rect cancel_{0, 0, 0, 0};
};

}  // namespace chicago
