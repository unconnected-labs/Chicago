// the camera, shopkeepers and drawing a frame
#include "player/mod_models.hpp"
#include "game/game_internal.hpp"
#include "core/jobs.hpp"
#include <cstdio>

namespace chicago {

Appearance Game::appearance() const {
    const Variant* equipped = saves_.player().find("cosmetics_equipped");
    return equipped ? Appearance::from(*equipped) : Appearance{};
}

void Game::draw_shopkeepers() {
    if (!characters_) return;
    std::size_t cap = 0;
    for (const Level::Part& part : level_.parts) {
        if (part.id == "mushroom_bounce") {
            // mushroom_bounce.gd: down to 0.6 in 0.05 s, back up over half a second
            const int since = cap < pads_.size() ? pads_[cap].since : -1;
            ++cap;
            const float size = since < 0 || since >= 33 ? 1.0f : since < 3 ? 1 - 0.4f * float(since) / 3
                                                                           : 0.6f + 0.4f * float(since - 3) / 30;
            characters_->draw_prop(frame_, "mushroom_bounce",
                                   Xform{part.base[0] * size, part.base[1] * size, part.base[2] * size, part.base[3]});
            continue;
        }
        if (!seen(part.base[3], 12)) continue;  // shops and their keepers behind the camera
        const Xform base{part.base[0], part.base[1], part.base[2], part.base[3]};
        auto at = [](float x, float y, float z) { return Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {x, y, z}}; };
        auto tall = [](float y) { return Xform{{1, 0, 0}, {0, y, 0}, {0, 0, 1}, {}}; };
        if (part.id == "npc_general") {
            // npc_general "idle", 4 s: breathing, looking about, blinking
            constexpr float kBreathTimes[]{0, 1, 2, 3, 4}, kBreath[]{1, 0.985f, 1, 0.985f, 1};
            constexpr float kTimes[]{0, 0.5f, 1, 1.5f, 2, 2.5f, 3, 3.5f, 4};
            constexpr float kX[]{24.415f, 23.0639f, 24.525f, 25.1139f, 25.1695f, 23.4765f, 23.9448f, 24.617f, 24.415f};
            constexpr float kY[]{-55.795f, -56.2009f, -55.7441f, -55.5428f, -51.043f, -49.9144f, -48.7381f, -47.3954f, -55.795f};
            constexpr float kZ[]{0, -1.00828f, 0.126976f, 0.604698f, 0.699531f, -0.580677f, -0.221592f, 0.331966f, 0};
            const float time = float(keeper_time_ % 240) / 60;
            const bool shut = (time >= 1 && time < 1.2f) || (time >= 3 && time < 3.2f);
            const float x = eased_track(kTimes, kX, 9, time) * kPi / 180;
            const float y = eased_track(kTimes, kY, 9, time) * kPi / 180;
            const float z = eased_track(kTimes, kZ, 9, time) * kPi / 180;
            const Xform rx{{1, 0, 0}, {0, std::cos(x), std::sin(x)}, {0, -std::sin(x), std::cos(x)}, {}};
            const Xform rz{{std::cos(z), std::sin(z), 0}, {-std::sin(z), std::cos(z), 0}, {0, 0, 1}, {}};
            // Godot turns z, then x, then y
            Xform head = Xform::yaw(y, part.neck) * rx * rz;
            head.x = head.x * part.neck_scale.x, head.y = head.y * part.neck_scale.y, head.z = head.z * part.neck_scale.z;
            const Xform breathing = base * tall(eased_track(kBreathTimes, kBreath, 5, time));
            characters_->draw_prop(frame_, "npc_possum", breathing);
            characters_->draw_prop(frame_, shut ? "npc_possum_blink" : "npc_possum_head", breathing * head);
        } else if (part.id == "npc_boat") {
            constexpr float kTimes[]{0, 0.3f, 0.451488f, 0.551488f};
            constexpr float kX[4][5]{{0.0154626f, -.25f, 0, .25f, 0},
                                     {0.0968597f, -.218232f, .0101898f, .113647f, -.275943f},
                                     {-2.8f, -.203299f, .189537f, .25f, 0},
                                     {-2.8f, -.25f, 0, .25f, 0}};
            const float slid = bezier_track(kTimes, kX, 4, float(shutter_) / 60) - 0.0154626f;
            characters_->draw_prop(frame_, "npc_boat_shutter", base * at(slid, 0, 0));
            const float bob = std::sin(float(keeper_time_) * 2.0f / 60) * 0.01f;
            characters_->draw_prop(frame_, keeper_time_ % 120 == 60 ? "npc_boat_blink" : "npc_boat_face",
                                   base * at(0, bob, 0));
        } else if (part.id == "npc_main") {
            constexpr float kTimes[]{0, 0.1f, 0.4f};
            constexpr float kTall[3][5]{{0.572042f, -.25f, 0, .1f, .0117157f},
                                        {0.606201f, -.1f, -.0082683f, .25f, 0},
                                        {0.572042f, -.3f, -.0000965f, .25f, 0}};
            constexpr float kUp[3][5]{{1.80354f, -.25f, 0, .25f, 0}, {1.88061f, -.25f, 0, .25f, 0}, {1.80354f, -.25f, 0, .25f, 0}};
            const float time = float(hop_) / 60;
            const float stretch = bezier_track(kTimes, kTall, 3, time) / 0.572042f;
            // the frog scales about its own origin, above the root's
            characters_->draw_prop(frame_, "npc_frog",
                                   base * at(0, bezier_track(kTimes, kUp, 3, time), 0) * tall(stretch) * at(0, -1.80354f, 0));
        }
    }
}

namespace {

// prop.gd's tween: from a fifth to 1.2 in 0.15 s, and back to 1 in 0.1 s
float pop(int age) {
    if (age < 9) return 0.2f + std::max(age, 0) / 9.0f;
    return age < 15 ? 1.2f - 0.2f * float(age - 9) / 6 : 1.0f;
}

}  // namespace

void Game::shopkeeper() {
    if (talking_open_ && !shop_->is_open()) talking_open_ = false;
    const int before = popup_;
    ++keeper_time_;
    // npc_boat.gd "Open" (0.8 s, backwards to shut) and npc_main.gd's hop
    shutter_ = std::clamp(shutter_ + (talking_open_ && talking_.shop == "boat" ? 1 : -1), 0, 48);
    if (hop_ < 100) ++hop_;
    if (talking_open_ && popup_ == 0 && talking_.shop == "progression_shop") hop_ = 0;
    popup_ = std::clamp(popup_ + (talking_open_ ? 1 : -1), 0, 39);
    if (talking_.popup && popup_ != before && popup_ == 6) {
        sound(sfxRustle, -16);
        clods({talking_.at.x, talking_.at.y - 0.9f, talking_.at.z});
    }
}

