// positions and sizes are those of main_menu.tscn and save_select.tscn in the original's 1920x1080
// "2d, expand" units, checked against Godot 3.5.2
#include "menus/save_menu.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {

enum Sound { kSwish, kDown, kUp };
constexpr float kSlotGap = 12;

}  // namespace

SaveMenu::SaveMenu(Renderer& renderer, Audio& audio, const std::string& game, Saves& saves)
    : renderer_(renderer), audio_(audio), game_(game), saves_(saves),
      paw_(renderer.load_png(game + "Assets/Textures/CosmeticIcons/cosmetic_icons4.png")),
      can_(renderer.load_png(game + "Assets/Textures/UI/garbage_can.png")),
      arrow_(renderer.load_png(game + "Assets/Textures/UI/save_arrow.png")),
      saving_icon_(renderer.load_png(game + "Assets/Textures/UI/autosaving.png")) {
    sounds_ = {audio.load(game + "Sounds/ui_swish.ogg"), audio.load(game + "Sounds/button_down.ogg"),
               audio.load(game + "Sounds/button_up.ogg")};
}

void SaveMenu::resize(float scale, float pixels_w, float pixels_h, bool alt_font) {
    if (!font_ || scale != scale_ || alt_font != alt_font_) {
        font_.reset();
        font_ = std::make_unique<Font>(
            renderer_, game_ + (alt_font ? "Assets/Themes/unifont-16.0.01.otf" : "Assets/Themes/accid___.ttf"), 28,
            alt_font ? -2 : 2, scale);
        alt_font_ = alt_font;
    }
    scale_ = scale;
    width_ = pixels_w / scale;
    height_ = pixels_h / scale;
}

// _open and _refresh: four new slots
void SaveMenu::open() {
    open_ = true;
    clicks_ = {};
    hovered_ = pressed_ = kNone;
    for (int i = 0; i < kSlots; ++i) {
        SlotCard& card = cards_[i] = {};
        const std::optional<Variant> data = saves_.quick_open(i);
        if (!data) continue;
        card.used = true;
        card.selected = saves_.current_slot() == i;
        if (const Variant* fish = data->find("fish_caught")) card.fish = int(fish->as_int());
        const Variant* worn = data->find("cosmetics_equipped");
        const Variant* color = worn ? worn->find("primary_color") : nullptr;
        if (!color) continue;
        const auto found = saves_.game().cosmetics.find(color->as_string());
        if (found != saves_.game().cosmetics.end()) card.fur = found->second.main_color;
    }
}

void SaveMenu::show_cards(const std::array<SlotCard, kSlots>& cards, int counting_slot, int clicks) {
    open_ = true;
    cards_ = cards;
    clicks_ = {};
    if (counting_slot >= 0 && counting_slot < kSlots) clicks_[counting_slot] = clicks;
    hovered_ = pressed_ = kNone;
}

Rect SaveMenu::panel() const { return {0.3f * width_, 0.3f * height_, 0.4f * width_, 0.4f * height_}; }

// the VBoxContainer's four children
Rect SaveMenu::slot_rect(int slot) const {
    const Rect p = panel();
    const float h = (p.h - 68 - kSlotGap * (kSlots - 1)) / kSlots;
    return {p.x + 16, p.y + 52 + slot * (h + kSlotGap), p.w - 32, h};
}

Rect SaveMenu::button_rect(int button) const {
    if (button == kClose) {
        const float x = 0.689062f * width_, y = 0.287037f * height_;
        return {x, y, 0.708917f * width_ + 3.88f - x, 0.319926f * height_ + 6.48f - y};
    }
    const Rect s = slot_rect(button % kSlots);
    if (button < kSlots) return {s.x, s.y, s.w * 0.85f, s.h};
    return {s.x + s.w * 0.86f, s.y, s.w * 0.14f, s.h};
}

int SaveMenu::hit(float x, float y) const {
    for (int i = kClose; i >= 0; --i)  // the close button is on top
        if (button_rect(i).contains(x, y)) return i;
    return kNone;
}

void SaveMenu::update(float dt, float mouse_x, float mouse_y, bool mouse_down) {
    time_ += dt;
    for (float& left : saving_) left -= dt;
    std::erase_if(saving_, [](float left) { return left <= 0; });
    if (!open_) return;
    mouse_x_ = mouse_x / scale_;
    mouse_y_ = mouse_y / scale_;
    if (!mouse_down) pressed_ = kNone;
    const int now = hit(mouse_x_, mouse_y_);
    if (now == hovered_) return;
    hovered_ = now;
    if (now != kNone) audio_.play(sounds_[kSwish], -8);
}

void SaveMenu::press(float x, float y) {
    if (!open_) return;
    pressed_ = hit(x / scale_, y / scale_);
    if (pressed_ != kNone) audio_.play(sounds_[kDown], -8);
}

void SaveMenu::release(float x, float y) {
    if (!open_) return;
    const int was = pressed_;
    pressed_ = kNone;
    if (was == kNone) return;
    audio_.play(sounds_[kUp], -8);
    if (hit(x / scale_, y / scale_) == was) activate(was);
}

