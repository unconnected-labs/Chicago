// fishing buddies: prop_fish_trap.tscn and fish_trap.gd
#include "game/game_internal.hpp"

namespace chicago {
namespace {

bool is_buddy(const std::string& code) { return code.rfind("fish_trap", 0) == 0; }

// the "bounce" animation of idle_fish: keys are {value, in, out handles}
constexpr float kBounceEnds = 0.41f;
constexpr float kYt[]{-0.002f, 0.145f, 0.189f, 0.308f, 0.401f};
constexpr float kY[][5]{{-0.0004f, -0.25f, 0, 0.1441f, 0.0257f}, {0.0857f, -0.028f, -0.0125f, 0.0183f, -0.0014f},
                        {0.0012f, -0.0257f, 0.0118f, 0.0829f, 0.0059f}, {0.017f, -0.0685f, 0.001f, 0.0544f, -0.0022f},
                        {-0.0004f, -0.0732f, 0.0016f, 0.25f, 0}};
constexpr float kXt[]{0, 0.094f, 0.198f, 0.308f, 0.402f};
constexpr float kRx[][5]{{0, -0.25f, 0, 0.0452f, 0.1184f}, {8.487f, -0.0498f, -0.6738f, 0.0578f, -0.7173f},
                         {-3.6855f, -0.0635f, 0.3261f, 0.0532f, 1.652f}, {2.6982f, -0.0759f, -0.7539f, 0.0419f, -0.6452f},
                         {-0.599f, -0.0447f, 0.4348f, 0.25f, 0}};
constexpr float kRyt[]{0, 0.102f, 0.183f, 0.308f, 0.402f};
constexpr float kRy[][5]{{0, -0.25f, 0, 0.06f, -0.0579f}, {0.6709f, -0.0435f, -0.0084f, 0.044f, 0.0337f},
                         {1.1596f, -0.0709f, -0.0379f, 0.0698f, 0.0506f}, {1.7431f, -0.0759f, 0.0484f, 0.0727f, -0.0233f},
                         {0, -0.0704f, 0.2117f, 0.25f, 0}};
constexpr float kRzt[]{0, 0.092f, 0.198f, 0.308f, 0.402f};
constexpr float kRz[][5]{{0, -0.25f, 0, 0.0429f, 0.0288f}, {4.3434f, -0.052f, 0.0252f, 0.0538f, 0.0252f},
                         {-5.6044f, -0.0555f, 0.2254f, 0.0566f, 0.4883f}, {0.0055f, -0.0977f, -0.0591f, 0.0659f, -0.0893f},
                         {-1.197f, -0.0464f, 0.1321f, 0.25f, 0}};
constexpr float kSt[]{0, 0.105f, 0.197f, 0.308f, 0.402f};
constexpr float kS[3][5]{{1, 0.9309f, 1.0446f, 0.9566f, 1},   // x, of its own size
                         {1, 1.0758f, 0.9295f, 0.9756f, 1},   // y
                         {1, 0.9334f, 1.0502f, 0.9626f, 1}};  // z

}  // namespace

// _on_Timer_timeout: once a second, each of one's own
void Game::step_buddies() {
    auto chance = [&] { return std::uniform_real_distribution<float>(0, 1)(random_); };
    auto stat = [&](const char* key) {
        const Variant* v = saves_.player().find(key);
        return int(std::clamp<std::int64_t>(v ? v->as_int() : 0, 0, 5));
    };
    for (Placed& p : props_) {
        if (!is_buddy(p.code)) continue;
        if (p.bounce >= 0 && ++p.bounce > int(kBounceEnds * 60)) p.bounce = -1;
        if (--p.blink <= -15) p.blink = 60 + int(random_() % 340);
        if (p.has_fish || ++p.timer < 60) continue;
        p.timer = 0;
        if (chance() > 0.012f + p.failed) {
            p.failed += 0.004f;
            continue;
        }
        p.failed = 0;
        ++p.progress;
        p.bounce = 0;
        const float far = std::max(length(p.at + Vec3{0, 0.44f, 0} - eye_), 0.1f);
        auto heard = [&](int sfx, float unit, float most) {
            if (p.zone != zone_ || far >= 25) return;
            audio_.play(sounds_[sfx], std::min(most, 20 * std::log10(unit / far)) + 20 * std::log10(1 - far / 25),
                        Audio::kSfx, 1, pan(p.at));
        };
        heard(sfxBucket1 + int(random_() % 3), 3.5f, -5);
        constexpr int kNeeds[]{12, 10, 8, 7, 6, 5};
        if (p.progress < kNeeds[stat("buddy_speed")]) continue;
        p.progress = 0;
        heard(sfxBlip, 7, -2);
        const bool ocean = p.code == "fish_trap_ocean";
        if (remote()) {
            session_.send_roll(Variant::dictionary({{"k", "buddy"}, {"l", std::int64_t(stat("buddy_level"))},
                                                    {"o", std::int64_t(ocean)}, {"r", std::int64_t(p.ref)}}));
            continue;
        }
        if (!roll_buddy(saves_.game(), ocean ? "ocean" : "lake", stat("buddy_level"), random_, p.fish, day_phase(day_ticks())))
            continue;
        p.has_fish = true;
        notify("one of your buddies caught something!");
    }
}

// _send_item: into the bag and the journal, with no experience for it
void Game::take_fish(Placed& p) {
    for (const std::string& title : keep_catch(saves_.player(), saves_.game(), p.fish, random_))
        notify("quest '" + title + "' complete! check the questboard for rewards");
    quests("buddy");
    p.has_fish = false;
}

// removing a buddy sends what it holds (_on_fish_trap__clearing)
void Game::buddy_cleared(Placed& p) {
    if (!is_buddy(p.code) || !p.has_fish) return;
    take_fish(p);
    notify("your buddy sent his fish to you!");
    saves_.quick_save();
}

// the nearest bucket with a fish in it
Game::Placed* Game::buddy_here() {
    Placed* best = nullptr;
    float nearest = 0;
    for (Placed& p : props_) {
        if (p.zone != zone_ || !is_buddy(p.code) || std::abs(p.at.x - body_.position.x) >= 1.64f ||
            std::abs(p.at.z - body_.position.z) >= 1.64f || std::abs(body_.position.y - kFeet - p.at.y) >= 1.2f)
            continue;
        const float far = std::hypot(p.at.x - body_.position.x, p.at.z - body_.position.z);
        if (!best || (p.has_fish != best->has_fish ? p.has_fish : far < nearest)) best = &p, nearest = far;
    }
    return best;
}

void Game::use_buddy(Placed& p) {
    if (!p.has_fish) return notify("This buddy is empty!");
    catch_ = p.fish;
    take_fish(p);
    Variant& player = saves_.player();
    const Variant* caught = player.find("fish_caught");  // _catch_fish
    player.set("fish_caught", Variant(std::int64_t((caught ? caught->as_int() : 0) + 1)));
    saves_.quick_save();
    old_yaw_ = yaw_;
    showcase_ = true;
    state_ = State::Obtain, timer_ = 18;  // as a catch from the line
    input_.emote.clear();
    play("equip", false);
    audio_.play(sounds_[sfxStrum], -4, Audio::kSfx);
}

void Game::draw_buddy(const Placed& p) {
    const Xform place = Xform::yaw(p.yaw, p.at);
    Xform fish = place;
    if (p.bounce >= 0) {
        const float t = float(p.bounce) / 60;
        auto at = [&](const float* times, const float keys[][5]) { return bezier_track(times, keys, 5, t); };
        auto scale = [&](int axis) {
            int k = 0;
            while (k < 3 && t > kSt[k + 1]) ++k;
            const float u = std::clamp((t - kSt[k]) / (kSt[k + 1] - kSt[k]), 0.0f, 1.0f);
            return kS[axis][k] + (kS[axis][k + 1] - kS[axis][k]) * u * u * (3 - 2 * u);
        };
        const float rx = at(kXt, kRx) * kPi / 180, ry = at(kRyt, kRy) * kPi / 180, rz = at(kRzt, kRz) * kPi / 180;
        // Godot turns z first, then x, then y
        const Xform x{{1, 0, 0}, {0, std::cos(rx), std::sin(rx)}, {0, -std::sin(rx), std::cos(rx)}, {}};
        const Xform z{{std::cos(rz), std::sin(rz), 0}, {-std::sin(rz), std::cos(rz), 0}, {0, 0, 1}, {}};
        const Xform size{{scale(0), 0, 0}, {0, scale(1), 0}, {0, 0, scale(2)}, {}};
        fish = place * Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, at(kYt, kY), 0}} * Xform::yaw(ry) * x * z * size;
    }
    characters_->draw_prop(frame_, p.code, fish);
    if (p.blink > 0) characters_->draw_prop(frame_, p.code + "_eyes", fish);
    // the watter in its bucket, five rings a second
    const int ring = int(anim_.clock * 5) % 6;
    characters_->draw_ripple(frame_, fish({0.01f, 0.53f, -0.034f}), ring == 5 ? 6 : ring, 0.061f);
    // $owned over one's own, $caught bobbing higher when there is smth
    characters_->draw_sprite(frame_, p.at + Vec3{0, 1.059f, 0}, 1.28f, kSpriteOwned);
    if (p.has_fish)
        characters_->draw_sprite(frame_, p.at + Vec3{0, 2.1f + std::sin(anim_.clock * 2) * 0.1f, 0}, 2.0f, kSpriteCaught);
}

}  // namespace chicago
