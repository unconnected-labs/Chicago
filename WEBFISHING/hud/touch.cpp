#include "hud/touch.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {

constexpr float kReach = 130;  // the stick's travel
constexpr float kSlop = 22;            // further than this is looking about
constexpr std::uint64_t kHoldMs = 260;  // stiller than that for this long is holding

}  // namespace

void draw_mic(std::vector<Quad>& out, float scale, float x, float y, float size, bool muted) {
    const Color ink = muted ? Color{0.93f, 0.2f, 0.18f, 1} : Color{1, 1, 1, 1};
    const float u = size / 20;
    const auto box = [&](float left, float top, float w, float h, float round) {
        out.push_back(box_quad({x + left * u, y + top * u, w * u, h * u}, scale, ink, round * u));
    };
    box(-4, -10, 8, 13, 4);                              // the capsule
    box(-7, -2, 2, 6, 1), box(5, -2, 2, 6, 1);           // the yoke
    box(-6, 4, 12, 2, 1);
    box(-1, 5, 2, 4, 0);                                 // stem and foot
    box(-5, 8, 10, 2, 1);
    if (muted)
        for (float t = -9; t <= 9; t += 1) box(t - 1.2f, t - 1.2f, 2.4f, 2.4f, 1);
}

TouchPad::TouchPad(Renderer& renderer, std::string game_dir) : renderer_(renderer), game_(std::move(game_dir)) {}

void TouchPad::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 40, 2, scale);
}

float TouchPad::radius(Button b) { return b == kJump ? 125 : b == kSprint ? 95 : b == kGyro ? 62 : 75; }

void TouchPad::centre(Button b, float width, float height, float& x, float& y) {
    switch (b) {
    case kJump: x = width - 210, y = height - 260; return;
    case kSprint: x = width - 450, y = height - 150; return;
    case kSneak: x = width - 420, y = height - 390; return;
    case kMic: x = width - 380, y = height - 590; return;
    case kGyro: x = width - 165, y = height - 670; return;
    default: x = width - 170, y = height - 490; return;  // meow
    }
}

bool TouchPad::shown(Button b) const {
    if (b == kMic) return mic_;  // fishing too
    if (b == kGyro) return walking_ && gyro_ && !flying_;
    return walking_ && (b != kSneak || !flying_);
}

bool TouchPad::held(Button b) const {
    for (const auto& [id, f] : fingers_)
        if (f.button == b) return true;
    return false;
}

void TouchPad::show(bool walking, bool flying) {
    if (walking_ && !walking)  // a menu has come up: let go of everything
        for (auto& [id, f] : fingers_)
            if (f.button != kMic) f.button = -3;
    walking_ = walking, flying_ = flying;
}

TouchPad::Result TouchPad::down(long long finger, float x, float y, float width, float height, bool taken) {
    Result out;
    for (int i = 0; i < kButtons; ++i) {
        const Button b = Button(i);
        float cx = 0, cy = 0;
        centre(b, width, height, cx, cy);
        if (!shown(b) || std::hypot(x - cx, y - cy) > radius(b) * 1.15f) continue;
        fingers_[finger] = {i, x, y};
        out.pressed = i, out.used = true;
        return out;
    }
    if (!walking_ || taken) return out;
    bool stick_held = false;
    for (const auto& [id, f] : fingers_) stick_held = stick_held || f.button == -2;
    const bool left = x < width * 0.4f && y > height * 0.25f;
    Finger f{left && !stick_held ? -2 : -1, x, y, x, y, SDL_GetTicks()};
    // two fingers on the glass are a pinch: neither is a tap
    for (auto& [id, o] : fingers_)
        if (f.button == -1 && o.button == -1 && o.what != Finger::kActing) f.what = o.what = Finger::kLooking;
    fingers_[finger] = f;
    if (left && !stick_held) from_x_ = to_x_ = x, from_y_ = to_y_ = y;
    out.used = true;
    return out;
}

TouchPad::Result TouchPad::move(long long finger, float x, float y) {
    Result out;
    const auto found = fingers_.find(finger);
    if (found == fingers_.end()) return out;
    Finger& f = found->second;
    out.used = true;
    if (f.button == -2) to_x_ = x, to_y_ = y;
    // only a finger on the bare glass turns the camera: never one on a button
    if (f.button == -1 && f.what == Finger::kPending && std::hypot(x - f.from_x, y - f.from_y) > kSlop) {
        f.what = Finger::kLooking;
        f.x = x, f.y = y;  // from here, so the view does not jump
    }
    if (f.button == -1 && f.what == Finger::kLooking) {
        const Finger* other = nullptr;
        for (const auto& [id, o] : fingers_)
            if (id != finger && o.button == -1 && o.what != Finger::kActing) other = &o;
        if (other)
            out.zoom = std::hypot(x - other->x, y - other->y) - std::hypot(f.x - other->x, f.y - other->y);
        else
            out.look_x = x - f.x, out.look_y = y - f.y;
    }
    f.x = x, f.y = y;
    return out;
}

