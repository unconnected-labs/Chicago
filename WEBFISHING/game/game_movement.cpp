// walking, jumping, sliding, drowning and footsteps
#include <ctime>
#include <fstream>

#include "game/game_internal.hpp"

namespace chicago {

// the walking and running animations call _real_step at fixed times
void Game::footsteps() {
    if (!body_.on_floor || anim_.movement < 0.8f || anim_.dive > 0.2f) return;
    const bool run = anim_.run > 0.5f;
    const float length = run ? 2.0f / 3 : 1.0f;
    const float scale = input_.slow ? 0.7f : input_.moving == 2 ? 1.15f : 1.25f;
    const float now = std::fmod(run ? anim_.run_time : anim_.walk_time, length);
    const float before = now - kStep * scale;
    for (const float key : {0.1f, run ? 0.43f : 0.6f})
        if (before < key && now >= key) {
            // _real_step: the fast clatter only with a drink's speed on
            sound(run && brew_.boost > 0 && brew_.speed > 1 ? sfxStepRun : sfxStep, 0);
        }
}

bool Game::predicting() const { return !session_.hosting() && session_.connected(); }

Moved Game::predict(MoveInput in) {
    in.seq = ++input_seq_;
    const Moved moved = step_move(level_, mover_, in);
    if (predicting()) {
        history_.emplace_back(in, mover_);
        if (history_.size() > 300) history_.pop_front();  // five seconds unanswered
        unsent_.push_back(in);
        if (unsent_.size() >= 2) send_keys();
    }
    return moved;
}

void Game::send_keys() {
    session_.send_input(unsent_);
    unsent_.clear();
}

// the host has had our keys up to `s`, and says where they led
void Game::correct(const Variant& ack) {
    const Variant *s = ack.find("s"), *zone = ack.find("z"), *moving = ack.find("m");
    if (!s || !zone || !moving || drowning_ || !predicting() || zone->as_string() != zone_) return;
    const auto at = std::find_if(history_.begin(), history_.end(),
                                 [&](const auto& h) { return h.first.seq == std::uint32_t(s->as_int()); });
    if (at == history_.end()) return;
    Mover truth = at->second;
    if (!truth.unpack(*moving)) return;
    const bool agree = length(truth.body.position - at->second.body.position) < 0.08f &&
                       length(truth.body.velocity - at->second.body.velocity) < 1.5f && truth.diving == at->second.diving;
    const Vec3 at_was = at->second.body.position;
    history_.erase(history_.begin(), at + 1);
    if (agree) return;
    ++corrections_, replayed_ = unsigned(history_.size());
    corrected_by_ = length(truth.body.position - at_was);
    for (auto& [in, after] : history_) {
        step_move(level_, truth, in);
        after = truth;
    }
    truth.safe = mover_.safe, truth.entry = mover_.entry, truth.drowned_at = mover_.drowned_at;
    const Vec3 was = body_.position;
    mover_ = truth;
    // the servers copy fell in and we didnt: thats a rollback, not a swim. no splash, no fade
    const bool sunk = level_.transport.zone.empty() && drowned(level_, mover_);
    if (sunk) {
        respawn_mover(mover_);
        respawned();
    }
    if (sunk || corrected_by_ > 1) note_rollback(was);
}

// big ones go in a file, so we can tell a bad jump from a bad connection
void Game::note_rollback(Vec3 from) {
    const std::filesystem::path file = saves_.general_path().parent_path() / "rollbacks.log";
    std::error_code error;
    if (std::filesystem::file_size(file, error) > 65536 && !error) std::filesystem::remove(file, error);
    std::ofstream(file, std::ios::app) << std::time(nullptr) << ' ' << zone_ << " from " << from.x << ' ' << from.y << ' '
                                       << from.z << " to " << body_.position.x << ' ' << body_.position.y << ' '
                                       << body_.position.z << " keys unanswered " << replayed_ << '\n';
}

void Game::moved_to(const std::string& spawn, const Vec3* at) {
    history_.clear();
    if (!predicting()) return unsent_.clear();
    send_keys();
    session_.send_warp(zone_, spawn, at);
}

void Game::respawned() {
    history_.clear();
    if (!predicting()) return unsent_.clear();
    send_keys();
    session_.send_respawn();
}

void Game::move() {
    ++frame_count_;
    // _camera_update takes the SpringArm's end before it moves the arm
    eye_base_ = body_.position;
    waterfalls();
    paint();
    shopkeeper();
    // held where they went under until the screen has closed
    swim();
    if (drowning_) {
        walk_ = dive_ = launch_ = body_.velocity = {};
        skate_end_combo();
        stop_skate(false);  // under water, off the board
        jump_ = false;
        return;
    }
    // _freecam_input: the view flies on its own, up to 25 from the palyer
    if (freecam_ && !paused_ && !typing_) {
        const float pace = held("move_sprint") ? 7.0f : held("move_sneak") ? 1.0f : 4.0f;
        // cam_base only turns (the pivot under it pitches), so flight is level
        const Vec3 ahead{-std::sin(camera_yaw_), 0, -std::cos(camera_yaw_)};
        const Vec3 side{std::cos(camera_yaw_), 0, -std::sin(camera_yaw_)};
        Vec3 way{};
        if (held("move_forward")) way = way + ahead;
        if (held("move_back")) way = way - ahead;
        if (held("move_right")) way = way + side;
        if (held("move_left")) way = way - side;
        if (keys_.count('E')) way.y += 1;  // move_up
        if (keys_.count('Q')) way.y -= 1;  // move_down
        if (touch_) {
            float x = 0, y = 0;
            touch_->stick(x, y);
            way = way + side * x - ahead * y;
            way.y += float(touch_->held(TouchPad::kJump)) - float(touch_->held(TouchPad::kSprint));
        }
        way = way + side * pad_x_ - ahead * pad_y_;
        anchor_ = anchor_ + way * (pace * kStep);
        anchor_.x = std::clamp(anchor_.x, body_.position.x - 25, body_.position.x + 25);
        anchor_.y = std::clamp(anchor_.y, body_.position.y - 25, body_.position.y + 25);
        anchor_.z = std::clamp(anchor_.z, body_.position.z - 25, body_.position.z + 25);
    }
    const bool can = !freecam_ && !paused_ && !typing_ && !blocked_ && !in_menu() &&
                     (state_ == State::Walking || state_ == State::Charging) && !eyes_on_line();
    Vec3 direction{};
    if (can) {
        const Vec3 forward{-std::sin(camera_yaw_), 0, -std::cos(camera_yaw_)};
        const Vec3 side{std::cos(camera_yaw_), 0, -std::sin(camera_yaw_)};
        if (held("move_forward")) direction = direction + forward;
        if (held("move_back")) direction = direction - forward;
        if (held("move_right")) direction = direction + side;
        if (held("move_left")) direction = direction - side;
        if (touch_) {
            float x = 0, y = 0;
            touch_->stick(x, y);
            direction = direction + side * x - forward * y;
        }
        direction = direction + side * pad_x_ - forward * pad_y_;
    }
    // Drunk: now and then the feet go their own way, and at the worst they trip
    const int tier = drunk_tier();
    bool trip = false;
    // player.gd rolls these on step_timer, four times a second
    if (tier > 0 && can && frame_count_ % 15 == 0) {
        auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
        if (brew_.wander <= 0 && roll(0, 1) < 0.03f * float(tier)) {
            brew_.wander = 5 + int(random_() % 25);
            brew_.way = {roll(-1, 1), 0, roll(-1, 1)};
        }
        if (tier == 4 && roll(0, 1) < 0.01f) {
            if (roll(0, 1) < 0.6f) {
                trip = true;
            } else {
                constexpr std::pair<const char*, const char*> kAntics[]{
                    {"emote_love", "love"},           {"emote_angry", "angry"}, {"emote_sad", "sad"},
                    {"emote_surprised", "surprised"}, {"emote_cheer", "happy"}, {"emote_bark", "bark_ready"}};
                const auto& [id, face] = kAntics[random_() % 6];
                if (skate_.board < 0) perform(id, face);
            }
        }
    }
    if (brew_.wander > 0) {
        --brew_.wander;
        if (can) direction = direction + brew_.way;
    }
    // player.gd emote_locked and sitting: no steps and no jump (wich stands up)
    if (input_.emote != stuck_) stuck_.clear();
    if (input_.sitting && jump_ && can) input_.sitting = false;
    if (!stuck_.empty()) jump_ = false;
    if (!stuck_.empty() || input_.sitting) direction = {};
    if (const float l = length(direction); l > 0) direction = direction * (1 / l);
    const bool creeping = held("move_sneak") || (touch_ && touch_->sneaking());
    const bool sprint = sprinting() && !creeping;
    const bool sneak = creeping && !held("move_sprint");
    MoveInput asked;
    asked.flags = (sprint ? MoveInput::kSprinting : 0u) | (sneak ? MoveInput::kSneaking : 0u) |
                  (held("move_walk") ? MoveInput::kWalking : 0u) | (jump_ && can ? MoveInput::kJumping : 0u) |
                  (trip ? MoveInput::kTripping : 0u) | (!stuck_.empty() ? MoveInput::kHeld : 0u) |
                  (guitar_->is_open() || ticket_->is_open() || labeler_->is_open() ? MoveInput::kHalted : 0u);
    asked.dx = direction.x, asked.dz = direction.z, asked.yaw = yaw_;
    asked.speed = brew_.boost > 0 ? brew_.speed : 1, asked.jump = brew_.jump, asked.dive = brew_.dive;
    // held_item_weight: a fish's length, nothing for tools
    if (const Carried held = carried_picture(); !held.id.empty())
        if (const auto item = saves_.game().items.find(held.id);
            item != saves_.game().items.end() && item->second.uses_size)
            asked.load = std::clamp(1 - held.size / 25 * 0.05f, 0.15f, 1.0f);
    skate_input(asked, can);
    jump_ = false;
    const bool was_airborne = !body_.on_floor;
    const Moved moved = predict(asked);
    const bool riding = asked.flags & MoveInput::kSkating;
    if (riding) direction = {};  // no steps, and the board says wich way to face
    skate_after(asked, moved);
    input_.skating = skate_.board >= 0;
    if (moved.jumped) sound(sfxJump, -3);
    if (moved.dived) sound(sfxDiveWoosh, -3);
    if (moved.slid) sound(sfxDiveWoosh, -10);
    const float fall = moved.fall;
    const bool hill = moved.hill;

    // in first person the body faces and bends where the eyes look
    input_.look += ((first_person() ? camera_pitch_ : 0.0f) - input_.look) * 0.3f;
    input_.neck = input_.neck + (neck_ - input_.neck) * 0.3f;
    input_.hips = input_.hips + (hips_ - input_.hips) * 0.3f;
    if (riding) {
    } else if (eyes_on_line()) {
        camera_yaw_ = lerp_angle(camera_yaw_, yaw_, 0.3f);  // the line is out, only up and down
    } else if (first_person() && !diving_ && !input_.sitting && state_ != State::Show && state_ != State::Obtain) {
        yaw_ = lerp_angle(yaw_, camera_yaw_, 0.5f);
    } else if (length(direction) > 0) {
        const Vec3 face = diving_ && length(dive_) > 0 ? dive_ : direction;
        yaw_ = lerp_angle(yaw_, std::atan2(-face.x, -face.z), 0.2f);
    } else if (diving_ && hill && length(dive_) > 1) {
        yaw_ = lerp_angle(yaw_, std::atan2(-dive_.x, -dive_.z), 0.2f);
    } else if (mouse_look_ && can) {
        // middle button (mouse_look): turn to what is under the mouse
        const float f = height_ / 2 / std::tan(fov_ * kPi / 360);
        const Vec3 ray = right_ * ((mouse_x_ / scale_ - width_ / 2) / f) + up_ * ((height_ / 2 - mouse_y_ / scale_) / f) -
                         back_;
        // where it meets the level of the palyer
        if (std::abs(ray.y) > 1e-3f) {
            const float t = (body_.position.y - eye_.y) / ray.y;
            const Vec3 to = eye_ + ray * t - body_.position;
            if (t > 0 && length(to) > 0.1f) yaw_ = lerp_angle(yaw_, std::atan2(-to.x, -to.z), 0.2f);
        }
    }

    input_.moving = length(direction) > 0 ? (sprint ? 2 : sneak ? 3 : 1) : 0;
    input_.slow = held("move_walk") && !sprint;
    input_.diving = diving_;
    input_.holding_rod = rod_out_ || !tackle_.held.empty();
    if (was_airborne && body_.on_floor) anim_.land = 0.3f;
    if (was_airborne && body_.on_floor && fall < -3) burst(Burst::Land, body_.position - Vec3{0, 1, 0}), ++thuds_;
    if (diving_ && body_.on_floor && length(dive_) > 0.4f && ++scrape_ % 4 == 0)
        burst(Burst::Run, body_.position - Vec3{0, 0.8f, 0}, yaw_), ++dusts_;
    if (sprint && !riding && body_.on_floor && length(walk_) > 1 && ++running_ % 18 == 0)
        burst(Burst::Run, body_.position - Vec3{0, 0.95f, 0}, yaw_), ++dusts_;
    if (was_airborne && body_.on_floor && fall < -3) sound(sfxLand, -3);

    if (body_.on_floor && !level_.water_at(body_.position)) {
        const bool solid = safe_ground(level_, mover_);
        if (solid) safe_ = body_.position;
        // death_counter runs down on firm ground
        if (solid && deaths_ > 0 && ++safe_frames_ % 2 == 0) --deaths_;
    }
    pads_.resize(level_.bouncers.size());
    for (Pad& pad : pads_)
        if (pad.since >= 0) ++pad.since;
    if (moved.bounced >= 0 && moved.bounced < int(pads_.size())) {
        pads_[std::size_t(moved.bounced)].since = 0;
        const float pitch = std::uniform_real_distribution<float>(1 / 1.1f, 1.1f)(random_);
        sound(sfxBounce, -4, pitch);
        quests("bounce");
        // mushroom_bounce.tres: 12 puffs of dust thrown every way from a box round the cap
        const Box& box = level_.bouncers[std::size_t(moved.bounced)];
        const Vec3 middle = (box.lo + box.hi) * 0.5f + Vec3{0, 1.26f - 1.14f, 0};
        for (int k = 0; k < 12; ++k) dust(middle, {1, 0.75f, 1}, 5, 0.64f, 4);
    }
    // mushroom_trail: 24 alive at once while thrown, until the feet are down
    if (launched_ && ++trail_ % 2 == 0)
        dust(body_.position + Vec3{0, -0.885f, 0}, {0.2f, 0.2f, 0.2f}, 0.3f * std::uniform_real_distribution<float>(0.11f, 1)(random_), 0.85f, 3);
    // mushroom_idle: four motes adrift over each blue mushroom, six seconds each
    if ((motes_ += kStep) >= 1.5f) {
        motes_ = 0;
        for (const auto& box : level_.bouncers) {
            const Vec3 cap = (box.lo + box.hi) * 0.5f;
            if (length(cap - body_.position) < 60)
                dust(cap, {1, 0.75f, 1}, 0.3f * std::uniform_real_distribution<float>(0.11f, 1)(random_), 6, 5);
        }
    }
    if (drowned(level_, mover_)) drown();
}

void Game::drown() {
    if (drowning_ || doors_.busy()) return;
    drowning_ = true;
    end_fishing();
    // off the board first, so only the drowning is posed
    skate_end_combo();
    stop_skate(false);
    skate_.thrown = false;
    // no dive left over to pose on top of the drowning
    diving_ = input_.diving = false;
    input_.moving = 0;
    anim_.land = 0;
    input_.emote.clear();
    play("drown", true);
    sound(sfxDrown, -12);
    // QoL: the water answers to how hard it was hit
    const Vec3 hit = body_.velocity;
    const bool heavy = std::max(-hit.y, length({hit.x, 0, hit.z})) > 17;
    const Vec3 surface = body_.position - Vec3{0, kFeet - 0.3f, 0};
    if (!level_.transport.zone.empty()) {
        // _kill inside a transport: no splash, and somewhere else to wake up
        const Level::Transport to = level_.transport;
        notify(to.text);
        doors_.start([this, to] {
            drowning_ = false, surfaced_ = true;
            input_.emote.clear();
            hush();
            warp(to.zone, to.spawn);
            saves_.quick_save();
        });
        return;
    }
    if (heavy) {
        sound(sfxSplashSmall, 4, 0.85f);  // by ear, this file is the big one
        sound(sfxSplash, -8);             // and the two together make it bigger
        for (const Vec3 off : {Vec3{}, Vec3{0.7f, 0, 0}, Vec3{-0.7f, 0, 0}, Vec3{0, 0, 0.7f}, Vec3{0, 0, -0.7f}})
            burst(Burst::Splash, surface + off);
    } else {
        sound(sfxSplash, -8);
        burst(Burst::SmallSplash, surface);
    }
    const bool far = ++deaths_ >= 10;
    doors_.start([this, far] {
        drowning_ = false;
        // free to move as soon as the screen starts to open again
        surfaced_ = !far;
        input_.emote.clear();
        if (far) {
            deaths_ = 0;
            notify("too many deaths in a row! sending to spawn...");
            warp("main_zone", "return_spawn");
        } else {
            respawn();
        }
    });
}

void Game::respawn() {
    respawn_mover(mover_);
    respawned();
    end_fishing();
}

}  // namespace chicago
