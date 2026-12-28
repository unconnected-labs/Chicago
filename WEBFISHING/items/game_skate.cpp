// riding a skateboard: Lez.SkateFishing's main.gd
#include <cmath>

#include "game/game_internal.hpp"
#include "player/skate_anim.hpp"

namespace chicago {
namespace {

constexpr float kDegree = 3.14159265f / 180;
// a quad scaled about a point of the scren
void stretch(Quad& q, float x, float y, float sx, float sy) {
    q.x = x + (q.x - x) * sx, q.y = y + (q.y - y) * sy;
    q.w *= sx, q.h *= sy;
}
bool tricky(SkateMove m) { return m >= SkateMove::Kickflip || m == SkateMove::Manual; }
bool walling(SkateMove m) { return m == SkateMove::WallLeft || m == SkateMove::WallRight; }

}  // namespace

void Game::give_free_looks() {
    Variant* list = saves_.player().find("cosmetics_unlocked");
    if (!list) return;
    // rank 50 used to skip its title
    if (const Variant* level = saves_.player().find("level"); level && level->as_int() >= 50) unlock_cosmetic(saves_.player(), "title_rank_50");
    for (const char* id : {"pcolor_twi_cream", "scolor_twi_cream", "pattern_siamese", "pattern_wireframe"}) {
        bool had = false;
        for (const Variant& e : list->items()) had |= e.as_string() == id;
        if (!had) list->items().emplace_back(id);
    }
}

void Game::load_skate() {
    constexpr struct { const char* file; bool loop; } kSounds[]{
        {"roll.ogg", true},   {"hop.ogg", false},   {"hop2.ogg", false}, {"land.ogg", false}, {"land2.ogg", false},
        {"fall.ogg", false},  {"grind.ogg", true},  {"fire.ogg", true},  {"combo.wav", false}, {"stick.wav", false},
        {"flub.wav", false},  {"boost.wav", false}, {"super.wav", false}};
    static_assert(std::size(kSounds) == kSkateSounds);
    for (int i = 0; i < kSkateSounds; ++i)
        skate_sounds_[std::size_t(i)] =
            audio_.load(game_ + "engine/assets/mods/skate_" + kSounds[i].file, kSounds[i].loop);
}

void Game::skate_sound(SkateSound which, float volume_db, float pitch, float pan) {
    audio_.play(skate_sounds_[which], volume_db, Audio::kSfx, pitch, pan);
}

void Game::toggle_skate(int board) {
    if (skate_.board >= 0) return stop_skate(false);
    if (state_ != State::Walking || (diving_ && body_.on_floor) || input_.sitting) return;
    skate_ = {};
    skate_.board = board;
    input_.emote.clear();
    if (body_.on_floor) return skate_move(SkateMove::StepOn);
    // in the air: they swing the board down under their own feet
    diving_ = input_.diving = false;
    skate_move(SkateMove::Mount);
    skate_.jumped = skate_.combo = skate_.trick_pending = true;
    skate_sound(kSkateHop, -6);
}

// off the board, `fall` throws the rider
void Game::stop_skate(bool fall) {
    if (skate_.board < 0) return;
    skate_.board = -1;
    input_.skating = false;  // or the riding stance stays over whatever is next
    for (const SkateSound loop : {kSkateRoll, kSkateGrind, kSkateFire}) audio_.loop(skate_sounds_[loop], 0, false);
    if (fall) {
        skate_.thrown = true;  // the next tick trips them
        skate_sound(kSkateFall, -4);
        utter(voice_kind());
    }
}

// the keys, or a phones or controllers thumb stick pushed that way
bool Game::skate_way(const char* action, float right, float down) const {
    if (held(action) || pad_x_ * right + pad_y_ * down > 0.5f) return true;
    if (!touch_) return false;
    float x = 0, y = 0;
    touch_->stick(x, y);
    return x * right + y * down > 0.5f;
}

// what the keys mean on a board, before the tick is taken
void Game::skate_input(MoveInput& asked, bool can) {
    if (skate_.thrown) {
        skate_.thrown = false;
        asked.flags |= MoveInput::kTripping;
    }
    if (skate_.board < 0) return;
    // put it away, sit down or go into a menu, and the ride is over
    const std::string held_now = held_ref_ ? item_id(held_ref_) : std::string();
    if (board_of(held_now) != skate_.board || state_ != State::Walking || in_menu() || input_.sitting || drowning_ ||
        diving_)
        return stop_skate(false);
    if (!can) return;  // paused or typing: stood still on it
    // turning gathers, up to 170 degrees a second
    const float want = mover_.rail >= 0 || skate_.manual ? 0.0f
                       : skate_way("move_left", -1, 0)   ? 2.8f * kDegree
                       : skate_way("move_right", 1, 0)   ? -2.8f * kDegree
                                                         : 0.0f;
    skate_.turn += (want - skate_.turn) * 0.3f;
    yaw_ += skate_.turn, camera_yaw_ += skate_.turn;
    asked.flags &= ~unsigned(MoveInput::kSprinting | MoveInput::kSneaking | MoveInput::kWalking);
    asked.flags |= MoveInput::kSkating;
    asked.dx = 0, asked.yaw = yaw_;
    asked.dz = 0;  // nothing pushes it or brakes it
}

// the next of the board's animations
void Game::skate_move(SkateMove move) {
    if (skate_.pose.move == move) return;
    skate_.pose.move = move;
    skate_.pose.since = 0;
    ++skate_.count;
}

void Game::skate_end_combo() {
    Skate& s = skate_;
    if (!s.combo && s.score == 0) return;
    s.shown = 180, s.last = s.score, s.last_mult = s.mult;
    s.score = 0, s.mult = 1, s.combo = s.trick_pending = false;
}

void Game::skate_after(const MoveInput& asked, const Moved& moved) {
    Skate& s = skate_;
    skate_effects();
    if (s.shown > 0) --s.shown;
    if (s.board < 0) return;
    input_.emote.clear();
    wheel_ = false;
    // a rail points the rider along it, and so does a ridden wall
    if (mover_.rail >= 0 || (mover_.wall != 0 && std::hypot(mover_.walk.x, mover_.walk.z) > 1)) {
        const float want = std::atan2(-mover_.walk.x, -mover_.walk.z);
        const float turn = std::remainder(want - yaw_, 6.2831853f) * 0.25f;
        yaw_ += turn, camera_yaw_ += turn;
    }
    if (moved.bumped) {  // into a wall: off the board
        skate_end_combo();
        stop_skate(true);
        return;
    }
    if (moved.landed) s.squash = 0.7f;
    s.squash = std::max(s.squash - 0.05f, 0.0f);
    s.pose.squash = s.squash;
    // thrown by a glove: off the board
    if (length(mover_.launch) > 0.01f) {
        skate_end_combo();
        stop_skate(false);
        skate_sound(kSkateFall, -4);
        return;
    }
    const bool rolling = asked.flags & MoveInput::kSkating;
    const bool floor = body_.on_floor;
    s.pose.since += kStep;
    const bool creep = held("move_sneak") || (touch_ && touch_->sneaking());
    const bool crept = creep && !s.crept;
    s.crept = creep;
    s.pose.lean += ((rolling && skate_way("move_left", -1, 0)    ? 5 * kDegree
                     : rolling && skate_way("move_right", 1, 0) ? -5 * kDegree
                                                                : 0.0f) -
                    s.pose.lean) *
                   0.2f;

    const bool wall_jump = moved.jumped && s.walled;
    if (moved.jumped && !wall_jump) {
        // left and right pick the trick
        constexpr SkateMove kTurns[]{SkateMove::Kickflip, SkateMove::Manual /* an ollie */, SkateMove::Laser};
        const SkateMove trick = skate_way("move_left", -1, 0)   ? SkateMove::Spin
                                : skate_way("move_right", 1, 0) ? SkateMove::Heelflip
                                                                : kTurns[s.tricks++ % 3];
        s.manual = false;
        s.pose.move = SkateMove::Roll;  // the same trick twice plays twice
        skate_move(trick);
        s.airframes = 0, s.stick = -1;
        s.trick_pending = s.combo = true;
        skate_sound(random_() % 2 ? kSkateHop : kSkateHop2, -6);
        if (body_.velocity.y > 20) skate_sound(kSkateSuper, -6);
    } else if (wall_jump) {
        s.airframes = 0;
        s.trick_pending = s.combo = true;
        skate_move(SkateMove::Spin);
        skate_sound(kSkateHop, -6);
    }
    if (moved.bounced >= 0) {  // a mushroom: the big one
        s.pose.move = SkateMove::Roll;
        skate_move(SkateMove::BigAir);
        s.airframes = 0, s.stick = -1, s.grace = 0;
        s.manual = false;
        s.popped = s.trick_pending = s.combo = true;
        skate_sound(kSkateSuper, -6);
    }
    if (!floor && mover_.jumped) {
        ++s.airframes;
        s.score += s.mult * 10;
        s.combo = true;
        // sneak just before the board comes down to stick the landing
        if (crept && s.stick < 0) s.stick = 0;
        else if (s.stick >= 0) ++s.stick;
    }
    s.pose.air = !floor && mover_.jumped ? float(s.airframes) * kStep : -1;

    // wall riding
    if (mover_.wall != 0) skate_move(mover_.wall > 0 ? SkateMove::WallRight : SkateMove::WallLeft);
    else if (walling(s.pose.move) && !floor) skate_move(SkateMove::Roll);

    // back on the wheels: no trick's turn is left on the board
    const bool stepping = s.pose.move == SkateMove::StepOn && s.pose.since < kMountTime;
    // the deck slaps the ground as they put it down
    if (stepping && s.pose.since > 0.2f && s.pose.since <= 0.2f + kStep) skate_sound(kSkateLand, -6);
    if (floor && !mover_.jumped && !moved.jumped && !s.manual && !mover_.grinding && !stepping && s.pose.move != SkateMove::Roll &&
        !s.jumped && !s.grinding)
        skate_move(SkateMove::Roll);
    const bool came_down = moved.landed && s.jumped;
    const bool started = mover_.grinding && !s.grinding;
    const bool left_rail = s.grinding && !mover_.grinding && floor;
    if (came_down && s.airframes > 3) {
        skate_sound(moved.fall < -10 ? kSkateLand2 : kSkateLand, -5);
        if (s.stick >= 0) {
            const bool good = s.stick < 9;
            if (good) s.score += 50 * s.mult;
            skate_sound(good ? kSkateStick : kSkateFlub, -8, good ? 2.5f : 1.0f);
            s.ring_land = 0, s.ring_good = good;
        }
    }
    const bool caught = mover_.wall != 0 && !s.walled;
    s.walled = mover_.wall != 0;
    if ((came_down || started || caught) && s.trick_pending) {
        s.score += s.mult * 500;
        constexpr float kPitch[]{0.6f, 0.67f, 0.7f, 0.8f, 0.9f, 0.95f, 1.05f, 1.2f};
        skate_sound(kSkateCombo, -8, kPitch[std::clamp(s.mult, 1, 8) - 1]);
        ++s.mult;
        s.trick_pending = false;
        s.ring_hit = 0;
    }
    if (mover_.grinding && floor) skate_move(SkateMove::GrindSide);
    if (floor && (came_down || left_rail)) s.stick = -1, s.airframes = 0;
    // down off a mushroom it is a manual or a slip
    bool carried = false;
    if (started) s.popped = false, s.grace = 0;
    if (s.popped && came_down && !mover_.grinding) {
        s.popped = false, carried = true;
        s.grace = 9;
        if (sprinting()) s.let_go = true;
    }
    if (floor && !mover_.grinding && (came_down || left_rail)) {
        if (!carried) skate_end_combo();
        skate_move(SkateMove::Roll);
    }
    if (mover_.grinding || mover_.wall != 0) s.score += s.mult * 15;
    s.jumped = mover_.jumped;
    s.grinding = mover_.grinding;

    // sprint lifts into a manual for as long as it is held
    if (!sprinting()) s.let_go = true;
    if (rolling && sprinting() && s.let_go && floor && !mover_.jumped && !mover_.grinding &&
        s.pose.move == SkateMove::Roll) {
        skate_move(SkateMove::Manual);
        s.manual = true, s.let_go = false;
        s.pose.teeter = random_() % 2 ? 0.08f : -0.08f, s.sway = 0;
        s.grace = 0;
    }
    if (s.grace > 0 && --s.grace == 0) {
        s.score = 0, s.mult = 1, s.combo = s.trick_pending = false;
        stop_skate(true);
        return;
    }
    if (s.manual && (mover_.grinding || !floor)) s.manual = false;
    if (s.manual && !sprinting()) {
        s.manual = false;
        skate_move(SkateMove::Roll);
        skate_end_combo();
    }
    if (s.manual) {
        // the needle drifts further the further it is out
        s.sway += s.pose.teeter * 0.0007f + std::uniform_real_distribution<float>(-0.0008f, 0.0008f)(random_);
        if (skate_way("move_left", -1, 0)) s.sway -= 0.0022f;
        if (skate_way("move_right", 1, 0)) s.sway += 0.0022f;
        s.sway *= 0.94f;
        s.pose.teeter += s.sway;
        s.score += s.mult * 5, s.combo = true;
        if (std::abs(s.pose.teeter) >= 1) {
            // lost it: the run is gone, the rider stays on
            s.manual = false;
            s.score = 0, s.mult = 1, s.combo = s.trick_pending = false;
            skate_move(SkateMove::Roll);
            skate_sound(kSkateFlub, -6);
            s.squash = 0.8f;
        }
    }
    if (!s.manual) s.pose.teeter = 0;
    skate_ease(s.pose);
    if (mover_.boost > s.boost + 1) skate_sound(kSkateBoost, -6);
    s.boost = mover_.boost;
    // the wheels sound as fast as they turn
    const float pace = std::clamp((mover_.speed + mover_.boost) / kSkateTop, 0.0f, 1.5f);
    audio_.loop(skate_sounds_[kSkateRoll], -18 + 11 * std::min(pace, 1.0f), rolling && floor && !mover_.grinding,
                0.55f + 0.8f * pace);
    audio_.loop(skate_sounds_[kSkateGrind], -6, rolling && ((mover_.grinding && floor) || mover_.wall != 0),
                0.75f + 0.35f * pace);
    audio_.loop(skate_sounds_[kSkateFire], -16, rolling && s.combo && s.mult > 1);
}

// sparks off a grind, the dust of a boost, a combo's flames and the rings
void Game::skate_effects() {
    Skate& s = skate_;
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    for (Spark& p : sparks_) {
        p.age += kStep;
        p.at = p.at + p.speed * kStep;
        p.speed.y += p.pull * kStep;
    }
    std::erase_if(sparks_, [](const Spark& p) { return p.age >= p.life; });
    if (s.ring_hit >= 0 && (s.ring_hit += kStep) > 0.333f) s.ring_hit = -1;
    if (s.ring_land >= 0 && (s.ring_land += kStep) > 0.133f) s.ring_land = -1;
    auto rider = [&](Vec3 at, const SkatePose& pose, float yaw, int mult) {
        const Vec3 ahead{-std::sin(yaw), 0, -std::cos(yaw)};
        const Vec3 under = at - Vec3{0, kFeet - 0.08f, 0};
        if (pose.move == SkateMove::GrindSide || walling(pose.move))
            for (int i = 0; i < 2 && sparks_.size() < 300; ++i)
                sparks_.push_back({under + ahead * roll(-0.3f, 0.3f),
                                   Vec3{roll(-1.5f, 1.5f), roll(0.5f, 2.5f), roll(-1.5f, 1.5f)} - ahead * 2.0f, -9, 0,
                                   roll(0.2f, 0.45f), 0.05f, {1.0f, roll(0.6f, 0.9f), 0.2f, 1}});
        if (mult > 1 && sparks_.size() < 300 && random_() % 3 == 0)
            sparks_.push_back({at + Vec3{roll(-0.35f, 0.35f), 1.55f, roll(-0.35f, 0.35f)}, {0, roll(0.4f, 1.0f), 0},
                               0.5f, 0, roll(0.3f, 0.6f), 0.02f + 0.015f * float(std::min(mult, 8)),
                               {1.0f, roll(0.35f, 0.7f), 0.1f, 1}});
    };
    if (s.board >= 0) rider(body_.position, s.pose, yaw_, s.shown > 0 || s.combo ? s.mult : 1);
    for (const auto& [id, r] : others_)
        if (r.board >= 0 && r.placed && r.zone == zone_) rider(r.position, r.pose, r.yaw, 1);
}

// another rider's state has come in: what they did since is heard from here
void Game::skate_heard(Remote& r, int board, int move, int flags) {
    const float far = length(r.position - body_.position);
    const bool near = r.placed && r.zone == zone_ && far < 30;
    const float db = -6 - 20 * std::log10(std::max(far / 3.0f, 1.0f));
    const bool air = flags & 1;
    const float side = pan(r.position);
    if (board < 0) {
        r.board = -1, r.pose = {}, r.input.skating = false;
        return;
    }
    if (r.board < 0 && near) skate_sound(kSkateLand, db, 1, side);
    r.board = board, r.input.skating = true;
    const int count = move / 16;
    const SkateMove now = SkateMove(std::clamp(move % 16, 0, int(SkateMove::StepOn)));
    if (count != r.count || now != r.pose.move) {
        if (near && tricky(now) && air) skate_sound(random_() % 2 ? kSkateHop : kSkateHop2, db, 1, side);
        r.count = count, r.pose.move = now, r.pose.since = 0;
    }
    if (r.pose.air >= 0 && !air && near) skate_sound(kSkateLand, db, 1, side);
    if (!air) r.pose.air = -1;
    else if (r.pose.air < 0) r.pose.air = 0;
}

// the nearest rider grinding is heard, if not oneself
void Game::skate_noises() {
    if (skate_.board >= 0) return;
    float nearest = 30, side = 0;
    for (const auto& [id, r] : others_)
        if (r.board >= 0 && r.placed && r.zone == zone_ &&
            (r.pose.move == SkateMove::GrindSide || walling(r.pose.move)))
            if (const float far = length(r.position - body_.position); far < nearest) nearest = far, side = pan(r.position);
    audio_.loop(skate_sounds_[kSkateGrind], -6 - 20 * std::log10(std::max(nearest / 3.0f, 1.0f)), nearest < 30, 1,
                Audio::kSfx, side);
}

void Game::draw_sparks(FrameMesh& out) const {
    for (const Spark& p : sparks_)
        characters_->draw_sprite(out, p.at, p.size * (1 - p.age / p.life * 0.6f), -1, p.tint);
    const Skate& s = skate_;
    if (s.board < 0) return;
    const Vec3 under = body_.position - Vec3{0, kFeet - 0.05f, 0};
    if (s.ring_hit >= 0) {
        // goodLandingCircle and circle: orange for a combo, blue or red for a landing
        const float u = s.ring_hit / 0.333f;
        characters_->draw_ring(out, under, 0.5f + 0.5f * std::min(u * 4, 1.0f), u * 3.14159265f,
                               {0.914f, 0.518f, 0.192f, 0.78f * (1 - u)});
    }
    if (s.ring_land >= 0) {
        const float u = s.ring_land / 0.133f;
        characters_->draw_ring(out, under + Vec3{0, 0.02f, 0}, 0.5f + 0.25f * u, 0,
                               s.ring_good ? Color{0.075f, 0.922f, 0.933f, 0.78f * (1 - u)}
                                           : Color{1, 0, 0, 0.78f * (1 - u)});
    }
}

// the combo, on the screen above the hotbar where no name tag is in its way
void Game::draw_skate(std::vector<Quad>& out) {
    const Skate& s = skate_;
    if (s.board >= 0 && s.manual && !in_menu()) {
        const float w = 260, h = 18, x = width_ / 2 - w / 2, y = height_ * 0.63f;
        out.push_back(box_quad({x - 4, y - 4, w + 8, h + 8}, scale_, kBrown, 10));
        out.push_back(box_quad({x, y, w, h}, scale_, {0.75f, 0.25f, 0.2f, 1}, 8));
        out.push_back(box_quad({x + w * 0.2f, y, w * 0.6f, h}, scale_, {0.85f, 0.65f, 0.2f, 1}, 0));
        out.push_back(box_quad({x + w * 0.35f, y, w * 0.3f, h}, scale_, {0.4f, 0.5f, 0.2f, 1}, 0));
        out.push_back(box_quad({x + w / 2 + s.pose.teeter * (w / 2 - 6) - 5, y - 7, 10, h + 14}, scale_, kCream, 4));
    }
    const bool running = s.board >= 0 && s.combo;
    if ((!running && s.shown <= 0) || in_menu()) return;
    const int mult = running ? s.mult : s.last_mult;
    const float x = std::round(width_ / 2), y = std::round(height_ * 0.72f);
    const std::string lines[]{"COMBO: X " + std::to_string(mult), std::to_string(running ? s.score : s.last)};
    const std::size_t first = out.size();
    const Color hot{1, std::max(0.45f, 0.93f - 0.07f * float(mult - 1)), std::max(0.2f, 0.82f - 0.1f * float(mult - 1)), 1};
    float top = y - font_->height();
    for (const std::string& line : lines) {
        const float left = x - font_->width(line) / 2;
        for (const auto& [dx, dy] : {std::pair{-1.5f, 0.0f}, {1.5f, 0.0f}, {0.0f, -1.5f}, {0.0f, 1.5f}})
            font_->draw(out, line, std::round((left + dx) * scale_), std::round((top + dy) * scale_), kBrown);
        font_->draw(out, line, std::round(left * scale_), std::round(top * scale_), hot);
        top += font_->height();
    }
    float sx = 1.6f + 0.1f * float(std::min(mult, 8)), sy = sx;
    if (running) {
        constexpr float kAt[]{0, 0.0667f, 0.1167f, 0.2f, 0.35f}, kWide[]{1, 1, 1.2f, 1, 1}, kTall[]{1, 1.4f, 1.1f, 1.3f, 1};
        const float t = std::fmod(float(SDL_GetTicks()) * 0.001f, 0.35f);
        int i = 0;
        while (i < 3 && t > kAt[i + 1]) ++i;
        const float u = (t - kAt[i]) / (kAt[i + 1] - kAt[i]);
        sx *= kWide[i] + (kWide[i + 1] - kWide[i]) * u, sy *= kTall[i] + (kTall[i + 1] - kTall[i]) * u;
    }
    for (std::size_t q = first; q < out.size(); ++q) stretch(out[q], x * scale_, y * scale_, sx, sy);
}

}  // namespace chicago