void Game::draw_depot() {
    if (!talking_.popup || popup_ < 3) return;
    // the tracks of "in": Godot bezier keys {value, in x, y, out x, y}
    constexpr float kTimes[]{0, 0.25f, 0.45f, 0.6f};
    constexpr float kX[4][5]{{-0.14798f, -.25f, 0, .25f, 0}, {-0.0603909f, -.25f, 0, .177015f, -.0250486f},
                             {-0.187746f, -.172985f, .0285994f, .0760436f, .00828251f},
                             {-0.14798f, -.0739564f, -.0300666f, .25f, 0}};
    constexpr float kY[4][5]{{-1.44139f, -.25f, 0, .25f, 0}, {1.01058f, -.25f, 0, .173195f, .0180238f},
                             {0.734912f, -.126805f, .064429f, .0915989f, .0218101f},
                             {0.890874f, -.158401f, -.0484245f, .25f, 0}};
    constexpr float kTurn[]{0, -9.85968f, 6.1444f, 0}, kTall[]{0.436138f, 0.525645f, 0.352479f, 0.436138f};
    const float time = std::min(float(popup_) / 60, 0.6f);
    int k = 0;
    while (k < 2 && time > kTimes[k + 1]) ++k;
    const float span = (time - kTimes[k]) / (kTimes[k + 1] - kTimes[k]);
    // the spectral shop's own "in": it comes less high, and does not roll
    constexpr float kRise[4][5]{{-1.44139f, -.25f, 0, .25f, 0}, {0.512142f, -.25f, 0, .25f, 0},
                                {0.623242f, -.25f, 0, .25f, 0}, {0.659276f, -.25f, 0, .25f, 0}};
    const bool ghost = talking_.shop == "spectral";
    const float roll = ghost ? 0 : (kTurn[k] + (kTurn[k + 1] - kTurn[k]) * span) * kPi / 180;
    const float wide = 0.436138f, tall = kTall[k] + (kTall[k + 1] - kTall[k]) * span;
    const Xform cube{{std::cos(roll) * wide, std::sin(roll) * wide, 0},
                     {-std::sin(roll) * tall, std::cos(roll) * tall, 0},
                     {0, 0, wide},
                     {bezier_track(kTimes, kX, 4, time), bezier_track(kTimes, ghost ? kRise : kY, 4, time) +
                          (ghost ? std::sin(float(keeper_time_) / 60 * 0.7f) * 0.02f : 0), 0.0048f}};
    const Xform base{talking_.base[0], talking_.base[1], talking_.base[2], talking_.base[3]};
    if (ghost) characters_->draw_ghost(frame_, "spectral_hand", base * cube);
    else characters_->draw_prop(frame_, talking_.shop == "sell" ? "depot_sell" : "depot_sell_alt", base * cube);
}

Game::View Game::arm_view() const {
    // while fishing the view leans out towards the bobber
    const Vec3 base = freecam_ ? anchor_ : eye_base_ + Vec3{std::sin(yaw_), 0, std::cos(yaw_)} * push_;
    // the camera hangs off the player, so it grows and shrinks with them: its height
    const float size = freecam_ ? 1.0f : grown();
    const Vec3 pivot = base + Vec3{0, (size - 1) * kFeet + kPivot * size - (input_.sitting ? 0.2f * size : 0.0f), 0};
    const float arm = arm_ * size;
    // in a cave the view levels off at the lid rather than closing in
    float pitch = camera_pitch_;
    if (const float room = level_.camera_lid(pivot) - pivot.y; arm > 0 && -std::sin(pitch) * arm > room)
        pitch = -std::asin(std::clamp(room / arm, 0.0f, 1.0f));
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const Vec3 back{std::sin(camera_yaw_) * cp, -sp, std::cos(camera_yaw_) * cp};
    // SpringArm: stops short of what is on its layer
    const float reach = level_.camera_reach(pivot, back, arm + 0.15f);
    return {pivot + back * std::max(0.0f, std::min(arm, reach - 0.15f)), camera_yaw_, pitch};
}

// the camera goes round to look at a catch, and finds its way back
void Game::film() {
    const bool showing = state_ == State::Show;
    if (talking_open_ && talking_.filmed) {
        const View to{talking_.cam, std::atan2(-talking_.look.x, -talking_.look.z),
                      std::asin(std::clamp(talking_.look.y, -1.0f, 1.0f))};
        if (cine_return_ >= 1) cine_ = arm_view();
        cine_.eye = cine_.eye + (to.eye - cine_.eye) * 0.08f;
        cine_.yaw = lerp_angle(cine_.yaw, to.yaw, 0.08f);
        cine_.pitch = lerp_angle(cine_.pitch, to.pitch, 0.08f);
        cine_return_ = 0;
        return;
    }
    if (showing || state_ == State::Obtain) {
        const Vec3 to = (cine_return_ < 1 ? cine_.eye : arm_view().eye) - body_.position;
        yaw_ = lerp_angle(yaw_, std::atan2(-to.x, -to.z), 0.2f);
    }
    if (showing) {
        const Vec3 forward{-std::sin(yaw_), 0, -std::cos(yaw_)};
        const View to{body_.position + forward * 4.361f + Vec3{0, 0.931f, 0}, yaw_ + kPi, -0.183f};
        if (cine_return_ >= 1) cine_ = arm_view();
        cine_.eye = cine_.eye + (to.eye - cine_.eye) * 0.08f;
        cine_.yaw = lerp_angle(cine_.yaw, to.yaw, 0.08f);
        cine_.pitch = lerp_angle(cine_.pitch, to.pitch, 0.08f);
        cine_return_ = 0;
    } else if (cine_return_ < 1) {
        cine_return_ += (1 - cine_return_) * 0.04f;
        if (cine_return_ > 0.995f) cine_return_ = 1;
        const View to = arm_view();
        cine_.eye = cine_.eye + (to.eye - cine_.eye) * cine_return_;
        cine_.yaw = lerp_angle(cine_.yaw, to.yaw, cine_return_);
        cine_.pitch = lerp_angle(cine_.pitch, to.pitch, cine_return_);
    }
}