void SaveMenu::activate(int button) {
    if (button == kClose) {
        if (saves_.current_slot() == -1) saves_.load_slot(0);
    } else if (button < kSlots) {
        if (saves_.quick_save()) saving_.push_back(4.0f);  // 240 physics frames
        saves_.load_slot(button);
    } else {
        if (++clicks_[button - kSlots] < 10) return;
        saves_.reset_slot(button - kSlots);
    }
    open_ = false;
}

void SaveMenu::locate(Part part, int index, float& x, float& y) const {
    const Rect r = button_rect(part == Part::Close ? kClose : part == Part::Reset ? kSlots + index : index);
    x = (r.x + r.w / 2) * scale_;
    y = (r.y + r.h / 2) * scale_;
}

void SaveMenu::text(std::vector<Quad>& out, const std::string& s, float x, float y, Color color) const {
    // Godot's glyphs land on the nearest pixel
    font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), color);
}

void SaveMenu::draw(std::vector<Quad>& out) {
    if (!open_) return;
    out.push_back(box_quad({0, 0, width_, height_}, scale_, rgb(kInk.r, kInk.g, kInk.b, 0.431373f)));
    const Rect p = panel();
    out.push_back(box_quad(p, scale_, kCream, 32));
    const std::string title = "Choose a Save Profile";
    text(out, title, p.x + std::floor((p.w - std::floor(font_->width(title))) / 2) + 1, p.y + 9, kGreen);

    // the theme's green button
    auto button = [&](int me) {
        const Rect r = button_rect(me);
        const bool lit = hovered_ == me && pressed_ != me;
        out.push_back(box_quad(r.grown(lit ? 3 : 2, lit ? 1 : 0), scale_, lit ? kOlive : kGreen, 12));
        return r;
    };
    // TextureRect, "keep aspect centered", of a square texture
    auto square = [&](TextureId texture, Rect area, Color tint) {
        const float side = std::min(area.w, area.h);
        Quad q = box_quad(texture, {area.x + (area.w - side) / 2, area.y + (area.h - side) / 2, side, side}, scale_);
        q.tint = tint;
        out.push_back(q);
    };
    const float pulse = 0.5f + std::sin(time_ * 10) * 0.25f;

    for (int i = 0; i < kSlots; ++i) {
        const Rect slot = slot_rect(i), main = button(i);
        const SlotCard& card = cards_[i];
        // HBoxContainer: label, separator and, on a used slot, the icon
        const Rect row{main.x + 0.01f * main.w + 2, main.y + 0.01f * main.h + 2, 0.98f * main.w - 4,
                       0.98f * main.h - 4};
        const std::string name = "Save Slot " + std::to_string(i + 1) + (card.selected ? " (SELECTED)" : "");
        const std::string second = card.used ? std::to_string(card.fish) + " Fish Caught" : "Empty Save";
        const float line = std::floor(font_->height()) + 3, block = line + font_->height();
        const float top = row.y + std::floor((std::floor(row.h) - block) / 2);
        text(out, name, row.x, top, kCream);
        text(out, second, row.x, top + line, kCream);
        if (card.used) {
            const float icon_w = std::round((std::floor(row.w) - 8) * 0.23f / 2.23f);
            square(paw_, {row.x + std::floor(row.w) - icon_w, row.y, icon_w, std::floor(row.h)}, card.fur);
            if (card.selected)
                square(arrow_, {slot.x - 70, slot.y, 38, slot.h}, rgb(1, 1, 1, pulse));
        }

        const Rect reset = button(kSlots + i);
        if (clicks_[i] == 0) {
            square(can_, {reset.x + std::floor((reset.w - reset.h) / 2), reset.y, reset.h, reset.h}, {});
        } else {
            const std::string warning = "Clear in " + std::to_string(10 - clicks_[i]);
            text(out, warning, reset.x + std::floor((reset.w - font_->width(warning)) / 2) + 1,
                 reset.y + std::floor((reset.h - font_->height()) / 2), kCream);
        }
    }

    const Rect close = button(kClose);
    text(out, "x", close.x + (close.w - font_->width("x")) / 2, close.y + (close.h - font_->height()) / 2 - 1, kCream);

    if (hovered_ >= 0 && hovered_ < kSlots)
        draw_tooltip(out, *font_, "Load Save", "Loads the selected save file.", mouse_x_, mouse_y_, width_,
                     height_, scale_);
    else if (hovered_ >= kSlots && hovered_ < kClose)
        draw_tooltip(out, *font_, "Reset Save", "Permanantly resets the selected save file's data.", mouse_x_,
                     mouse_y_, width_, height_, scale_);
}

void SaveMenu::draw_saving_icon(std::vector<Quad>& out) {
    for (std::size_t i = 0; i < saving_.size(); ++i) {
        Quad q = box_quad(saving_icon_, {std::floor(0.003f * width_), std::floor(0.005f * height_), 64, 64}, scale_);
        q.tint = rgb(1, 1, 1, 0.5f + std::sin(time_ * 10) * 0.25f);
        out.push_back(q);
    }
}

}  // namespace chicago
