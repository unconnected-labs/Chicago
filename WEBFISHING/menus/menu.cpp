#include <random>
#include <filesystem>
#include "menus/menu.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {

constexpr float kSeparation = 8, kBorderNormal = 4;

struct Text { const char* label; const char* header; const char* body; };
constexpr std::array<Text, 5> kTexts{{
    {"Create Game", "Create Game", "Create your own lobby!"},
    {"Join Game", "Join Game", "Join someone else's lobby!"},
    {"Settings", "Settings", "Tweak stuff to your liking!"},
    {"Quit", "Quit", "it's fine. yeah, no- you can leave. i dont care. go on then. go."},
    {"", "Change Save", "Change & manage your loaded save files."},
}};
enum Sound { kSwish, kDown, kUp };

}  // namespace

Menu::Menu(Renderer& renderer, Audio& audio, const std::string& game, TextureId world)
    : renderer_(renderer), audio_(audio), game_(game), world_(world),
      logo_(renderer.load_png(game + "Assets/Textures/UI/logo2.png")),
      tree_(renderer.load_png(game + "Assets/Textures/UI/lamdev.png")),
      avatar_(renderer.load_png(game + "Assets/Textures/UI/player_options5.png")) {
    sounds_ = {audio.load(game + "Sounds/ui_swish.ogg"), audio.load(game + "Sounds/button_down.ogg"),
               audio.load(game + "Sounds/button_up.ogg")};
}

void Menu::resize(float scale, float pixels_w, float pixels_h, bool alt_font) {
    const std::string themes = game_ + "Assets/Themes/";
    if (!button_font_ || scale != scale_)
        button_font_ = std::make_unique<Font>(renderer_, themes + "accid___.ttf", big_ ? 40 : 34, 0, scale);
    // the theme's default font, which "Alternate Font" swaps
    if (!label_font_ || scale != scale_ || alt_font != alt_font_) {
        label_font_.reset();
        label_font_ = std::make_unique<Font>(renderer_, themes + (alt_font ? "unifont-16.0.01.otf" : "accid___.ttf"),
                                             28, alt_font ? -2 : 2, scale);
    }
    alt_font_ = alt_font;
    scale_ = scale;
    width_ = pixels_w / scale;
    height_ = pixels_h / scale;
}

// VBoxContainer, anchors 0.4..0.6 x 0.61..0.825, alignment end
Rect Menu::button_rect(int index) const {
    const float x = (big_ ? 0.375f : 0.4f) * width_, w = (big_ ? 0.25f : 0.2f) * width_;
    const float top = (big_ ? 0.56f : 0.61f) * height_, h = (big_ ? 0.34f : 0.215f) * height_;
    const float minimum = button_font_->height() + kBorderNormal;
    std::array<float, kButtons> heights{};
    std::array<bool, kButtons> fixed{};
    float space = h - kSeparation * (kButtons - 1);
    for (bool again = true; again;) {
        again = false;
        float total = 0, available = space;
        for (int i = 0; i < kButtons; ++i)
            if (fixed[i]) available -= minimum;
            else total += ratio_[i];
        for (int i = 0; i < kButtons && !again; ++i) {
            if (fixed[i]) { heights[i] = minimum; continue; }
            heights[i] = available * ratio_[i] / total;
            if (heights[i] < minimum) { fixed[i] = true; again = true; }
        }
    }
    float used = kSeparation * (kButtons - 1);
    for (float each : heights) used += each;
    float y = top + h - used;
    for (int i = 0; i < index; ++i) y += heights[i] + kSeparation;
    return {x, y, w, heights[index]};
}

int Menu::hit(float x, float y) const {
    for (int i = 0; i < kButtons; ++i)
        if (button_rect(i).contains(x, y)) return i;
    return save_rect().contains(x, y) ? kSave : kNone;
}

Rect Menu::save_rect() const {
    const Rect r{0.95f * width_, 0.0222222f * height_, 0.039f * width_ - 2.88f, 0.066f * height_ + 0.72f};
    return big_ ? Rect{r.x - 0.5f * r.w, r.y, 1.5f * r.w, 1.5f * r.h} : r;
}

void Menu::update(float dt, float mouse_x, float mouse_y, bool mouse_down) {
    time_ += dt;
    mouse_x_ = mouse_x / scale_;
    mouse_y_ = mouse_y / scale_;
    if (!mouse_down) pressed_ = kNone;
    const int now = hit(mouse_x_, mouse_y_);
    if (now != hovered_) {
        hovered_ = now;
        // only the four main buttons carry ui_generic_button.gd
        if (now != kNone && now != kSave) audio_.play(sounds_[kSwish], -8);
    }
    // lerp(ratio, target, 0.1) per 60 hz frame
    const float blend = 1 - std::pow(0.9f, dt * 60);
    for (int i = 0; i < kButtons; ++i) ratio_[i] += ((hovered_ == i ? 1.0f : 0.5f) - ratio_[i]) * blend;
    if (egg_ && !audio_.song_playing()) egg_ = false, restart_music();  // the title's again
    if (!music_ && time_ >= 2.0f) {
        music_ = true;
        // once in a long while, the game jam build's title music instead
        const std::string jam = game_ + "engine/assets/music/gamejam.mp3";
        if (!jammed_ && std::random_device{}() % 12 == 0 && std::filesystem::exists(jam)) {
            jammed_ = egg_ = true;  // once, the usual one follows it
            audio_.play_song(jam, -14);
        } else {
            audio_.play_music(-2);
        }
    }
}