void Game::place_camera() {
    const View view = cine_return_ < 1 ? cine_ : arm_view();
    const float cy = std::cos(view.yaw), sy = std::sin(view.yaw);
    const float cp = std::cos(view.pitch), sp = std::sin(view.pitch);
    right_ = {cy, 0, -sy};
    up_ = {sy * sp, cp, cy * sp};
    back_ = {sy * cp, -sp, cy * cp};
    eye_ = view.eye;
    reach_ = length(eye_ - body_.position);
    const float position[3]{eye_.x, eye_.y, eye_.z}, x[3]{right_.x, right_.y, right_.z}, y[3]{up_.x, up_.y, up_.z},
        z[3]{back_.x, back_.y, back_.z};
    renderer_.set_camera(position, x, y, z, fov_);
}

bool Game::seen(Vec3 at, float radius) const {
    const Vec3 to = at - eye_;
    const float depth = -dot(to, back_);
    if (depth < -radius || length(to) - radius > renderer_.sight()) return false;
    const float tall = std::tan(fov_ * 3.14159265f / 360), wide = tall * width_ / std::max(height_, 1.0f);
    return std::abs(dot(to, right_)) <= depth * wide + radius * std::sqrt(1 + wide * wide) &&
           std::abs(dot(to, up_)) <= depth * tall + radius * std::sqrt(1 + tall * tall);
}

