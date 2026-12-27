// what world.gd spawns on its ten second timer: fish spots, the meteor
#include <chrono>
#include <algorithm>
#include <cmath>
#include <filesystem>

#include "game/game.hpp"

namespace chicago {
namespace {
constexpr float kLanded = 114;      // the meteor hits at 1.9 s

float flat(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }
// raincloud.gd and raincloud_tiny.gd grow the cloud, then let it shrink away
float cloud_size(int kind, int age, int life) {
    const bool tiny = kind == 3;
    const float rate = tiny ? 0.02f : 0.002f, fade = tiny ? 0.01f : 0.002f;
    const int tail = tiny ? 300 : 1000;
    const float grown = 1 - std::pow(1 - rate, float(std::min(age, age + life - tail)));
    return life > tail ? grown : grown * std::pow(1 - fade, float(tail - life));
}
}  // namespace

void Game::spawn(SpotKind kind, Vec3 at, float heading) { field_.spawn(kind, at, heading); }

void Game::step_world() {
    if (session_.hosting()) {
        // the points are the main zone's, loaded only while the host is there
        if (field_.step(random_, zone_ == "main_zone" ? &level_ : nullptr)) receive_notice("what was that...?");
    } else {
        for (Spot& s : spots_) ++s.age;
    }
    // meteor_spawn.tscn: its whoosh at 1.3 s and the thud at 1.8 s come from high over the spot,
    // and fade with the distance as 3D sounds do
    for (const Spot& s : spots_) {
        if (s.kind != SpotKind::Meteor || zone_ != "main_zone" || (s.age != 78 && s.age != 108)) continue;
        const bool land = s.age == 108;
        // QoL: from the spot itself, and quieter than meteor_spawn.tscn's
        const float far = std::max(length(s.at - eye_), 1.0f);
        const float fade = std::max(1 - far / 250, 0.001f);
        const float db = std::min(20 * std::log10((land ? 10.0f : 5.0f) / far), land ? -8.0f : -14.0f) +
                         20 * std::log10(fade);
        audio_.play(sounds_[land ? sfxMeteor : sfxMeteorFly], db, Audio::kSfx, doppler(s.at, {}));
    }

    // raincloud.tscn's player, 13 under the cloud: unit_size 50, never over 3 dB
    float loudest = -80;
    for (const Spot& s : spots_) {
        const bool tiny = s.kind == SpotKind::TinyCloud;
        if ((s.kind != SpotKind::Cloud && !tiny) || zone_ != "main_zone") continue;
        const float far = std::max(length(s.at + Vec3{0, tiny ? 0.0f : -12.97f, 0} - eye_), 1.0f);
        const int grown = std::max(std::min(s.age, s.age + s.life - (tiny ? 300 : 1000)), 0);
        const float db = std::min(3.0f, -80 * std::pow(0.99f, float(grown)) + 20 * std::log10(50 / far)) +
                         20 * std::log10(std::max(1 - far / (tiny ? 60.0f : 120.0f), 0.001f));
        loudest = std::max(loudest, db);
    }
    audio_.loop(sounds_[sfxRain], loudest, loudest > -60);
    // game_worldenv.gd: under a cloud the day closes in, a hundredth a tick
    rain_mix_ += ((in_rain() ? 1.0f : 0.0f) - rain_mix_) * 0.01f;

    // into the void: the portal is a way out like any door
    for (const Spot& s : spots_)
        if (s.kind == SpotKind::Portal && zone_ == "main_zone" && state_ == State::Walking && !doors_.busy() &&
            flat(s.at, body_.position) < 0.7f && std::abs(body_.position.y - kFeet - s.at.y) < 1.5f) {
            doors_.start([this] {
                warp("void_zone", "void_entrance");
                notify("you feel a light breeze...");
                saves_.quick_save();
            });
            break;
        }
    // death_transport_zone: falling out of the void brings you home
    if (zone_ == "void_zone" && !doors_.busy() && body_.position.y < safe_.y - 20) {
        doors_.start([this] {
            warp("main_zone", "start");
            notify("you feel warm once again...");
        });
    }
}

// QoL: a day and night on minecraft's hours, 24000 ticks over twenty real minutes
float Game::day_ticks() const {
    if (fixed_hour_ >= 0) return fixed_hour_;
    constexpr float kHeld[]{6000, 12200, 18000};  // day, evening, night
    if (const int held = session_.time_of_day(); held > 0 && held < 4) return kHeld[held - 1];
    return float(std::fmod(session_.world_seconds() * 20 + 1000, 24000.0));
}

Renderer::Hour Game::hour() const {
    if (zone_ != "main_zone" && zone_ != "tutorial_zone" && !zone_.starts_with("island_")) return {};  // indoors
    return hour_at(day_ticks(), session_.scary());
}

Renderer::Hour Game::hour_at(float ticks, bool scary) {
    Renderer::Hour out;
    // 0 by day, 1 by night, the glow peaks half way through dusk and dawn
    const float night = ticks < 11000 ? 0.0f : ticks < 13500 ? (ticks - 11000) / 2500
                        : ticks < 22500 ? 1.0f : (24000 - ticks) / 1500;
    const float glow = std::sin(night * 3.14159265f);
    constexpr float kSky[3]{0.012f, 0.02f, 0.055f};
    constexpr float kGlow[3]{0.3f, -0.25f, -0.45f};
    // what is left to see by once the sun is down (linear light)
    constexpr float kMoon[3]{0.035f, 0.05f, 0.11f};
    const float dark = night * night * (3 - 2 * night);
    for (int c = 0; c < 3; ++c) {
        out.sky[c] = (1 + (kSky[c] - 1) * dark) * (1 + kGlow[c] * glow);
        out.ambient[c] = 1 + kGlow[c] * glow * 0.6f;
        out.night[c] = 1 + (kMoon[c] - 1) * dark;
    }
    out.sun = 1 - 0.3f * dark;
    // the operator's scary night: next to no moon, no sky, and a near black fog
    if (scary && dark > 0) {
        constexpr float kPitch[3]{0.011f, 0.014f, 0.024f};
        for (int c = 0; c < 3; ++c) {
            out.night[c] += (kPitch[c] - out.night[c]) * dark;
            out.sky[c] *= 1 - 0.93f * dark;
        }
        out.scary = dark;
    }
    return out;
}

// the lamps lit after dark: flashlights and campfires, the nearest first
std::vector<Renderer::Light> Game::lamps() const {
    std::vector<Renderer::Light> out;
    if (hour().night[0] > 0.95f) return out;
    if (!characters_) return out;
    auto torch = [&](const Animator& anim, const AnimInput& input, Vec3 at, float yaw, float power) {
        const Xform body = characters_->carriage(anim, input, at, yaw);
        // lit from just past the face, so it never lights the holder's own nose
        const Vec3 from = body({0, -0.15f, -0.65f});
        Vec3 aim = body.turn({0, -0.22f, -1});
        aim = aim * (1 / length(aim));
        out.push_back({{from.x, from.y, from.z}, power, {aim.x, aim.y, aim.z}, 0.84f, {1.15f, 1.02f, 0.68f}, 18});
    };
    if (torch_lit_) torch(anim_, input_, body_.position, yaw_, torch_power());
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && r.torch) torch(r.anim, r.input, r.position, r.yaw, r.torch_power);
    // a lantern: every way, less far than a torch, in the same flat steps (-2)
    auto lamp = [&](Vec3 at, float power) {
        if (power <= 0) return;
        const float unrest = 1 + 4 * (1 - power);
        const float flicker = 1 + unrest * (0.05f * std::sin(anim_.clock * 13) + 0.03f * std::sin(anim_.clock * 31));
        out.push_back({{at.x, at.y, at.z}, flicker * power, {}, -2, {0.9f, 0.58f, 0.29f}, 3 + 4 * power});
    };
    auto carried = [&](const Animator& anim, const AnimInput& input, Vec3 at, float yaw, float power) {
        lamp(characters_->carriage(anim, input, at, yaw)({0, -0.4f, -0.45f}), power);
    };
    if (lantern_carried()) carried(anim_, input_, body_.position, yaw_, lantern_power(held_ref_));
    for (const Placed& p : props_)
        if (p.zone == zone_ && p.code == "lantern") lamp(p.at + Vec3{0, 0.4f, 0}, lantern_power(p.ref));
    for (const auto& [id, r] : others_) {
        if (!r.placed || r.zone != zone_) continue;
        if (r.lantern) carried(r.anim, r.input, r.position, r.yaw, r.carried_power);
        if (r.lamp_down) lamp(r.lamp_at + Vec3{0, 0.4f, 0}, r.lamp_power);
    }
    for (const Placed* one : props_here())
        if (const Placed& p = *one; p.code == "campfire" && !doused(p.at)) {
            const float flicker = 1 + 0.08f * std::sin(anim_.clock * 11) + 0.05f * std::sin(anim_.clock * 23);
            out.push_back({{p.at.x, p.at.y + 0.9f, p.at.z}, flicker, {}, -1, {1.15f, 0.62f, 0.24f}, 11});
        }
    std::sort(out.begin(), out.end(), [&](const Renderer::Light& a, const Renderer::Light& b) {
        auto far = [&](const Renderer::Light& l) { return length(Vec3{l.at[0], l.at[1], l.at[2]} - body_.position); };
        return far(a) < far(b);
    });
    if (out.size() > Renderer::kLights) out.resize(Renderer::kLights);
    return out;
}

