#include "fishing/odds.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {


float number(const Variant& v, const char* key) {
    const Variant* n = v.find(key);
    const double d = n ? n->as_real() : 0;
    return std::isfinite(d) ? float(d) : 0.0f;
}

}  // namespace

bool raining(const std::vector<Spot>& spots, Vec3 at) {
    return std::any_of(spots.begin(), spots.end(), [&](const Spot& s) {
        // raincloud_tiny.tscn's area is a tall 1.75 cylinder
        if (s.kind == SpotKind::TinyCloud) return std::hypot(s.at.x - at.x, s.at.z - at.z) < 1.75f;
        const float reach = s.kind == SpotKind::Cloud ? 36.0f : 0.0f;
        return std::abs(s.at.x - at.x) < reach && std::abs(s.at.z - at.z) < reach;
    });
}

const Spot* fish_spot(const std::vector<Spot>& spots, Vec3 at) {
    for (const Spot& s : spots)
        if ((s.kind == SpotKind::Fish || s.kind == SpotKind::Meteor) && std::hypot(s.at.x - at.x, s.at.z - at.z) < kSpotRadius)
            return &s;
    return nullptr;
}

// player.gd _on_fish_timer_timeout
bool roll_bite(const GameData& game, const Rig& rig, const Level& level, Vec3 bobber, Vec3 angler,
               const std::vector<Spot>& spots, float& failed, std::mt19937& random, Bite& out) {
    auto roll = [&] { return std::uniform_real_distribution<float>(0, 1)(random); };
    Cast cast;
    cast.bait = rig.bait;
    cast.lure = rig.lure;
    cast.phase = rig.phase;
    cast.in_rain = raining(spots, angler);
    float boost = 0;
    const FishArea* area = nullptr;
    for (const FishArea& a : level.fishing)
        if (a.box.contains(bobber)) area = &a;
    if (area) {
        cast.table = area->type, cast.junk = area->junk, cast.quality_boost = area->quality;
        cast.locked = area->locked;
        boost = area->boost;
        if (area->alt_chance > 0 && roll() < area->alt_chance) cast.table = area->alt;
    }
    const Spot* spot = fish_spot(spots, bobber);
    if (spot && spot->kind == SpotKind::Meteor)
        cast.table = "alien", cast.junk = 0, cast.locked = true, cast.quality_boost = 1, boost = 5;
    else if (spot)
        cast.quality_boost = 1.5f, boost = 25;
    float chance = bite_chance(rig.bait, failed, boost);
    if (rig.reeling) chance *= 1.1f;
    chance *= 1 + 0.02f * float(std::clamp(rig.rod_chance, 0, 5));
    if (rig.lure == "attractive") chance *= 1.3f;
    if (cast.in_rain) chance *= 1.1f;
    chance *= std::clamp(rig.brew, 1.0f, 1.3f);
    if (roll() > chance) {
        failed += 0.05f;
        return false;
    }
    failed = 0;
    out = Bite{};
    if (!roll_catch(game, cast, random, out.fish)) return false;
    if (rig.lure == "efficient" && roll() >= 0.8f) out.baits = 0;
    if ((rig.lure == "large" || rig.lure == "sparkling" || rig.lure == "double") && roll() < 0.25f) out.baits = 2;
    if (rig.lure == "gold") out.baits = 3;
    out.twice = rig.lure == "double" && roll() < 0.15f;
    out.cloud = rig.lure == "rain" && roll() < 0.06f;
    out.lucky = roll();
    out.luck = roll();
    // player.gd: rod luck drops a coin bag on top of the catch now and then
    if (rig.rod_luck > 0 && roll() < 0.15f) out.bag = 15 + int(random() % 15), out.bag_quality = rig.rod_luck;
    return true;
}

std::string roll_loot(const GameData& game, const std::string& table, std::mt19937& random) {
    std::vector<std::pair<std::string, float>> list;
    float total = 0;
    for (const auto& [id, item] : game.items)
        if (item.loot_table == table) total += item.loot_weight, list.push_back({id, total});
    if (list.empty()) return {};
    const float at = std::uniform_real_distribution<float>(0, total)(random);
    for (const auto& [id, upto] : list)
        if (upto > at) return id;
    return list.back().first;
}