void Game::build_actors() {
    frame_.clear();
    if (!self_hidden()) {
        if (skate_.board >= 0)
            characters_->draw_skater(frame_, appearance(), anim_, input_, body_.position, yaw_, skate_.board,
                                     skate_.pose);
        else
            characters_->draw(frame_, appearance(), anim_, input_, body_.position, yaw_, tackle_);
    } else if (skate_.board >= 0) {  // first person: no body, only what it has with it
        characters_->draw_skater(frame_, appearance(), anim_, input_, body_.position, yaw_, skate_.board, skate_.pose,
                                 false);
    } else {
        characters_->draw_held(frame_, appearance(), anim_, input_, body_.position, yaw_, tackle_);
    }
    draw_sparks(frame_);
    std::vector<const Remote*> shown;
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && !blocked_ids_.count(id) &&
            (seen(r.position, 4) || (r.tackle.bobber && seen(r.tackle.bobber_at, 4))))
            shown.push_back(&r);
    posed_.resize(std::max(posed_.size(), shown.size()));
    Jobs::shared().each(shown.size(), [&](std::size_t i) {
        const Remote& r = *shown[i];
        posed_[i].clear();
        if (r.board >= 0)
            characters_->draw_skater(posed_[i], r.look, r.anim, r.input, r.position, r.yaw, r.board, r.pose);
        else
            characters_->draw(posed_[i], r.look, r.anim, r.input, r.position, r.yaw, r.tackle);
    });
    for (std::size_t i = 0; i < shown.size(); ++i) frame_.append(posed_[i]);
    // Chicago's flashlight: on the shoulder when the hand has smth else
    const float dark = std::clamp(1 - hour().night[1], 0.0f, 1.0f);
    auto torch = [&](const Animator& anim, const AnimInput& input, Vec3 at, float yaw, const std::string& held,
                     float power) {
        Vec3 lens, way;
        if (held == "flashlight") {
            const Xform grip = characters_->torch_grip(anim, input, at, yaw);
            lens = grip({mod_models::kTorchFront, 0, 0});
            way = grip.x * -1;
        } else {
            lens = characters_->draw_worn(frame_, "flashlight", anim, input, at, yaw);
            way = characters_->carriage(anim, input, at, yaw).turn({0, -0.22f, -1});
        }
        characters_->draw_beam(frame_, lens, way * (1 / length(way)), dark * power);
    };
    // in first person only one in the hand, a worn one would be in the face
    const bool in_hand = tackle_.held == "flashlight" || tackle_.held == "flashlight_dead" || tackle_.held == "lantern";
    if (torch_lit_ && (!self_hidden() || in_hand)) torch(anim_, input_, body_.position, yaw_, tackle_.held, torch_power());
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && r.torch && !blocked_ids_.count(id))
            torch(r.anim, r.input, r.position, r.yaw, r.tackle.held, r.torch_power);
    for (const auto& [id, r] : others_)
        if (r.lamp_down && r.zone == zone_ && !blocked_ids_.count(id)) characters_->draw_prop(frame_, r.lamp_level > 0 ? "lantern" : "lantern_out", r.lamp_at, 0);
    draw_world();
    if (state_ == State::Charging) {
        // where the preview ray lands for the current charge
        const float reach = std::clamp(float(hold_) * 0.06f, 1.5f, 9.0f);
        const float x = body_.position.x - std::sin(yaw_) * reach, z = body_.position.z - std::cos(yaw_) * reach;
        float ground = body_.position.y - kFeet, surface = 0;
        // down onto whatever is there: over watter that may be far below
        const bool land = level_.floor_below(x, z, body_.position.y + 10, ground);
        if (level_.water_surface(x, z, body_.position.y + 10, surface)) ground = land ? std::max(ground, surface) : surface;
        characters_->draw_preview(frame_, {x, ground + 0.05f, z}, int(anim_.clock * 4));
    }
    for (const Placed* one : props_here())
        if (const Placed& prop = *one; seen(prop.at, 6)) {
            if (prop.code.rfind("fish_trap", 0) == 0) draw_buddy(prop);
            else characters_->draw_prop(frame_, prop.code, prop.at, prop.yaw, pop(prop.age));
            if (prop.code == "campfire" && !doused(prop.at)) draw_campfire(prop.at, prop.yaw);
        }
    for (const Placed& prop : leaving_)  // the same bounce, backwards
        if (prop.zone == zone_) characters_->draw_prop(frame_, prop.code, prop.at, prop.yaw, pop(15 - prop.age));
    {
        auto shadow = [&](Vec3 from, float size) {
            float floor = 0;
            if (!level_.floor_below(from.x, from.z, from.y, floor)) return;
            float dx = 0, dz = 0;  // the disc lies along the ground
            level_.slope({from.x, floor, from.z}, dx, dz);
            characters_->draw_shadow(frame_, {from.x, floor, from.z}, (1 - (from.y - floor) / 10) * size, dx, dz);
        };
        shadow(body_.position, input_.size);
        for (const auto& [id, r] : others_)
            if (r.placed && r.zone == zone_ && seen(r.position, 12)) shadow(r.position, r.input.size);
    }
    // waterfall_particle: 20 cream balls a second from a 4 x 0.4 x 0.4 box
    for (std::size_t e = 0; e < level_.falls.size(); ++e) {
        const Level::Fall& fall = level_.falls[e];
        if (!seen(fall.at, 8) || length(fall.at - eye_) > 300) continue;
        for (int i = 0; i < 20; ++i) {
            const float life = spray_ + float(i) / 20, t = life - std::floor(life);
            std::minstd_rand own(static_cast<unsigned>(e * 997 + i * 131 + int(life) * 7919) + 1);
            auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(own); };
            own.discard(4);
            const Vec3 from = fall.at + fall.x * roll(-2, 2) + Vec3{0, roll(-0.2f, 0.2f), 0} + fall.z * roll(-0.2f, 0.2f);
            const float up = roll(-1, 1), turn = roll(0, 6.2831853f), flat = std::sqrt(1 - up * up);
            const float speed = 1.3f * roll(0.61f, 1);
            const Vec3 way{flat * std::cos(turn), up, flat * std::sin(turn)};
            // past the orignal's size, so the foam at the foot is hidden
            const float size = 1.8f * 0.6f * roll(0.79f, 1) * 5.375f * t * (1 - t) * (1 - t);
            Vec3 ball = from + way * (speed * t) + Vec3{0, -2.5f * t * t, 0};
            // half sunk at most, and flat underneath
            float water = -1e9f;
            if (level_.water_surface(ball.x, ball.z, from.y + 0.5f, water)) ball.y = std::max(ball.y, water);
            characters_->draw_puff(frame_, ball, size, false, false, water + 0.01f);
        }
    }
    characters_->set_time(spray_);
    characters_->set_view(right_, up_, float(SDL_GetTicks()) * 0.001f);
    held_picture(carried_picture(), flop_, anim_, input_, body_.position, yaw_);
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && !blocked_ids_.count(id) && seen(r.position, 6))
            held_picture(r.carried, r.flop, r.anim, r.input, r.position, r.yaw);
    draw_depot();
    draw_shopkeepers();
    draw_doodles();
    fish_pictures();
    // the beep light sits on the detectors disc, a bit toward the camera so the disc dont cover it
    if (dot_ > 0.02f && detecting()) {
        // where the disc is in metaldetector.obj, as tool_metal_detector.tscn places it
        const Vec3 disc = characters_->held_grip(anim_, input_, body_.position, yaw_)(Vec3{-0.635f, 0.088f, -0.363f});
        characters_->draw_sprite(frame_, disc + (eye_ - disc) * (0.16f / std::max(length(eye_ - disc), 0.2f)), 0.08f, 28,
                                 {1, 0, 0.192157f, dot_});
    }
    if (zone_ == "main_zone")
        for (const Dug& d : dug_)
            if (seen(d.at, 3)) characters_->draw_prop(frame_, "metal_mound", d.at, 3.14159265f, d.size);
    for (const Puff& p : puffs_) {
        if (p.age < 0) continue;
        if (!seen(p.at, 3)) continue;
        const float t = p.age / p.life;  // the scale curve: fast to nearly nothing
        const float scale = t < 0.56f ? 1 - 0.93f * t / 0.56f : 0.07f * (1 - (t - 0.56f) / 0.44f);
        if (p.shape == 1) {  // lvlup.tres' scale curve
            const float s = t < 0.2f ? t / 0.2f * 0.239f : t < 0.512f ? 0.239f + (t - 0.2f) / 0.312f * 0.009f
                                                                      : 0.248f * (1 - (t - 0.512f) / 0.488f);
            const float c = std::cos(p.spin), n = std::sin(p.spin);
            characters_->set_view(right_ * c + up_ * n, up_ * c - right_ * n, float(SDL_GetTicks()) * 0.001f);
            characters_->draw_sprite(frame_, p.at, p.size * s, p.sprite);
            characters_->set_view(right_, up_, float(SDL_GetTicks()) * 0.001f);
        } else if (p.shape == 4) {  // confetti.tres: its colour ramp's six steps, and scale curve
            constexpr Color kColors[]{{1, 0, 0.192157f, 1},        {0, 0.521569f, 0.513726f, 1},
                                      {1, 0.380392f, 0.482353f, 1}, {0.964706f, 0.266667f, 0, 1},
                                      {0.901961f, 0.615686f, 0, 1}, {0.611765f, 0.647059f, 0.223529f, 1}};
            const float s = t < 0.296f ? 0.755f + 0.245f * t / 0.296f
                            : t < 0.575f ? 1 - 0.109f * (t - 0.296f) / 0.279f : 0.891f * (1 - (t - 0.575f) / 0.425f);
            characters_->draw_sprite(frame_, p.at, p.size * s, -1, kColors[p.sprite]);
        } else if (p.shape == 3) {  // full size, then gone between 0.58 and 0.85
            const float left = std::clamp((0.855f - t) / 0.279f, 0.0f, 1.0f), turn = p.spin * p.age;
            const float c = std::cos(turn), n = std::sin(turn);
            characters_->set_view(right_ * c + up_ * n, up_ * c - right_ * n, float(SDL_GetTicks()) * 0.001f);
            characters_->draw_sprite(frame_, p.at, p.size * left * left * (3 - 2 * left), p.sprite);
            characters_->set_view(right_, up_, float(SDL_GetTicks()) * 0.001f);
        } else if (p.shape == 2) {
            characters_->draw_prop(frame_, "dirt_clod", p.at, 0, p.size * 0.569f * (1 - t));
        } else if (p.sprite >= 0) characters_->draw_sprite(frame_, p.at, p.size * std::max(1 - t / 0.82f, 0.0f), p.sprite);
        else characters_->draw_puff(frame_, p.at, p.size * std::max(scale, 0.0f), p.lit, p.teal);
    }
    for (const Mood& m : moods_) {
        if (m.age < 0) continue;
        // each resource's scale_curve
        using Curve = std::array<std::pair<float, float>, 4>;
        constexpr Curve kCurves[]{{{{0.087f, 0}, {0.196f, 0.49f}, {0.804f, 0.47f}, {1, 0}}},
                                  {{{0.038f, 0}, {0.283f, 0.158f}, {0.582f, 0.313f}, {1, 0.058f}}},
                                  {{{0, 0}, {0.114f, 0.453f}, {0.908f, 0.472f}, {1, 0}}},
                                  {{{0, 0.41f}, {0.33f, 0.276f}, {0.66f, 0.14f}, {1, 0.003f}}},
                                  {{{0, 0.585f}, {0.33f, 0.39f}, {0.66f, 0.2f}, {1, 0}}},
                                  {{{0, 0}, {0.495f, 0.405f}, {0.75f, 0.2f}, {1, 0}}},
                                  {{{0, 0}, {0.496f, 0.272f}, {0.75f, 0.162f}, {1, 0.052f}}},
                                  {{{0, 0}, {0.495f, 0.351f}, {0.75f, 0.176f}, {1, 0}}},
                                  {{{0, 0}, {0.505f, 0.558f}, {0.75f, 0.28f}, {1, 0}}},
                                  {{{0, 0.372f}, {0.736f, 0.644f}, {0.87f, 0.32f}, {1, 0}}},
                                  {{{0.005f, 0}, {0.619f, 0.098f}, {0.81f, 0.07f}, {1, 0.043f}}},
                                  {{{0, 0}, {0.172f, 1}, {0.756f, 1}, {1, 0}}}};
        const Curve& curve = kCurves[m.curve >= 0 ? m.curve : m.picture - 5];
        const float t = m.age / m.life;
        float scale = t < curve[0].first ? curve[0].second : curve[3].second;
        for (int i = 0; i < 3; ++i)
            if (t >= curve[std::size_t(i)].first && t < curve[std::size_t(i + 1)].first) {
                const auto [a, va] = curve[std::size_t(i)];
                const auto [b, vb] = curve[std::size_t(i + 1)];
                scale = va + (vb - va) * (t - a) / (b - a);
            }
        Color tint{1, 1, 1, 1};
        if (m.picture == 8) tint = {0, 0.521569f, 0.513726f, 1};
        if (m.picture == 11) {  // the alien motes' colour ramp
            const float u = std::clamp((t - 0.146f) / 0.854f, 0.0f, 1.0f);
            tint = {0.947f - 0.304f * u, 1 - 0.333f * u, 0.224f * u, 1 - u};
        }
        // the flies' and stink lines' pics move as their textures do
        const int picture = m.picture == 13 ? 13 + std::array{0, 1, 2, 3, 4, 3, 2, 1}[std::size_t(m.age * 5) % 8] : m.picture;
        // the anger marks are drawn that much nearer than they are, or your own head hides them
        Vec3 at = m.at;
        float nearer = 1;
        if (const float far = length(eye_ - m.at); m.picture == 5 && far > 1.3f) {
            at = m.at + (eye_ - m.at) * (0.8f / far);
            nearer = (far - 0.8f) / far;  // and as large as before on the scren
        }
        characters_->draw_sprite(frame_, at, m.size * scale * nearer, picture, tint);
    }
    if (backpack_->is_open() && backpack_->tab() == Backpack::Customize) {
        // cosmetic_menu: its own player at the middle of its own world
        const std::size_t first = frame_.draws.size();
        characters_->draw(frame_, appearance(), preview_anim_, {}, {0, 0, 0}, backpack_->turn() * kPi / 180, {});
        for (std::size_t i = first; i < frame_.draws.size(); ++i) frame_.draws[i].preview = true;
        // the wheel closes in on the heigth the mouse was at
        const float near = 1 / backpack_->zoom();
        const Vec3 aim{0, 0.4f + (backpack_->focus() - 0.4f) * (1 - near), 0};
        const Vec3 eye = aim + Vec3{-1.187f, 0.125f, -2.394f} * near;
        renderer_.set_preview_camera({eye.x, eye.y, eye.z}, {-0.89766f, 0, 0.440689f},
                                     {0.0203589f, 0.998932f, 0.0414699f}, {-0.440218f, 0.0461978f, -0.896702f}, 70);
    }
    draw_showcase();
    backpack_->set_preview(renderer_.preview_texture());
    renderer_.set_actors(frame_.vertices, frame_.indices, frame_.draws, frame_.materials);
}

