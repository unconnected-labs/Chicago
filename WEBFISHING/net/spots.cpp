#include "net/spots.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {
constexpr int kDecay[]{4800, 14400, 32500, 3200, 36000, 10000};  // each actor's decay_timer, in frames
}

void SpotField::reset(std::mt19937& random) {
    spots.clear();
    spawn_timer = 600, alien_cooldown = 6;
    rain_chance = std::uniform_real_distribution<float>(0, 0.02f)(random);
}

std::vector<Spot> spots_in(const std::vector<Spot>& spots, const std::string& zone) {
    const std::string want = zone == "main_zone" ? "" : zone;
    std::vector<Spot> out;
    for (const Spot& s : spots)
        if (s.zone == want) out.push_back(s);
    return out;
}

void SpotField::spawn(SpotKind kind, Vec3 at, float heading, const std::string& zone) {
    if (spots.size() < 64)
        spots.push_back({kind, at, kDecay[int(kind)], 0, heading, zone == "main_zone" ? "" : zone});
}

// _on_spawn_timer_timeout
bool SpotField::spawn_tick(std::mt19937& random, const Level* main_zone) {
    auto chance = [&] { return std::uniform_real_distribution<float>(0, 1)(random); };
    auto count = [&](SpotKind kind) {
        return std::count_if(spots.begin(), spots.end(), [&](const Spot& s) { return s.kind == kind; });
    };
    int what = random() % 2 ? -1 : int(SpotKind::Fish);
    --alien_cooldown;
    if (chance() < 0.01f && chance() < 0.4f && !count(SpotKind::Meteor) && alien_cooldown <= 0)
        alien_cooldown = 16, what = int(SpotKind::Meteor);
    if (chance() < rain_chance && chance() < 0.12f) what = int(SpotKind::Cloud), rain_chance = 0;
    else if (chance() < 0.75f) rain_chance += 0.001f;
    if (chance() < 0.01f && chance() < 0.25f) what = int(SpotKind::Portal);

    if (what == int(SpotKind::Cloud)) {
        if (count(SpotKind::Cloud)) return false;
        const Vec3 at{-100 + 250 * chance(), 42, -150 + 250 * chance()};
        spawn(SpotKind::Cloud, at, std::atan2(-50 - at.z, 30 - at.x));  // drifts over the middle
    } else if (main_zone && what >= 0) {
        const auto kind = SpotKind(what);
        const auto& points = kind == SpotKind::Portal ? main_zone->hidden_points : main_zone->fish_points;
        if (points.empty() || (kind == SpotKind::Portal && count(kind))) return false;
        spawn(kind, points[random() % points.size()], 0);
        return kind == SpotKind::Meteor;
    }
    return false;
}

bool SpotField::step(std::mt19937& random, const Level* main_zone) {
    bool meteor = false;
    if (--spawn_timer <= 0) spawn_timer = 600, meteor = spawn_tick(random, main_zone);
    // _spawn_metal_spot: every 20 s, eight at most, now and then on the shore
    if (--metal_timer <= 0) {
        metal_timer = 1200;
        if (main_zone && !main_zone->trash_points.empty() &&
            std::count_if(spots.begin(), spots.end(), [](const Spot& s) { return s.kind == SpotKind::Metal; }) <= 7) {
            std::uniform_real_distribution<float> u(0, 1);
            const auto& points = u(random) < 0.15f && !main_zone->shore_points.empty() ? main_zone->shore_points
                                                                                       : main_zone->trash_points;
            const Vec3 at = points[random() % points.size()];
            spawn(SpotKind::Metal, at + Vec3{u(random) - 0.5f, 0, u(random) - 0.5f}, 0);
        }
    }
    for (Spot& s : spots) {
        --s.life, ++s.age;
        if (s.kind == SpotKind::Cloud)
            s.at = s.at + Vec3{std::cos(s.heading), 0, std::sin(s.heading)} * (0.17f / 60);
    }
    std::erase_if(spots, [](const Spot& s) { return s.life <= 0; });
    return meteor;
}

void SpotField::wipe(Vec3 at) {
    std::erase_if(spots, [&](const Spot& s) {
        return (s.kind == SpotKind::Fish || s.kind == SpotKind::Meteor || s.kind == SpotKind::Metal) && length(s.at - at) < 0.1f;
    });
}

Variant SpotField::pack() const {
    Variant out = Variant::array();
    for (const Spot& s : spots) {
        Variant one = Variant::array();
        one.items() = {Variant(int(s.kind)), Variant::vector3(s.at.x, s.at.y, s.at.z), Variant(s.life), Variant(s.age), Variant(s.zone)};
        out.items().push_back(one);
    }
    return out;
}

void SpotField::unpack(const Variant& list) {
    spots.clear();
    for (const Variant& one : list.items()) {
        if (spots.size() >= 64 || one.items().size() != 5 || one.items()[1].type() != Variant::kVector3) continue;
        const Variant& p = one.items()[1];
        const std::int64_t kind = one.items()[0].as_int(-1);
        if (kind < 0 || kind > int(SpotKind::Metal) || !std::isfinite(p.x() + p.y() + p.z())) continue;
        spots.push_back({SpotKind(kind), {p.x(), p.y(), p.z()},
                         int(std::clamp<std::int64_t>(one.items()[2].as_int(), 0, 40000)),
                         int(std::clamp<std::int64_t>(one.items()[3].as_int(), 0, 40000)), 0,
                         one.items()[4].as_string().substr(0, 32)});
    }
}

}  // namespace chicago