// world.frag's night, for one point
Color Game::lit(Vec3 at) const {
    const Renderer::Hour now = hour();
    float light[3]{now.night[0], now.night[1], now.night[2]};
    for (const Renderer::Light& l : lamps()) {
        const Vec3 to = at - Vec3{l.at[0], l.at[1], l.at[2]};
        const float d = length(to);
        float fall = std::clamp(1 - d / l.range, 0.0f, 1.0f);
        fall *= fall * (3 - 2 * fall);
        if (l.cos_outer > -0.99f) {  // (a lantern is -2: evrey way)
            const float along = (to.x * l.dir[0] + to.y * l.dir[1] + to.z * l.dir[2]) / std::max(d, 0.001f);
            float t = std::clamp((along - l.cos_outer) / ((1 - l.cos_outer) * 0.3f), 0.0f, 1.0f);
            fall = t * t * (3 - 2 * t) * std::clamp(1.6f - 1.6f * d / l.range, 0.0f, 1.0f);
        }
        for (int c = 0; c < 3; ++c) light[c] += l.rgb[c] * fall * l.strength;
    }
    auto srgb = [](float linear) { return std::pow(std::clamp(linear, 0.0f, 1.0f), 1 / 2.2f); };
    return {srgb(light[0]), srgb(light[1]), srgb(light[2]), 1};
}