namespace {

// PlayerData.QUALITY_DATA "mod", and item.gd's size for a sprite
constexpr Color kShowMod[]{{1, 1, 1, 1}, {0.898f, 0.961f, 0.941f, 1}, {0.918f, 0.988f, 0.961f, 1},
                           {0.835f, 0.988f, 0.961f, 1}, {0.988f, 0.941f, 0.835f, 1}, {0.988f, 0.835f, 0.875f, 1}};

}  // namespace

void Game::step_showcase() {
    if (!backpack_->is_open() || backpack_->tab() != Backpack::Inventory) return;
    show_turn_ += 3.14159265f / 180;  // a degree a physics frame
    show_time_ += 1.0f / 60;
    float scale = 1;
    if (const Variant* inventory = saves_.player().find("inventory"))
        for (const Variant& e : inventory->items())
            if (const Variant* own = e.find("ref"); own && own->as_int() == backpack_->shown_ref())
                if (const auto item = saves_.game().items.find(item_id(backpack_->shown_ref()));
                    item != saves_.game().items.end() && item->second.uses_size) {
                    const float size = e.find("size") ? float(e.find("size")->as_real()) : 0;
                    scale = size * (0.07f - std::clamp(size * 0.01f, 0.01f, 0.061f));
                }
    const Vec3 goal{3.4f * scale, 1.6f + 1.5f * scale, 3.4f * scale};
    show_cam_ = show_cam_ + (goal - show_cam_) * 0.1f;
}

void Game::draw_showcase() {
    if (!characters_ || !backpack_->is_open() || backpack_->tab() != Backpack::Inventory) return;
    const std::size_t first = frame_.draws.size();
    const GameData::Item* item = nullptr;
    float size = 0;
    int quality = 0;
    if (const Variant* inventory = saves_.player().find("inventory"))
        for (const Variant& e : inventory->items())
            if (const Variant* own = e.find("ref"); own && own->as_int() == backpack_->shown_ref())
                if (const auto found = saves_.game().items.find(item_id(backpack_->shown_ref()));
                    found != saves_.game().items.end()) {
                    item = &found->second;
                    size = e.find("size") ? float(e.find("size")->as_real()) : 0;
                    quality = e.find("quality") ? std::clamp(int(e.find("quality")->as_int()), 0, 5) : 0;
                }
    const float scale = item && item->uses_size ? size * (0.07f - std::clamp(size * 0.01f, 0.01f, 0.061f)) : 1.0f;
    characters_->draw_podium(frame_, scale < 2.2f ? 1.0f : -0.4f);

    // the camera of the scene: its basis as written there
    const Vec3 right{0.707107f, 0, -0.707107f}, up{-0.241845f, 0.939693f, -0.241845f},
        back{0.664463f, 0.34202f, 0.664463f};
    if (item && !item->icon.empty()) {
        int wide = 0, tall = 0;
        png_size(game_ + item->icon, wide, tall);
        const Vec3 at{0, 1.555f + std::sin(show_time_) * 0.08f * scale, 0};
        characters_->draw_card(frame_, game_ + item->icon, wide, at, show_turn_, scale, kShowMod[quality]);
        if (quality > 0) {
            // the sparkles of its quality, left where they were born (4 s each)
            constexpr int kAmount[]{6, 10, 14, 16, 16}, kPicture[]{23, 23, 23, 24, 25};
            characters_->set_view(right, up, float(SDL_GetTicks()) * 0.001f);
            for (int i = 0; i < kAmount[quality - 1]; ++i) {
                const float life = show_time_ / 4 + float(i) / float(kAmount[quality - 1]);
                const float t = life - std::floor(life);
                std::minstd_rand own(static_cast<unsigned>(int(life) * 7919 + i * 131 + 1));
                auto roll = [&] { return std::uniform_real_distribution<float>(-1, 1)(own); };
                own.discard(4);
                const float born = show_turn_ - t * 4 * 3.14159265f / 3;
                const Vec3 off = Xform::yaw(born, {0, 0, 0}).turn({roll() * 0.8f, roll() * 0.5f, roll() * 0.15f});
                Vec3 way{roll(), roll(), roll()};
                way = way * (1 / std::max(length(way), 0.01f));
                const float grown = t < 0.172f ? t / 0.172f : t < 0.756f ? 1 : (1 - t) / 0.244f;
                characters_->draw_sprite(frame_, at + (off + way * (0.04f * t * 4)) * scale, 0.04f * grown * scale,
                                         kPicture[quality - 1]);
            }
            characters_->set_view(right_, up_, float(SDL_GetTicks()) * 0.001f);
        }
    }
    for (std::size_t i = first; i < frame_.draws.size(); ++i) frame_.draws[i].preview = true;
    renderer_.set_preview_camera({show_cam_.x, show_cam_.y, show_cam_.z}, {right.x, right.y, right.z},
                                 {up.x, up.y, up.z}, {back.x, back.y, back.z}, 25, backpack_->show_aspect());
}

