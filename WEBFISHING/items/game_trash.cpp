// ours: the game's trash cans take what is in hand, once asked to
#include <algorithm>
#include <cmath>

#include "game/game_internal.hpp"

namespace chicago {
namespace {

// where trashcan.tscn stands in each zone (main_map.tscn's places for them)
struct Bin { const char* zone; Vec3 at; };
constexpr Bin kBins[]{{"main_zone", {24.787f, 3.25f, -13.043f}},
                      {"main_zone", {120.316f, -0.504f, -3.113f}},
                      {"main_zone", {55.949f, 3.251f, -63.054f}},
                      {"main_zone", {106.039f, 3.251f, -116.25f}},
                      {"main_zone", {-17.507f, 8.251f, -26.597f}},
                      {"tutorial_zone", {301.832f, 0.228f, -392.387f}},
                      {"hub_building_zone", {136.900f, -0.756f, -411.099f}},
                      {"aquarium_zone", {-145.109f, 3.333f, -407.860f}},
                      {"island_big_zone", {-46.373f, 5.166f, 1273.415f}},
                      {"island_big_zone", {15.255f, 5.166f, 1272.940f}}};

}  // namespace

bool Game::bin_here() const {
    for (const Bin& b : kBins)
        if (zone_ == b.zone && std::hypot(body_.position.x - b.at.x, body_.position.z - b.at.z) < 1.8f &&
            std::abs(body_.position.y - kFeet - b.at.y) < 1.8f)
            return true;
    return false;
}

void Game::use_bin() {
    if (!held_ref_) return notify("hold what you want to throw away");
    const std::string id = item_id(held_ref_);
    if (const Variant* locked = saves_.player().find("locked_refs"))
        for (const Variant& v : locked->items())
            if (v.as_int() == held_ref_) return notify("that one is a favorite, it stays");
    // without a rod there is no game left
    if (id.empty() || id == "empty_hand" || id.starts_with("fishing_rod")) return notify("you can't throw that away");
    trash_ref_ = held_ref_;
    keys_.clear();
    primary_ = secondary_ = false;
}

void Game::answer_bin(bool yes) {
    const std::int64_t ref = trash_ref_;
    trash_ref_ = 0;
    if (!yes || ref != held_ref_) return;
    const std::string id = item_id(ref);
    const auto found = saves_.game().items.find(id);
    remove_one(ref);
    sound(sfxRustle, 0);
    notify("threw away " + (found == saves_.game().items.end() ? id : found->second.name));
    saves_.quick_save();
}

Rect Game::bin_button(bool yes) const {
    return {width_ / 2 + (yes ? -170.0f : 10.0f), height_ / 2 + 8, 160, 56};
}

// while the question is up it has the keys and the mouse
bool Game::bin_event(const SDL_Event& event) {
    if (!bin_here() || held_ref_ != trash_ref_) {
        trash_ref_ = 0;
        return false;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        const int code = godot_scancode(SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false));
        if (event.key.key == SDLK_Y) answer_bin(true);
        else if (event.key.key == SDLK_N || event.key.key == SDLK_ESCAPE || is("interact", code)) answer_bin(false);
        return true;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        const float x = event.button.x / scale_, y = event.button.y / scale_;
        if (bin_button(true).contains(x, y)) answer_bin(true);
        else if (bin_button(false).contains(x, y)) answer_bin(false);
        return true;
    }
    return event.type == SDL_EVENT_MOUSE_BUTTON_UP || event.type == SDL_EVENT_MOUSE_WHEEL;
}

void Game::draw_bin(std::vector<Quad>& out) {
    if (!trash_ref_ || in_menu()) return;
    if (!bin_here() || held_ref_ != trash_ref_) {
        trash_ref_ = 0;
        return;
    }
    const std::string id = item_id(trash_ref_);
    const auto found = saves_.game().items.find(id);
    const std::string ask = "Throw away " + (found == saves_.game().items.end() ? id : found->second.name) + "?";
    const float wide = std::max(380.0f, font_->width(ask) + 48);
    out.push_back(box_quad({width_ / 2 - wide / 2, height_ / 2 - 70, wide, 150}, scale_, kBrown, 24));
    const auto centred = [&](const std::string& line, float x, float y, Color color) {
        font_->draw(out, line, std::round((x - font_->width(line) / 2) * scale_),
                    std::round((y - font_->height() / 2) * scale_), color);
    };
    centred(ask, width_ / 2, height_ / 2 - 36, kCream);
    for (const bool yes : {true, false}) {
        const Rect r = bin_button(yes);
        out.push_back(box_quad(r, scale_, kGreen, 16));
        centred(touch_ ? (yes ? "YES" : "NO") : (yes ? "YES (Y)" : "NO (N)"), r.x + r.w / 2, r.y + r.h / 2, kCream);
    }
}

}  // namespace chicago