bool TouchPad::hold() {
    for (auto& [id, f] : fingers_) {
        if (f.button != -1 || f.what != Finger::kPending || SDL_GetTicks() - f.since < kHoldMs) continue;
        f.what = Finger::kActing;
        return true;
    }
    return false;
}

TouchPad::Result TouchPad::up(long long finger) {
    Result out;
    const auto found = fingers_.find(finger);
    if (found == fingers_.end()) return out;
    out.used = true;
    const Finger& f = found->second;
    out.released = f.button >= 0 ? f.button : -1;
    out.let_go = f.button == -1 && f.what == Finger::kActing;
    out.tap = f.button == -1 && f.what == Finger::kPending;
    fingers_.erase(found);
    return out;
}

void TouchPad::clear() { fingers_.clear(), sneaking_ = running_ = false; }

void TouchPad::stick(float& x, float& y) const {
    x = y = 0;
    for (const auto& [id, f] : fingers_) {
        if (f.button != -2) continue;
        x = (to_x_ - from_x_) / kReach, y = (to_y_ - from_y_) / kReach;
        const float far = std::hypot(x, y);
        if (far < 0.2f) x = y = 0;
        else if (far > 1) x /= far, y /= far;
    }
}

void TouchPad::draw(std::vector<Quad>& out, float width, float height) {
    if (!font_) return;
    auto disc = [&](float x, float y, float r, Color c) {
        out.push_back(box_quad({x - r, y - r, 2 * r, 2 * r}, scale_, c, r));
    };
    auto faded = [](Color c, float a) { return Color{c.r, c.g, c.b, a}; };
    bool held[kButtons]{};
    bool stick_held = false;
    for (const auto& [id, f] : fingers_) {
        if (f.button >= 0) held[f.button] = true;
        stick_held = stick_held || f.button == -2;
    }
    if (walking_ && !no_stick_) {
        const float x = stick_held ? from_x_ : 280, y = stick_held ? from_y_ : height - 280;
        float kx = 0, ky = 0;
        stick(kx, ky);
        disc(x, y, kReach + 28, faded(kCream, 0.4f));
        disc(x, y, kReach + 16, faded(running() ? kOlive : kTan, 0.45f));
        disc(x + kx * kReach, y + ky * kReach, 72, faded(kCream, 0.9f));
        disc(x + kx * kReach, y + ky * kReach, 60, faded(kGreen, 0.95f));
    }
    // the game's own little cats say what each does
    constexpr const char* kIcons[kButtons]{"effect_icons9", "effect_icons1", "effect_icons9", "ui_buttons10", "", ""};
    for (int i = 0; i < kButtons; ++i) {
        const Button b = Button(i);
        if (!shown(b)) continue;
        float x = 0, y = 0;
        centre(b, width, height, x, y);
        const bool lit = held[i] || (b == kSneak && sneaking_) || (b == kSprint && running_ && !flying_);
        if (b == kMic) {  // the mouse ones look, thumb sized: grows when held
            const float r = radius(b) * (held[i] ? 1.14f : 1.0f);
            disc(x, y, r, kCream);
            disc(x, y, r * 0.82f, held[i] ? kOlive : kGreen);
            draw_mic(out, scale_, x, y, radius(b) * (held[i] ? 1.3f : 1.15f), muted_);
            continue;
        }
        const float r = radius(b) * (held[i] ? 0.94f : 1.0f);
        disc(x, y, r, faded(kCream, 0.9f));
        // the bark's cat is drawn dark, for a light ground
        disc(x, y, r - 10, faded(b == kMeow ? (lit ? kCream : kTan) : lit ? kOlive : kGreen, 0.92f));
        if (b == kGyro || (flying_ && (b == kJump || b == kSprint))) {
            const std::string name = b == kGyro ? hips_ ? "HIPS" : "NECK" : b == kJump ? "UP" : "DOWN";
            font_->draw(out, name, std::round((x - font_->width(name) / 2) * scale_),
                        std::round((y - font_->height() / 2) * scale_), kCream);
            continue;
        }
        auto found = icons_.find(kIcons[i]);
        if (found == icons_.end())
            found = icons_.emplace(kIcons[i], renderer_.load_png(game_ + "Assets/Textures/UI/" + kIcons[i] + ".png")).first;
        const float side = r * (b == kMeow ? 1.6f : 1.25f);
        out.push_back(box_quad(found->second, {x - side / 2, y - side / 2, side, side}, scale_));
        if (b != kSneak) continue;
        // sneaking is getting low: the boost icon's arrow, turned over
        auto arrow = icons_.find("effect_icons10");
        if (arrow == icons_.end())
            arrow = icons_.emplace("effect_icons10", renderer_.load_png(game_ + "Assets/Textures/UI/effect_icons10.png")).first;
        const float px = side / 64;
        Quad down = box_quad(arrow->second, {x - side / 2 + 7 * px, y - side / 2 + 6 * px, 14 * px, 13 * px}, scale_);
        down.u0 = 7.0f / 64, down.u = 21.0f / 64, down.v0 = 19.0f / 64, down.v1 = 6.0f / 64;
        out.push_back(down);
    }
}

}  // namespace chicago