bool Game::in_rain() const { return zone_ == "main_zone" && raining(spots_, body_.position); }

// QoL: a campfire under a cloud, with nothing over it, is out while it rains there
bool Game::doused(Vec3 at) const {
    if (zone_ != "main_zone" || level_.overhead(at + Vec3{0, 0.9f, 0})) return false;
    return std::any_of(spots_.begin(), spots_.end(), [&](const Spot& s) {
        const float reach = s.kind == SpotKind::Cloud ? 36.0f : s.kind == SpotKind::TinyCloud ? 1.5f : 0.0f;
        return std::abs(s.at.x - at.x) < reach && std::abs(s.at.z - at.z) < reach;
    });
}

// the fish spot or meteor the bobber is in, if any
const Spot* Game::spot_at(Vec3 p) const { return zone_ == "main_zone" ? fish_spot(spots_, p) : nullptr; }

// _wipe_actor: whoever hooks a fish from a spot uses it up
void Game::wipe(Vec3 at) {
    field_.wipe(at);
    wiped_ = at;
}

void Game::draw_world() {
    if (zone_ != "main_zone") return;
    const float clock = anim_.clock;
    for (const Spot& s : spots_) {
        const int ripple = int(clock * 5) % 5;
        switch (s.kind) {
        case SpotKind::Fish:
            characters_->draw_ripple(frame_, s.at + Vec3{0, 0.638f, 0}, ripple, 1.28f);
            characters_->draw_prop(frame_, "event_fish", s.at, clock * 3.14159265f * 16 * 3.14159265f / 180);
            break;
        case SpotKind::Meteor: {
            if (s.age < 90) break;
            // meteor_spawn.tscn "main": seen from 1.5 s
            const float t = float(s.age) / 60;
            auto key = [&](float a, float b, float from, float to) {
                return from + (to - from) * std::clamp((t - a) / (b - a), 0.0f, 1.0f);
            };
            const float fall = t < 1.8f ? key(1.5f, 1.8f, 104.323f, -0.6035f) : key(1.8f, 1.9f, -0.6035f, 0);
            const float tilt = key(1.8f, 1.9f, 3.14159265f / 4, 0);
            const float size = key(1.8f, 1.9f, 0.8f, 0.7f);
            const float length = t < 1.8f ? key(1.7f, 1.8f, 7.42f, 1.009f) : key(1.8f, 1.9f, 1.009f, 0.7f);
            const float c = std::cos(tilt), n = std::sin(tilt);
            characters_->draw_prop(frame_, "event_meteor",
                                   Xform{{c * length, n * length, 0}, {-n * size, c * size, 0}, {0, 0, size},
                                         s.at + Vec3{fall, fall, 0}});
            if (s.age >= kLanded) characters_->draw_ripple(frame_, s.at + Vec3{0, 0.546f, 0}, ripple, 3.7f);
            break;
        }
        case SpotKind::Portal:
            characters_->draw_disc(frame_, s.at, 3.0f * std::min(1.0f, float(s.age) / 40), {0.02f, 0.043f, 0.082f, 1});
            break;
        case SpotKind::Cloud:
        case SpotKind::TinyCloud: {
            const bool tiny = s.kind == SpotKind::TinyCloud;
            const float size = cloud_size(int(s.kind), s.age, s.life);
            characters_->draw_prop(frame_, "event_cloud", s.at, 0, size * (tiny ? 0.06f : 1.0f));
            // 250 streaks (50 from a tiny cloud) falling 20 units a second for 2 s
            const float spread = tiny ? 1.5f : 36.0f;
            std::vector<Vec3> drops;
            const int amount = tiny ? 50 : 250;
            for (int i = 0; i < int(float(amount) * std::min(1.0f, size * 2)); ++i) {
                const std::uint32_t h = std::uint32_t(i + 1) * 2654435761u;
                const float phase = std::fmod(clock / 2 + float(i) / float(amount), 1.0f);
                drops.push_back(s.at + Vec3{(float(h & 0xffff) / 32768 - 1) * spread + phase * 4,
                                            -phase * (tiny ? 6.0f : 40.0f),
                                            (float(h >> 16) / 32768 - 1) * spread});
            }
            characters_->draw_streaks(frame_, drops, right_, 0.02f, 0.35f, {0, 0.521569f, 0.513726f, 1});
            const float thick = std::min(1.0f, size * 2);
            auto roll = [](int i, std::uint32_t k) {
                return float((std::uint32_t(i + 1) * 2654435761u + k * 40503u) * 2246822519u >> 8) / 16777216.0f;
            };
            // Particles_sheet: 25 four-unit panes of rain falling with the drops
            for (int i = 0; i < int((tiny ? 5.0f : 25.0f) * thick); ++i) {
                const float phase = std::fmod(clock / 2 + float(i) / 25, 1.0f);
                const float side = 4 * (1 - 0.28f * roll(i, 3)) * (tiny ? 0.4f : 1.0f);
                characters_->draw_sprite(frame_, s.at + Vec3{(roll(i, 1) * 2 - 1) * spread + phase * 4,
                                                             -phase * (tiny ? 6.0f : 40.0f),
                                                             (roll(i, 2) * 2 - 1) * spread},
                                         side, 9, {1, 1, 1, 0.152941f}, side);
            }
            // Particles_fog (raincloud_fog.tres): 25 faint banks adrift below
            if (tiny) break;
            for (int i = 0; i < int(25 * thick); ++i) {
                const float life = 18 * (1 - 0.24f * roll(i, 4));
                const float turns = clock / life + roll(i, 5), age = turns - std::floor(turns);
                const float grown = age < 0.173f ? age / 0.173f : age < 0.777f ? 1.0f : (1 - age) / 0.223f;
                const float scale = 0.83f * (1 - 0.59f * roll(i, 6)) * grown;
                const float way = roll(i, 7) * 6.2831853f, drift = 0.25f * (1 - 0.75f * roll(i, 8)) * age * life;
                characters_->draw_sprite(frame_, s.at + Vec3{(roll(i, 1) * 2 - 1) * 36 + std::cos(way) * drift,
                                                             -18.8352f + (roll(i, 9) * 2 - 1) * 24,
                                                             (roll(i, 2) * 2 - 1) * 36 + std::sin(way) * drift},
                                         36 * scale, 10, {1, 1, 1, 0.0196078f}, 12 * scale);
            }
            break;
        }
        }
    }
}

}  // namespace chicago
