// the fishing minigame's screen
#include "hud/game_ui_internal.hpp"

namespace chicago {

// --- reeling ------------------------------------------------------------

ReelScreen::ReelScreen(Renderer& renderer, Audio& audio, const std::string& game_dir) : audio_(audio) {
    const std::string dir = game_dir + "Assets/Textures/UI/Fishing3Minigame/";
    auto load = [&](const char* name) { return renderer.load_png(dir + name + ".png"); };
    back_ = load("fish_minigame_4"), front_ = load("fish_minigame_3"), disk_ = load("fish_minigame_6");
    knob_ = load("reel"), bar_ = load("bar"), hp_ = load("yankhp"), fade_ = load("fade"), star_ = load("star");
    progress_ = load("bg1"), chasing_ = load("bg2"), thrash_ = load("bg3");
    shatter_ = load("shatter"), starburst_ = load("starb");
    patient_ = load("cntdn6"), hold_ = load("cntdn4"), yank_warning_ = load("cntdn5");
    countdown_ = {load("cntdn1"), load("cntdn2"), load("cntdn3")};
    const std::string sounds = game_dir + "Sounds/Fishing/minigame_";
    const char* names[]{"breaka", "click", "fail", "failb", "win"};
    for (int i = 0; i < 5; ++i) sounds_[std::size_t(i)] = audio.load(sounds + names[i] + ".ogg");
    challenge_star_ = load("challenge_star1");
    gold_stars_ = renderer.load_png(game_dir + "Assets/Textures/UI/stars.png");
    cash_ = {audio.load(game_dir + "Sounds/cash1.ogg"), audio.load(game_dir + "Sounds/cash2.ogg")};
    game_ = game_dir;
    renderer_ = &renderer;
}

namespace {

// fishing3.tscn main/challenge_points
constexpr float kPoints[9][2]{{350, 350}, {700, 200}, {650, 350}, {640, 500}, {550, 600},
                              {300, 600}, {350, 500}, {350, 425}, {642, 432}};

// the panel grown about its middle for a phone, same as draw()
std::array<float, 2> star_middle(int point, float zoom) {
    const float x = kPoints[point % 9][0], y = kPoints[point % 9][1];
    if (zoom == 1) return {x, y};
    return {540 + (x - 480) * zoom, 545 + (y - 513) * zoom};
}

}  // namespace

int ReelScreen::star_at(float x, float y, float zoom) const {
    // the newest is on top
    for (auto it = challenge_.rbegin(); it != challenge_.rend(); ++it) {
        const auto [cx, cy] = star_middle(it->point, zoom);
        if (std::abs(x - cx) < 64 * zoom && std::abs(y - cy) < 64 * zoom) return it->id;
    }
    return -1;
}

int ReelScreen::popped(int id) {
    for (auto it = challenge_.begin(); it != challenge_.end(); ++it) {
        if (it->id != id) continue;
        // "stars": six of them out of the middle of it
        const std::size_t first = bits_.size();
        burst(kPoints[it->point % 9][0] + 8, kPoints[it->point % 9][1] + 4, 6, true);
        for (std::size_t i = first; i < bits_.size(); ++i) bits_[i].gold = true;
        challenge_.erase(it);
        audio_.play(cash_[random_() % 2], -4);
        return star_worth_;
    }
    return 0;
}

void ReelScreen::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    font_ = std::make_unique<Font>(*renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
}

void ReelScreen::start(int quality, int star_worth) {
    star_worth_ = star_worth;
    challenge_.clear();
    frame_ = 0;
    ending_ = -1;
    quality_ = quality;
    yanks_.clear();
    bits_.clear();
    main_progress_ = 0, bad_progress_ = -20;
    active_ = thrashing_ = at_yank_ = won_ = false;
    recent_reel_ = recent_yank_ = 0;
    slide_ = -1000, shake_x_ = turn_ = pivot_turn_ = vibrate_ = bars_ = 0;
}

void ReelScreen::burst(float x, float y, int count, bool star) {
    std::uniform_real_distribution<float> one(0, 1);
    for (int i = 0; i < count; ++i) {
        // both fall at 98, the stars leave up and to the right, faster
        const float aim = std::atan2(-1.0f, star ? 0.4f : 0.0f) + (one(random_) * 2 - 1) * (star ? 82.38f : 120.0f) * kDegrees;
        const float speed = (star ? 209.36f : 150.0f) * (1 - one(random_) * (star ? 0.55f : 0.3f));
        const float spin = (star ? 210.67f : 304.0f) * (1 - one(random_) * (star ? 0.91f : 0.73f)) * kDegrees;
        bits_.push_back({x, y, std::cos(aim) * speed, std::sin(aim) * speed, 0, spin, 0, star});
    }
}

void ReelScreen::step(const Reel* reel, bool held, bool) {
    // particles age at thier speed_scale (1.5 and 2), and outlive the panel's shake
    for (Bit& b : bits_) {
        const float dt = (b.star ? 2.0f : 1.5f) / 60;
        b.age += dt, b.vy += 98 * dt, b.x += b.vx * dt, b.y += b.vy * dt, b.angle += b.spin * dt;
    }
    std::erase_if(bits_, [](const Bit& b) { return b.age >= (b.star ? 3.0f : 1.0f); });
    if (frame_ < 0) return;
    // patient Lure: the panel arrives, then waits for a click to count down
    waiting_ = reel && reel->waiting();
    if (!waiting_ || frame_ < 47) ++frame_;
    clock_ += 1.0f / 60;
    const bool was_at_yank = at_yank_;
    if (reel) {
        std::vector<Yank> now;
        for (const auto& y : reel->yanks()) now.push_back({y.position, y.health, y.max_health});
        const bool broke = now.size() < yanks_.size();  // the last one too
        const bool hit = broke || (!now.empty() && !yanks_.empty() && now.front().health < yanks_.front().health);
        const float done = broke ? 1.0f : hit ? 1 - float(now.front().health) / float(now.front().max_health) : 0.0f;
        if (hit && !yanks_.empty()) {
            // from the middle of the zone that was struck
            const float val = yanks_.front().position / 100;
            const float c = std::cos(23 * kDegrees), s = std::sin(23 * kDegrees);
            const float lx = 34 - 30 * val + (28 + 64 * val) / 2, ly = 550 * val + 8;
            burst(553 + lx * c - ly * s, 210 + lx * s + ly * c, broke ? 2 : 1, false);
        }
        if (hit) {
            recent_yank_ = 45;
            vibrate_ += 2;
            turn_ -= 6 * std::clamp(done, 0.05f, 1.5f);
        }
        // the click rises as the barrier gives way
        if (broke) audio_.play(sounds_[0], -4), audio_.play(sounds_[1], 4, Audio::kSfx, 3.0f);
        else if (hit) audio_.play(sounds_[1], 4, Audio::kSfx, 0.3f + done * 2);
        yanks_ = std::move(now);
        active_ = !reel->counting_down() && !reel->over();
        thrashing_ = reel->thrashing();
        at_yank_ = reel->at_yank();
        const float before = main_progress_;
        main_progress_ = reel->progress();
        bad_progress_ = reel->chasing();
        if (active_ && held && main_progress_ > before) {
            recent_reel_ = 100;
            turn_ -= 1;
            vibrate_ = std::max(vibrate_, 0.9f * main_progress_ / Reel::kEnd);
        }
        if (active_ && held) pivot_turn_ += 12;
        if (active_) turn_ += 1 - std::min(1.0f, std::abs(main_progress_ - bad_progress_) / 10);
        if (thrashing_) recent_yank_ = 0, turn_ += 3.5f, vibrate_ = 8;
        // one that ran out kicks the panel (a missed star is silent in the original too)
        for (const Reel::Star& s : challenge_)
            if (s.left <= 1 && std::none_of(reel->stars().begin(), reel->stars().end(),
                                            [&](const Reel::Star& now) { return now.id == s.id; }))
                turn_ -= 15;
        challenge_ = reel->stars();
        if (reel->over() && ending_ < 0) {
            ending_ = 0;
            won_ = reel->won();
        }
    } else if (ending_ < 0) {
        ending_ = 0;  // cancelled
    }
    if (!reel) challenge_.clear();
    if (!was_at_yank && at_yank_) {
        // the YANK sign sits by the first zone
        const float val = yanks_.empty() ? 0 : yanks_.front().position / 100;
        const float c = std::cos(23 * kDegrees), s = std::sin(23 * kDegrees);
        const float lx = 34 - 30 * val, ly = 550 * val;
        warn_x_ = 553 + lx * c - ly * s + 96;
        warn_y_ = 210 + lx * s + ly * c - 76;
    }

    if (ending_ >= 0) {
        if (ending_ == 0) {
            active_ = false;
            if (won_) {
                burst(404, 673, 10, true);
                audio_.play(sounds_[4], -12);
            } else if (reel) {
                audio_.play(sounds_[2], -14), audio_.play(sounds_[3], -8);
                std::uniform_real_distribution<float> side(-40, 40), up(-600, -400), spin(-3.4f, -2.6f);
                flop_x_ = flop_y_ = 0;
                flop_vx_ = side(random_) / 0.397f, flop_vy_ = up(random_) / 0.397f;
                torque_ = spin(random_);
                vibrate_ = 8;
            }
        }
        ++ending_;
        bars_ = std::max(bars_ - 1.0f / 18, 0.0f);
        if (ending_ > (won_ ? 60 : 108)) {
            frame_ = -1;
            return;
        }
    } else if (frame_ >= 18) {
        bars_ = std::min(bars_ + 1.0f / 18, 1.0f);
    }
    if (!won_ && ending_ > 0 && reel) {
        flop_vy_ += 98 * 27 / 60.0f;
        flop_x_ += flop_vx_ / 60, flop_y_ += flop_vy_ / 60;
        turn_ += torque_;
    } else {
        turn_ -= turn_ * 0.2f;
    }
    vibrate_ -= vibrate_ * 0.1f;
    shake_x_ += (std::sin(clock_ * 40) * vibrate_ - shake_x_) * 0.9f;
    // main.rect_position.x: in from the left, and out again after a catch
    const float to = ending_ >= 30 && won_ ? -1000.0f : frame_ >= 18 ? 0.0f : -1000.0f;
    slide_ += (to - slide_) * 0.08f;
    --recent_reel_, --recent_yank_;
}

void ReelScreen::draw(std::vector<Quad>& out, float scale, float zoom) const {
    if (frame_ < 0) return;
    auto quad = [&](TextureId t, float x, float y, float w, float h, Color tint = {}, float angle = 0) {
        Quad q{t, x * scale, y * scale, w * scale, h * scale, tint};
        q.angle = angle;
        out.push_back(q);
    };
    if (bars_ > 0) quad(fade_, -1000 * (1 - bars_), 0, 1920, 1080);
    for (int i = 0; i < quality_; ++i) quad(star_, 19.2f + float(i) * 88, 21.6f, 84, 84);
    if (frame_ < 18) return;
    const std::size_t panels = out.size();

    // the CenterContainer turns about (480, 769.5) and shakes sideways
    const bool falling = ending_ > 0 && !won_;
    const float turn = turn_ * kDegrees, c = std::cos(turn), s = std::sin(turn);
    const float px = 480, py = falling ? 513.0f : 769.5f;
    const float ox = slide_ + (falling ? flop_x_ : shake_x_), oy = falling ? flop_y_ : 0.0f;
    auto place = [&](float x, float y, float& X, float& Y) {
        X = px + (x - px) * c - (y - py) * s + ox;
        Y = py + (x - px) * s + (y - py) * c + oy;
    };
    const float grey = active_ || ending_ >= 0 ? 1.0f : 0x74 / 255.0f;
    auto panel = [&](TextureId t, float x, float y, float w, float h, float angle = 0, float v1 = 1,
                     Color tint = {}) {
        float X, Y;
        place(x, y, X, Y);
        Quad q{t, X * scale, Y * scale, w * scale, h * scale, {tint.r * grey, tint.g * grey, tint.b * grey, tint.a}};
        q.angle = turn + angle;
        q.v1 = v1;
        out.push_back(q);
    };
    panel(back_, 298, 185, 364, 656);
    const float spin = 26 * kDegrees;
    for (const auto& [texture, value] : {std::pair{thrashing_ ? thrash_ : progress_, main_progress_},
                                         std::pair{chasing_, bad_progress_}}) {
        // TextureProgress keeps to its step of 1: the bars move in whole notches
        const float part = std::clamp((smooth_ ? value : std::round(value)) / 100, 0.0f, 1.0f);
        if (part > 0) panel(texture, 568, 214, 127, 553 * part, spin, part);
    }
    panel(front_, 298, 185, 364, 656);
    // the reel turns about its hub
    const float hub = pivot_turn_ * kDegrees, hc = std::cos(hub), hs = std::sin(hub);
    auto around = [&](float x, float y, float& X, float& Y) {
        X = 426.492f + x * hc - y * hs;
        Y = 746.536f + x * hs + y * hc;
    };
    float dx, dy;
    around(-127.492f, -561.536f, dx, dy);
    panel(disk_, dx, dy, 364, 656, hub);

    const float zone = 23 * kDegrees, zc = std::cos(zone), zs = std::sin(zone);
    for (const Yank& y : yanks_) {
        const float val = y.position / 100;
        const float lx = 34 - 30 * val, ly = 550 * val;
        panel(bar_, 553 + lx * zc - ly * zs, 210 + lx * zs + ly * zc, 28 + 64 * val,
              4 + std::clamp(std::ceil(float(y.max_health) * 0.7f), 8.0f, 26.0f), zone);
    }
    // yank_hp: a bubble by each zone, warmer as it weakens
    for (const Yank& y : yanks_) {
        const float val = y.position / 100;
        const float lx = 34 - 30 * val, ly = 550 * val;
        float x, top;
        place(553 + lx * zc - ly * zs, 210 + lx * zs + ly * zc, x, top);
        const float p = float(y.health) / float(y.max_health);
        const Color colour = p < 0.25f   ? rgb(0.675f, 0, 0.161f)
                             : p < 0.5f  ? rgb(0.773f, 0.267f, 0)
                             : p < 0.75f ? rgb(0.902f, 0.616f, 0)
                                         : rgb(0.643137f, 0.666667f, 0.223529f);
        quad(hp_, x - 107, top - 80, 84, 84, colour);
        out.push_back(box_quad({x - 101, top - 54, 72, 52}, scale, colour, 26));
        const std::string health = std::to_string(y.health);
        const float tx = x - 65 - font_->width(health) / 2, ty = top - 28 - font_->height() / 2;
        font_->draw(out, health, std::round((tx + 1) * scale), std::round((ty + 1) * scale), kInk);
        font_->draw(out, health, std::round(tx * scale), std::round(ty * scale), kCream);
    }
    float kx, ky;
    around(68.5f, 0.47f, kx, ky);
    float X, Y;
    place(kx, ky, X, Y);
    quad(knob_, X - 36, Y - 38, 75, 75);

    const float pulse = 0.6f + std::sin(clock_ * 10) * 0.4f;
    if (active_ && !thrashing_ && !at_yank_ && recent_reel_ <= 0)
        quad(hold_, 551 + slide_, 562, 264, 170, {1, 1, 1, pulse});
    if (active_ && (thrashing_ || at_yank_) && recent_yank_ <= 0)
        quad(yank_warning_, warn_x_ + slide_, warn_y_, 264, 170, {1, 1, 1, pulse});
    for (const Bit& b : bits_) {
        // the scale curves: full size, then shrinking away
        const float t = b.age / (b.star ? 3.0f : 1.0f);
        const float size = b.star ? std::clamp(1 - (t - 0.312f) / (0.797f - 0.312f), 0.0f, 1.0f)
                                  : t < 0.516f ? 1.0f : 1 - (t - 0.516f) / 0.484f * 0.93f;
        const float w = b.star ? 32 * size : 28 * size, h = b.star ? 32 * size : 12 * size;
        if (w > 0.5f) quad(b.gold ? gold_stars_ : b.star ? starburst_ : shatter_, b.x - w / 2, b.y - h / 2, w, h, {1, 1, 1, 1}, b.angle);
    }
    if (waiting_ && frame_ >= 47) quad(patient_, 348 + slide_, 428, 264, 170);
    // 3, 2, 1 after the 0.8 seconds the panel takes to arrive
    if (!active_ && !waiting_ && ending_ < 0 && frame_ >= 48 && frame_ < 120)
        quad(countdown_[std::size_t((frame_ - 48) / 24)], 348 + slide_, 428, 264, 170);
    if (zoom != 1)
        // the panel's middle (480, 513) goes to (540, 545) and it all grows from there
        for (std::size_t i = panels; i < out.size(); ++i) {
            Quad& q = out[i];
            q.x = (540 + (q.x / scale - 480) * zoom) * scale;
            q.y = (545 + (q.y / scale - 513) * zoom) * scale;
            q.w *= zoom, q.h *= zoom, q.radius *= zoom;
        }
    // challenge_star.tscn: a throbbing, rocking star inside a ring that runs down
    const float throb = 1 + std::sin(clock_ * 10) * 0.15f, rock = std::sin(clock_ * 5) * 5 * kDegrees;
    for (const Reel::Star& s : challenge_) {
        const auto [cx, cy] = star_middle(s.point, zoom);
        const float side = 128 * throb * zoom * std::min(1.0f, float(121 - s.left) / 6);
        const float c = std::cos(rock), n = std::sin(rock), half = side / 2;
        quad(challenge_star_, cx - half * c + half * n, cy - half * n - half * c, side, side, {1, 1, 1, 1}, rock);
        // counter clockwise from the top, so whats left is drawn clockwise back to it
        const int notches = 64 * s.left / 120;
        for (int i = 0; i < notches; ++i) {
            const float a = -float(i) / 64 * 6.2831853f - 1.5707963f;
            quad(Renderer::kWhite, cx + std::cos(a) * side * 0.47f - 3, cy + std::sin(a) * side * 0.47f - 3, 6, 6,
                 rgb(1, 0.933f, 0.835f));
        }
    }
}

}  // namespace chicago
