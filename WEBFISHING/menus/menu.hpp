// the title scren: Scenes/Menus/Main Menu/main_menu.tscn without its lobby and save-select panels
// (the latter is SaveMenu)
#pragma once
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "audio/audio.hpp"
#include "render/renderer.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"

namespace chicago {

class Menu {
public:
    Menu(Renderer& renderer, Audio& audio, const std::string& game_dir, TextureId world);

    void resize(float scale, float pixels_w, float pixels_h, bool alt_font);

    void update(float dt, float mouse_x, float mouse_y, bool mouse_down);
    void press(float mouse_x, float mouse_y);
    void release(float mouse_x, float mouse_y);
    bool quit_requested() const { return quit_; }
    // true once after the settings button was clicked
    bool take_settings_request() { const bool r = settings_; settings_ = false; return r; }
    bool take_create_request() { return std::exchange(create_, false); }
    bool take_join_request() { return std::exchange(join_, false); }
    bool take_save_request() { const bool r = save_; save_ = false; return r; }
    void draw(std::vector<Quad>& out);
    void set_world(TextureId world) { world_ = world; }
    void restart_music() { music_ = egg_ = false, time_ = 0; }
    void for_thumbs() { big_ = true; }  // taller, wider buttons, before resize()
    void freeze() { frozen_ = true; }  // captures: no bobbing, like the reference

private:
    static constexpr int kButtons = 4, kSave = 4, kNone = -1;

    Rect button_rect(int index) const;
    Rect save_rect() const;
    bool big_ = false;
    int hit(float x, float y) const;
    void label(std::vector<Quad>& out, const Font& font, const std::string& text, float x, float y, Color color);
    void tooltip(std::vector<Quad>& out);

    Renderer& renderer_;
    Audio& audio_;
    std::string game_;
    float scale_ = 0, width_ = 1920, height_ = 1080;
    bool alt_font_ = false, settings_ = false, save_ = false, create_ = false, join_ = false;
    std::unique_ptr<Font> button_font_, label_font_;
    TextureId world_, logo_, tree_, avatar_;
    std::array<float, kButtons> ratio_{1, 1, 1, 1};
    std::array<int, 3> sounds_{};
    int hovered_ = kNone, pressed_ = kNone;
    float time_ = 0, mouse_x_ = 0, mouse_y_ = 0;
    bool music_ = false, quit_ = false, frozen_ = false;
    bool egg_ = false, jammed_ = false;
    int logo_clicks_ = 0;
};

}  // namespace chicago