void Menu::press(float x, float y) {
    pressed_ = hit(x / scale_, y / scale_);
    // Chicago's easter egg: the logo clicked five times plays engine/assets/music/title_egg.ogg, if
    // there is one
    const Rect logo{0.25f * width_, 0.1f * height_, 0.5f * width_, 0.341f * height_};
    const std::string egg = game_ + "engine/assets/music/title_egg.ogg";
    if (logo.contains(x / scale_, y / scale_) && ++logo_clicks_ >= 5 && std::filesystem::exists(egg)) {
        logo_clicks_ = 0, egg_ = true;
        audio_.stop_music();
        audio_.play_song(egg, -8);
    }
    if (pressed_ != kNone && pressed_ != kSave) audio_.play(sounds_[kDown], -8);
}

void Menu::release(float x, float y) {
    const int over = hit(x / scale_, y / scale_);
    if (pressed_ != kNone && pressed_ != kSave) audio_.play(sounds_[kUp], -8);
    if (pressed_ == 0 && over == 0) create_ = true;
    if (pressed_ == 1 && over == 1) join_ = true;
    if (pressed_ == 2 && over == 2) settings_ = true;
    if (pressed_ == 3 && over == 3) quit_ = true;
    if (pressed_ == kSave && over == kSave) save_ = true;
    pressed_ = kNone;
}

void Menu::label(std::vector<Quad>& out, const Font& font, const std::string& text, float x, float y, Color color) {
    font.draw(out, text, x * scale_, y * scale_, color);
}

void Menu::draw(std::vector<Quad>& out) {
    Quad world{world_, 0, 0, width_ * scale_, height_ * scale_};
    out.push_back(world);

    Quad glow{Renderer::kWhite, 0, 0, width_ * scale_, height_ * scale_};
    glow.tint = rgb(1, 1, 1, 0.164706f);
    glow.gradient = true;
    out.push_back(glow);

    // Logo: "keep aspect centered", bobbing by 8 units
    const float bob = frozen_ ? 0.0f : std::sin(time_) * 8;
    const Rect area{0.25f * width_, 0.1f * height_ + bob, 0.5f * width_, 0.341f * height_};
    const float fit = std::min(area.w / 480, area.h / 260);
    const Quad logo = box_quad(logo_, {area.x + (area.w - 480 * fit) / 2, area.y + (area.h - 260 * fit) / 2,
                                       480 * fit, 260 * fit}, scale_);
    out.push_back(logo);

    for (int i = 0; i < kButtons; ++i) {
        const Rect r = button_rect(i);
        const bool hover = hovered_ == i, down = pressed_ == i && hover;
        float expand_x = 2, expand_y = 0;
        Color fill = kCream, border = kBrown, font = kBrown;
        float top = 0, bottom = kBorderNormal;
        if (down) {
            fill = kBrown, border = kDarkBrown, font = kCream, top = 4, bottom = 0;
        } else if (hover) {
            fill = kTan, font = kCream, bottom = 6, expand_x = 3, expand_y = 1;
        }
        Quad box = box_quad(Renderer::kWhite, r.grown(expand_x, expand_y), scale_);
        box.tint = fill;
        box.radius = 20 * scale_;
        box.border = border;
        box.border_top = top * scale_;
        box.border_bottom = bottom * scale_;
        out.push_back(box);
        // button centres its text in the space left by the normal style
        const float w = button_font_->width(kTexts[i].label);
        label(out, *button_font_, kTexts[i].label, r.x + (r.w - w) / 2,
              r.y + (r.h - kBorderNormal - button_font_->height()) / 2, font);
    }

    // change-save buton: the theme's green button with its icon
    const Rect save = save_rect();
    const bool over_save = hovered_ == kSave, down_save = over_save && pressed_ == kSave;
    const float grow = over_save && !down_save ? 3 : 2, tall = over_save && !down_save ? 1 : 0;
    Quad box = box_quad(Renderer::kWhite, save.grown(grow, tall), scale_);
    box.tint = over_save && !down_save ? kOlive : kGreen;
    box.radius = 12 * scale_;
    out.push_back(box);
    const float icon_w = std::min(save.w - 8, (save.h - 8) * 36 / 20), icon_h = icon_w * 20 / 36;
    out.push_back(box_quad(avatar_, {save.x + (save.w - icon_w) / 2, save.y + (save.h - icon_h) / 2, icon_w, icon_h},
                           scale_));

    // "lamedeveloper v1.12" and the tree, bottom right
    out.push_back(box_quad(tree_, {width_ - 16 - 42, height_ - 16 - 42, 42, 42}, scale_));
    const std::string version = "lamedeveloper v1.12";
    label(out, *label_font_, version, width_ - 16 - 42 - 4 - label_font_->width(version),
          height_ - 16 - 42 + (42 - label_font_->height()) / 2, kCream);

    tooltip(out);
}

void Menu::tooltip(std::vector<Quad>& out) {
    if (hovered_ == kNone) return;
    const Text& text = kTexts[hovered_];
    draw_tooltip(out, *label_font_, text.header, text.body, mouse_x_, mouse_y_, width_, height_, scale_);
}

}  // namespace chicago
