// what the touch pad's stick and buttons do
#include "game/game_internal.hpp"

namespace chicago {

bool Game::walking_controls() const {
    return !paused_ && !in_menu() && !typing_ && !wheel_ && !prop_menu_ && !labeler_->is_open() && !shop_->is_open() &&
           !bait_->is_open();
}

bool Game::pad_walking() const {
    // reeling and scratching are all pointing and clicking
    return active_ && walking_controls() && state_ != State::Reeling && !ticket_->is_open();
}

void Game::pad_look(float yaw, float pitch) {
    if (doors_.busy()) return;
    if (!eyes_on_line()) camera_yaw_ -= yaw;
    camera_pitch_ = std::clamp(camera_pitch_ - pitch, -80 * kPi / 180, 80 * kPi / 180);
    // moving the camera by the stick brings the head back to the middle
    if (yaw != 0 || pitch != 0) neck_ = neck_ * 0.85f, hips_ = hips_ * 0.85f;
}

// about as far as each goes
static Vec3 bent(Vec3 from, Vec3 by, Vec3 most) {
    return {std::clamp(from.x + by.x, -most.x, most.x), std::clamp(from.y + by.y, -most.y, most.y),
            std::clamp(from.z + by.z, -most.z, most.z)};
}

void Game::pad_gyro(Vec3 by) {
    if (doors_.busy()) return;
    if (gyro_hips_) hips_ = bent(hips_, by, {0.6f, 0.8f, 0.7f});
    else neck_ = bent(neck_, by, {0.8f, 1.2f, 0.5f});
}

void Game::gyro_swap() {
    gyro_hips_ = !gyro_hips_;
    pad_pose_rest();  // the one you leave goes back
}

void Game::pad_hotbar(int way) {
    const Variant* hotbar = saves_.player().find("hotbar");
    if (!hotbar) return;
    std::int64_t at_slot[5]{};
    for (const auto& [key, value] : hotbar->pairs())
        if (key.as_int() >= 0 && key.as_int() < 5) at_slot[key.as_int()] = value.as_int();
    const std::int64_t now = equip_timer_ > 0 ? next_ref_ : held_ref_;
    int from = way > 0 ? -1 : 5;
    for (int i = 0; i < 5; ++i)
        if (at_slot[i] != 0 && at_slot[i] == now) from = i;
    for (int step = 1; step <= 5; ++step) {
        const int slot = ((from + way * step) % 5 + 5) % 5;
        if (at_slot[slot] != 0 && at_slot[slot] != now) return hold_slot(slot);
    }
}

bool Game::sprinting() const { return held("move_sprint") || pad_run_ || (touch_ && touch_->running()); }

// 0 meows, 1 hisses, 2 purrs: by the keys held, or by what is switched on
int Game::voice_kind() const {
    if (touch_ && touch_->sneaking()) return 2;
    if (touch_ && touch_->running()) return 1;
    return held("move_sneak") ? 1 : held("move_walk") || pad_purr_ ? 2 : 0;
}

void Game::toggle_freecam() {
    freecam_ = !freecam_;
    anchor_ = body_.position;
    notify(freecam_ ? "entering freecam mode" : "exiting freecam mode");
}

void Game::click_at(float x, float y, std::uint8_t button) {
    mouse_x_ = x * scale_, mouse_y_ = y * scale_;
    SDL_Event e{};
    e.button.button = button;
    e.button.x = mouse_x_, e.button.y = mouse_y_;
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event(e);
}

bool Game::tapped_target(float x, float y) const {
    if (prompt().empty()) return false;
    auto on = [&](Vec3 at) {
        float px = 0, py = 0;
        if (!project(at, px, py)) return false;
        // about two paces of the world around it, and never too small to hit
        const float depth = -dot(at - eye_, back_);
        const float reach = std::max(height_ / 2 / std::tan(fov_ * kPi / 360) * 1.6f / std::max(depth, 0.5f), 200.0f);
        return std::hypot(x - px, y - py) < reach;
    };
    if (const Exit* e = exit_here()) return on((e->box.lo + e->box.hi) * 0.5f);
    if (const Placed* raft = island_here()) return on(raft->at);
    if (const Spot* treasure = treasure_here()) return on(treasure->at);
    for (const Vec3 p : level_.tank_points)
        if (length(p - body_.position) < 3 && on(p)) return true;
    if (const Level::Npc* n = npc_here()) return on(n->at + Vec3{0, 0.6f, 0});
    return false;
}

bool Game::holdable(float x, float y) {
    if (paused_) return false;
    if (shop_->is_open()) return true;  // tapped, or dragged to scroll
    if (typing_ && !hud_->chat_text_at(x, y).empty()) return true;
    if (backpack_->is_open()) return backpack_->item_at(window_x(x), y, saves_.player(), saves_.game(), window_width(), height_);
    return walking_controls() && !hidden_ && hud_->slot_at(x, y, width_, height_) >= 0;
}

void Game::touch_frame() {
    if (!touch_) return;
    touch_->show(walking_controls(), freecam_);
    touch_->mic(mic_there(), !mic_live());
    touch_->gyro(phone_gyro_, gyro_hips_);
    touch_->hide_stick(state_ == State::Reeling);
    if (touch_->hold() && !freecam_ && walking_controls()) act(true);
    // held still on it: what the right mouse button does there
    if (press_.finger >= 0 && !press_.moved && !press_.sent && SDL_GetTicks() - press_.since > 450) {
        press_.sent = true;
        click_at(press_.x, press_.y, SDL_BUTTON_RIGHT);
    }
}

void Game::use_touch() {
    if (touch_) return;
    touch_ = std::make_unique<TouchPad>(renderer_, game_);
    hud_->for_thumbs();
    backpack_->for_thumbs();
    shop_->for_thumbs();
    bait_->for_thumbs();
    labeler_->for_thumbs();
}

bool Game::touch(const SDL_Event& event) {
    if (!active_) return false;
    use_touch();
    touch_frame();
    const long long finger = static_cast<long long>(event.tfinger.fingerID);
    const float x = event.tfinger.x * width_, y = event.tfinger.y * height_;
    if (trash_ref_) {  // the question is up: only its buttons
        if (event.type == SDL_EVENT_FINGER_UP) {
            if (bin_button(true).contains(x, y)) answer_bin(true);
            else if (bin_button(false).contains(x, y)) answer_bin(false);
        }
        return true;
    }

    if (finger == press_.finger) {
        if (event.type == SDL_EVENT_FINGER_MOTION) {
            if (press_.moved || std::hypot(x - press_.x, y - press_.y) > 30) {
                if (!press_.moved) press_.dragged = 0, press_.y = y;
                press_.moved = true;
                press_.dragged += y - press_.y, press_.y = y;
                if (backpack_->is_open() && std::abs(press_.dragged) > 70)
                    backpack_->scroll(press_.dragged > 0 ? -1 : 1), press_.dragged = 0;
                if (shop_->is_open() && std::abs(press_.dragged) > 80)
                    shop_->scroll(press_.dragged > 0 ? -1 : 1), press_.dragged = 0;
            }
            return true;
        }
        const Press was = press_;
        press_ = {};
        if (event.type == SDL_EVENT_FINGER_UP && !was.moved && !was.sent) click_at(was.x, was.y, SDL_BUTTON_LEFT);
        return true;
    }

    TouchPad::Result did;
    if (event.type == SDL_EVENT_FINGER_DOWN) {
        if (press_.finger < 0 && holdable(x, y)) {
            press_ = {finger, x, y, 0, SDL_GetTicks()};
            return true;
        }
        // the cloud that says what there is to do here is tapped to do it
        if (walking_controls() && !prompt().empty() &&
            Rect{0.3f * width_, 0.69f * height_ - 140, 0.4f * width_, 0.17f * height_}.contains(x, y)) {
            interact();
            return true;
        }
        int slot = 0;
        bool taken = !hidden_ && hud_->over_chat(x, y, width_, height_);
        // the corner's buttons: a little around counts
        for (const auto [dx, dy] : {std::pair{0.f, 0.f}, {24.f, 0.f}, {-24.f, 0.f}, {0.f, 24.f}, {0.f, -24.f}})
            taken = taken || hud_->click(x + dx, y + dy, width_, height_, slot) != Hud::Click::None;
        // popups in the reeling game are tapped where they are
        taken = taken || state_ == State::Reeling;
        did = touch_->down(finger, x, y, width_, height_, taken);
    } else if (event.type == SDL_EVENT_FINGER_MOTION) {
        did = touch_->move(finger, x, y);
    } else {
        did = touch_->up(finger);
    }
    if (!did.used) {
        // the HUD's or a menu's: it hears a mouse, and must know where
        mouse_x_ = x * scale_, mouse_y_ = y * scale_;
        return false;
    }

    switch (did.pressed) {
    case TouchPad::kSprint:
        if (!freecam_) touch_->run(!touch_->running());
        break;
    case TouchPad::kMeow: utter(voice_kind()); break;
    case TouchPad::kJump:
        if (freecam_) break;
        if (state_ == State::Show) clicked_ = true;
        else jump_ = true;
        break;
    case TouchPad::kSneak: touch_->sneak(!touch_->sneaking()); break;
    case TouchPad::kGyro: gyro_swap(); break;
    case TouchPad::kMic:
        toggle_voice_mute();  // open mic only, push to talk is held
        break;
    default: break;
    }
    if (did.let_go && !freecam_) act(false);
    if (did.tap && !freecam_ && walking_controls()) {
        if (tapped_target(x, y)) interact();
        else act(true), act(false);
    }
    if (walking_controls()) {
        const float per_unit = options_.slider[kSensitivity] / 1000.0f * kPi / 180 * 3;
        // turning the camera by a finger brings the head back, as the right stick does
        if (did.look_x != 0 || did.look_y != 0) neck_ = neck_ * 0.85f, hips_ = hips_ * 0.85f;
        if (!eyes_on_line()) camera_yaw_ -= did.look_x * per_unit;
        camera_pitch_ = std::clamp(camera_pitch_ - did.look_y * per_unit, -80 * kPi / 180, 80 * kPi / 180);
        zoom_ = std::clamp(zoom_ - did.zoom / 60, 0.0f, 20.0f);
    }
    return true;
}

// a tap on the glass, or a finger resting there
void Game::act(bool down) {
    mouse_x_ = width_ / 2 * scale_, mouse_y_ = height_ / 2 * scale_;
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = mouse_x_, e.button.y = mouse_y_;
    event(e);
}

}  // namespace chicago