std::vector<TicketSpot> roll_ticket(int type, std::mt19937& random) {
    auto chance = [&] { return std::uniform_real_distribution<float>(0, 1)(random); };
    auto pick = [&] { return int(random() % 50); };
    auto has = [](const std::vector<int>& list, int n) { return std::find(list.begin(), list.end(), n) != list.end(); };
    std::vector<TicketSpot> out;
    std::vector<int> winning, used;
    for (int i = 0; i < 5; ++i) {
        int n = pick();
        while (has(winning, n)) n = pick();
        winning.push_back(n);
        out.push_back({n, 0});
    }
    for (int i = 0; i < 20; ++i) {
        int n = pick();
        while (has(used, n) || (has(winning, n) && chance() < 0.8f)) n = pick();
        used.push_back(n);
        float c = 0.7f;
        int step = 0;
        for (int k = 0; k < 8 && chance() <= c; ++k) ++step, c *= 0.75f;
        constexpr int kPrizes[]{10, 25, 50, 100, 200, 500, 1000, 5000, 10000};
        float prize = float(kPrizes[step]);
        if (type == 1) prize = std::floor(prize * 2.5f / 5 + 0.5f) * 5;
        if (type == 2) prize = std::floor(prize * 10 / 5 + 0.5f) * 5;
        out.push_back({n, int(prize)});
    }
    return out;
}

std::int64_t ticket_payout(const std::vector<TicketSpot>& list) {
    std::int64_t out = 0;
    for (std::size_t i = 5; i < list.size(); ++i)
        for (std::size_t w = 0; w < 5; ++w)
            if (list[i].number == list[w].number) {
                out += list[i].prize;
                break;
            }
    return out;
}

Variant pack_fish(const Catch& f) {
    return Variant::dictionary({{"id", f.id}, {"s", double(f.size)}, {"q", std::int64_t(f.quality)},
                                {"d", double(f.difficulty)}, {"x", std::int64_t(f.xp)}, {"r", std::int64_t(f.rain)}});
}

bool unpack_fish(const Variant& v, Catch& out) {
    const Variant* id = v.find("id");
    if (!id) return false;
    out.id = id->as_string();
    out.size = std::max(number(v, "s"), 0.01f);
    out.quality = std::clamp(int(number(v, "q")), 0, 5);
    out.difficulty = std::clamp(number(v, "d"), 1.0f, 250.0f);
    out.xp = std::max(int(number(v, "x")), 0);
    out.rain = number(v, "r") != 0;
    return true;
}

Variant pack_bite(const Bite& b) {
    return Variant::dictionary({{"f", pack_fish(b.fish)}, {"b", std::int64_t(b.baits)}, {"t", std::int64_t(b.twice)},
                                {"c", std::int64_t(b.cloud)}, {"l", double(b.lucky)}, {"k", double(b.luck)},
                                {"g", std::int64_t(b.bag)}, {"q", std::int64_t(b.bag_quality)}, {"s", std::int64_t(b.stars)}});
}

bool unpack_bite(const Variant& v, Bite& out) {
    const Variant* fish = v.find("f");
    if (!fish || !unpack_fish(*fish, out.fish)) return false;
    out.baits = std::clamp(int(number(v, "b")), 0, 3);
    out.twice = number(v, "t") != 0;
    out.cloud = number(v, "c") != 0;
    if (const Variant* seed = v.find("s")) out.stars = std::uint32_t(seed->as_int());
    out.lucky = std::clamp(number(v, "l"), 0.0f, 1.0f);
    out.luck = std::clamp(number(v, "k"), 0.0f, 1.0f);
    out.bag = std::clamp(int(number(v, "g")), 0, 29);
    out.bag_quality = std::clamp(int(number(v, "q")), 0, 5);
    return true;
}

}  // namespace chicago