bool Game::project(Vec3 p, float& x, float& y) const {
    const Vec3 d = p - eye_;
    const float depth = -dot(d, back_);
    if (depth < 0.1f) return false;
    const float f = height_ / 2 / std::tan(fov_ * kPi / 360);
    x = width_ / 2 + dot(d, right_) * f / depth;
    y = height_ / 2 - dot(d, up_) * f / depth;
    return true;
}

void Game::text(std::vector<Quad>& out, const std::string& s, float x, float y, Color color, bool centred) const {
    if (centred) x -= font_->width(s) / 2;
    font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), color);
}

void Game::overlay(std::vector<Quad>& out) {
    if (!overlay_) return;
    if (!overlay_font_ || overlay_scale_ != scale_)
        overlay_font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/coolvetica rg.otf", 24, 0, scale_),
        overlay_scale_ = scale_;
    float sum = 0, worst = 0;
    for (const float ms : frame_ms_) sum += ms, worst = std::max(worst, ms);
    const float mean = sum / float(frame_ms_.size());
    std::vector<std::string> lines;
    char text[160];
    auto line = [&](const char* format, auto... values) {
        std::snprintf(text, sizeof text, format, values...);
        lines.emplace_back(text);
    };
    line("%.0f fps   %.1f ms (worst %.1f)", double(mean > 0 ? 1000 / mean : 0), double(mean), double(worst));
    const Renderer::Stats drawn = renderer_.stats();
    line("map: %u of %u batches, %u k triangles", drawn.drawn, drawn.batches, drawn.triangles / 1000);
    line("moving: %zu triangles, %zu draws", frame_.indices.size() / 3, frame_.draws.size());
    line("threads %u   sound %.1f MB", Jobs::shared().threads(), double(audio_.memory()) / 1048576);
    const Session::Stats net = session_.stats();
    line("%s, %d connected   ping %d ms", session_.hosting() ? "hosting" : predicting() ? "joined" : "offline", net.peers,
         net.ping);
    line("in %.1f KB/s   out %.1f KB/s   loss %.0f%%", double(net.in_kb), double(net.out_kb), double(net.loss) * 100);
    if (predicting()) {
        line("server authority: predicting, %zu inputs unanswered", history_.size());
        line("rollbacks %u   last %.2f m, %u replayed", corrections_, double(corrected_by_), replayed_);
    } else {
        line("server authority: %s", session_.hosting() ? "this game is the referee" : "none (offline)");
    }
    line("at %.1f %.1f %.1f  %s", double(body_.position.x), double(body_.position.y), double(body_.position.z),
         zone_.c_str());
    // what the world has out just now, and how far off
    for (const Spot& s : spots_)
        if (s.kind == SpotKind::Meteor || s.kind == SpotKind::Portal)
            line("%s %.0f m away", s.kind == SpotKind::Meteor ? "meteor" : "void portal",
                 double(length(s.at - body_.position)));
    float widest = 0;
    for (const std::string& l : lines) widest = std::max(widest, overlay_font_->width(l));
    const float step = overlay_font_->height() + 2, left = 12, top = 250;
    out.push_back(box_quad({left - 8, top - 6, widest + 16, step * float(lines.size()) + 12}, scale_,
                           {0.02f, 0.04f, 0.08f, 0.75f}, 10));
    for (std::size_t i = 0; i < lines.size(); ++i)
        overlay_font_->draw(out, lines[i], std::round(left * scale_), std::round((top + step * float(i)) * scale_),
                            {1, 0.933f, 0.835f, 1});
}

void Game::draw(std::vector<Quad>& out) {
    if (!active_) return;
    out.push_back({world_, 0, 0, width_ * scale_, height_ * scale_, {1, 1, 1, 1}});
    if (!paused_) labels(out);
    auto box = [&](Rect r, Color c, float radius = 16) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto panel = [&](const std::string& s, float x, float y) {
        const float w = font_->width(s) + 32;
        box({x - w / 2, y, w, font_->height() + 16}, kCream);
        text(out, s, x, y + 8, kBrown, true);
    };

    // help signs speak when you stand near them
    for (const Sign& sign : level_.signs) {
        float x = 0, y = 0;
        if (length(sign.position - body_.position) > 5 || !project(sign.position + Vec3{0, 1.6f, 0}, x, y)) continue;
        float wide = 0;
        for (const std::string& line : sign.lines) wide = std::max(wide, font_->width(line));
        const float row = font_->height() + 2, tall = row * float(sign.lines.size());
        const std::size_t first = out.size();
        box({x - wide / 2 - 16, y - tall - 8, wide + 32, tall + 16}, kCream);
        for (std::size_t i = 0; i < sign.lines.size(); ++i)
            text(out, sign.lines[i], x, y - tall + row * float(i), kGreen, true);
        const Color light = lit(sign.position + Vec3{0, 1.6f, 0});
        for (std::size_t q = first; q < out.size(); ++q) {
            out[q].world = true;  // a card in the 3D view
            out[q].tint = {out[q].tint.r * light.r, out[q].tint.g * light.g, out[q].tint.b * light.b, out[q].tint.a};
        }
    }
    if (!requests_.empty() && !paused_)
        panel(requests_.front().second + " wants to join.  Y: accept   N: deny", width_ / 2, height_ / 2 - 200);
    if (!paused_) {  // the pause menu has the scren to itself
        HudState state;
        state.prompt = prompt();
        state.touch = touch_ != nullptr;

        const std::int64_t shown = equip_timer_ > 0 ? next_ref_ : held_ref_;
        // inventory_item.gd _equip_update: an empty slot is never raised
        state.equipped = -1;
        if (const Variant* hotbar = saves_.player().find("hotbar"))
            for (const auto& [key, value] : hotbar->pairs())
                if (shown != 0 && value.as_int() == shown) state.equipped = int(key.as_int());
        for (const Note& n : notes_) state.notes.push_back({n.text, n.life, n.bad});
        state.chat = &chat_;
        state.chat_alpha = chat_alpha_;
        state.panel_alpha = panel_alpha_;
        state.typing = typing_;
        if (state_ == State::Waiting || state_ == State::Bite) {
            state.help = "hold to reel (SPRINT reels quicker)";
        } else if (const auto held = saves_.game().items.find(held_ref_ != 0 || rod_out_ ? item_id(held_ref_) : "");
                   held != saves_.game().items.end()) {
            state.help = held->second.help_text;
        }
        state.hidden = hidden_ || guitar_->is_open() || ticket_->is_open() || labeler_->is_open() || bait_->is_open() || backpack_->is_open() || state_ == State::Show;
        state.typed = typed_;
        // held for the camera, the mouse is caught: it points at nothing
        if (secondary_ || wants_mouse_capture()) state.mouse_x = state.mouse_y = -1;
        auto effect = [&](int ticks, int icon, const char* name, const char* what, bool brief = false) {
            if (ticks > 0) state.effects.push_back({icon, name, what, ticks / 3600, brief || ticks < 3600});
        };
        if (brew_.speed > 2) effect(brew_.boost, 8, "EXTREME Speed Boost", "Gain EXTREME bonus sprint speed.");
        else if (brew_.speed > 1) effect(brew_.boost, 1, "Speed Boost", "Gain bonus sprint speed.");
        if (brew_.xp > 1)
            effect(brew_.catching, 3, "Catch Boost DELUXE",
                   "On catch, gain a bonus 25% rank experience, and gain bonus catchrate and reel speed.");
        else if (brew_.gold_part > 0)
            effect(brew_.catching, 3, "Catch Boost ULTRA",
                   "On catch, gain up to a bonus 25% of it's value as bonus cash, and gain bonus catchrate and reel speed.");
        else
            effect(brew_.catching, 2, "Catcher's Luck",
                   "On catch, gain a bonus $1-10, and gain bonus catchrate and reel speed.");
        constexpr struct { int icon; const char *name, *what; } kDrunk[]{
            {4, "Buzzed...", "Feeling alright!"}, {5, "Drunk", "Really feelin' it!"},
            {6, "Hammered", "REALLY feeling it!"}, {11, "Fucked Up", "ok maybe take it a back a notch buddy..."}};
        if (const int tier = drunk_tier()) effect(brew_.drunk, kDrunk[tier - 1].icon, kDrunk[tier - 1].name, kDrunk[tier - 1].what);
        if (torch_lit_) effect(torch_charge(), -1, "Flashlight", "Battery remaining.");
        if (lantern_carried()) effect(int(lantern_oil(held_ref_)), -2, "Lantern", "Oil remaining.");
        if (brew_.jump > 3) effect(brew_.bounce, 10, "Jump and Dive MUCH further!", "Super Jump Boost", true);
        else if (brew_.jump > 1) effect(brew_.bounce, 9, "Jump and Dive much further!", "Jump Boost", true);
        // what the props menu lies over is not there to be pointed at
        const bool covered = prop_y_ <= 590 && prop_panel().contains(mouse_x_ / scale_, mouse_y_ / scale_);
        if (!secondary_ && !right_held_ && !wants_mouse_capture() && !covered)
            state.mouse_x = mouse_x_ / scale_, state.mouse_y = mouse_y_ / scale_;
        else
            state.mouse_x = state.mouse_y = -1;
        hud_->set_scale(scale_);
        state.notes_lower = touch_ != nullptr && rank_popup_->showing();
        hud_->chat_away(touch_ && (state_ == State::Reeling || backpack_->is_open() || shop_->is_open() || bait_->is_open() || labeler_->is_open()));
        if (touch_) state.help.clear();  // it names a mouse and keys, under the buttons
        hud_->draw(out, state, saves_.player(), saves_.game(), width_, height_);
        if (touch_) {
            // it is measured by the screen's width, which on a phone stretches the badge
            const float wide = std::min(width_, height_ * 16 / 9);
            const std::size_t from = out.size();
            rank_popup_->draw(out, wide, height_, scale_);
            // beside the chat, while that is out
            const float across = (width_ - wide) / 2 + (hud_->chat_out() ? 120.0f : 0.0f);
            for (std::size_t i = from; i < out.size(); ++i) out[i].x += across * scale_;
        } else {
            rank_popup_->draw(out, width_, height_, scale_);
        }
        if (touch_) {
            touch_frame();
            touch_->set_scale(scale_);
            touch_->draw(out, width_, height_);
        }
    }
    const float mx = mouse_x_ / scale_, my = mouse_y_ / scale_;
    // questboard_popup.gd: up while any quest is complete, bobbing 6 pixels
    bool ready = false;
    if (const Variant* quests = saves_.player().find("quests"))
        for (const auto& [id, q] : quests->pairs()) {
            const Variant *progress = q.find("progress"), *goal = q.find("goal_amt");
            ready = ready || (progress && goal && progress->as_int() >= goal->as_int());
        }
    for (const Level::Popup& p : level_.popups) {
        float x = 0, y = 0;
        const Vec3 at = p.at + Vec3{0, std::sin(float(SDL_GetTicks()) * 0.005f) * 6 * p.pixel, 0};
        const float depth = -dot(at - eye_, back_);
        if (!ready || depth < 0.5f || !project(at, x, y)) continue;
        auto found = icons_.find("alert");
        if (found == icons_.end())
            found = icons_.emplace("alert", renderer_.load_png(game_ + "Assets/Textures/catchpopup.png")).first;
        int iw = 0, ih = 0;
        png_size(game_ + "Assets/Textures/catchpopup.png", iw, ih);
        const float f = height_ / 2 / std::tan(fov_ * kPi / 360) / depth * p.pixel;
        out.push_back(box_quad(found->second, {x - float(iw) * f / 2, y - float(ih) * f / 2, float(iw) * f, float(ih) * f}, scale_));
        out.back().world = true;
        out.back().tint = lit(at);
    }
    if (state_ == State::Bite) {
        float x = 0, y = 0;
        if (project(body_.position + Vec3{0, 1.6f, 0}, x, y)) {
            auto found = icons_.find("alert");
            if (found == icons_.end())
                found = icons_.emplace("alert", renderer_.load_png(game_ + "Assets/Textures/catchpopup.png")).first;
            const float side = height_ / 2 / std::tan(fov_ * kPi / 360) / std::max(reach_, 1.0f);
            out.push_back(box_quad(found->second, {x - side / 2, y - side / 2, side, side}, scale_));
        }
    }
    // what was laid out in a window's width is moved to the middle
    const float wide = window_width(), side = (width_ - wide) / 2;
    auto centre = [&](std::size_t from) {
        if (side <= 0) return;
        for (std::size_t i = from; i < out.size(); ++i) {
            Quad& q = out[i];
            if (q.x <= 0.5f && q.w >= wide * scale_ - 1) q.w = width_ * scale_;
            else q.x += side * scale_;
            if (q.clip_w > 0) q.clip_x += side * scale_;
        }
    };
    if (story_alpha_ > 0.02f && !story_.empty()) {
        hud_->set_scale(scale_);
        const std::size_t first = out.size();
        hud_->dialogue(out, story_, story_shown_, wide, height_);
        centre(first);
        for (std::size_t i = first; i < out.size(); ++i) out[i].tint.a *= story_alpha_, out[i].border.a *= story_alpha_;
    }
    {
        const std::size_t first = out.size();
        backpack_->set_scale(scale_);
        backpack_->set_ahead(accumulator_);
        backpack_->set_roster(roster());
        // cosmetic_button.gd: a swish on coming over one, and it is no longer new
        if (backpack_->hover(window_x(mx), my, saves_.player(), saves_.game(), wide, height_))
            sound(sfxSwish, -8, std::uniform_real_distribution<float>(1 / 1.02f, 1.02f)(random_));
        // no tooltips while the right buton is down
        backpack_->draw(out, saves_.player(), saves_.game(), right_held_ ? -1 : window_x(mx), right_held_ ? -1 : my, wide,
                        height_);
        if (backpack_->is_open() && backpack_->tab() == Backpack::Letters) {
            letters_->set_scale(scale_);
            letters_->set_people(recipients());
            letters_->draw(out, saves_.player(), saves_.game(), window_x(mx), my, wide, height_);
        } else {
            letters_->shut();
        }
        centre(first);
    }
    if (!paused_) draw_props(out), draw_skate(out), draw_bin(out);
    // the microphone, beside the hotbar (a phone has its button)
    if (mic_shown()) {
        const Rect r = mic_button();
        const bool over = mic_held_ || (!wants_mouse_capture() && r.contains(mouse_x_ / scale_, mouse_y_ / scale_));
        const float grow = over ? 4.0f : 0.0f;
        out.push_back(box_quad(r.grown(grow, grow), scale_, kCream, 32));
        out.push_back(box_quad(r.grown(grow - 5, grow - 5), scale_, mic_held_ ? kOlive : kGreen, 28));
        draw_mic(out, scale_, r.x + r.w / 2, r.y + r.h / 2, over ? 36.0f : 32.0f, !mic_live());
    }
    if (wheel_fade_ > 0.02f && !paused_) {
        const float side = 0.6f * (height_ - 24) * (0.6f + 0.4f * wheel_fade_), cell = (side - 8) / 3;
        const float x0 = width_ / 2 - side / 2, y0 = height_ / 2 - side / 2;
        const int over = wheel_cell();
        for (int i = 0; i < 9; ++i) {
            const Rect r{x0 + float(i % 3) * (cell + 4), y0 + float(i / 3) * (cell + 4), cell, cell};
            const Color lit = i == over ? Color{1, 1, 1, 1} : rgb(0.729f, 0.627f, 0.498f);
            Color fill = kCream;
            fill.r *= lit.r, fill.g *= lit.g, fill.b *= lit.b, fill.a = wheel_fade_;
            out.push_back(box_quad(r, scale_, fill, 32));
            if (i == 4) continue;
            const std::string path = std::string("Assets/Textures/UI/ui_buttons") + kEmotes[i].icon + ".png";
            auto found = wheel_art_.find(path);
            if (found == wheel_art_.end()) found = wheel_art_.emplace(path, renderer_.load_png(game_ + path)).first;
            Quad icon = box_quad(found->second, r.inset(12), scale_);
            icon.tint = {lit.r, lit.g, lit.b, wheel_fade_};
            out.push_back(icon);
        }
    }
    bait_->set_scale(scale_ * bait_zoom());
    bait_->set_ahead(accumulator_);
    bait_->draw(out, saves_.player(), mx / bait_zoom(), my / bait_zoom(), width_ / bait_zoom(), height_ / bait_zoom());
    const float zoom = shop_zoom();
    shop_->set_scale(scale_ * zoom);
    shop_->motion(shop_x(mouse_x_ / scale_), shop_y(mouse_y_ / scale_));
    std::size_t first = out.size();
    if (touch_) {
        // laid out on its own screen, then set where shop_x and shop_y say
        shop_->draw(out, saves_.player(), saves_.game(), 1920 * scale_ * zoom, 1080 * scale_ * zoom);
        const float ox = (width_ / 2 - 957 * zoom) * scale_, oy = (height_ / 2 - 430 * zoom) * scale_;
        for (std::size_t i = first; i < out.size(); ++i) {
            out[i].x += ox, out[i].y += oy;
            if (out[i].clip_w > 0) out[i].clip_x += ox, out[i].clip_y += oy;
        }
    } else {
        shop_->draw(out, saves_.player(), saves_.game(), width_ * scale_, height_ * scale_);
    }
    reel_screen_->set_scale(scale_);
    reel_screen_->set_smooth(options_.choice[kReelBars] == 1);
    reel_screen_->draw(out, scale_, touch_ ? 1.35f : 1.0f);
    if (paused_) {
        pause_->set_scale(scale_);
        pause_->motion(mouse_x_ / scale_, mouse_y_ / scale_, width_, height_);
        pause_->draw(out, width_, height_, scale_);
    }
    guitar_->draw(out, scale_);
    first = out.size();
    labeler_->draw(out, saves_.player(), saves_.game(), window_x(mouse_x_ / scale_), mouse_y_ / scale_, wide, height_, scale_);
    centre(first);
    ticket_->draw(out, width_, height_, scale_);
    doors_.draw(out, width_ * scale_, height_ * scale_);
    overlay(out);
}

}  // namespace chicago
