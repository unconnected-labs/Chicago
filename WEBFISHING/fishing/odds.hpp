// every dice roll that gives you stuff. whoever hosts rolls them
#pragma once
#include <optional>

#include "core/variant.hpp"
#include "fishing/fishing.hpp"
#include "net/spots.hpp"
#include "physics/level.hpp"

namespace chicago {

// whats on the end of your line
struct Rig {
    std::string bait, lure;  // lure is the effect
    int rod_chance = 0, rod_luck = 0;
    float brew = 1;  // catch drinks
    bool reeling = false;
    int phase = -1;  // the hour (day_phase), the servers own clock when its rolling
};

// a bite and everything rolled for it up front
struct Bite {
    Catch fish;
    int baits = 1;  // how much bait it eats
    bool twice = false, cloud = false;
    float lucky = 0, luck = 0;  // 0..1, for the money lures and drinks
    int bag = 0, bag_quality = 0;  // a bonus coin bag from rod luck, its size. 0 is none
    std::uint32_t stars = 0;       // challenge lure: when and where the stars come
};

struct TicketSpot { int number = 0, prize = 0; };
// what the whole ticket is worth: the first five are the winning numbers
std::int64_t ticket_payout(const std::vector<TicketSpot>& list);

bool raining(const std::vector<Spot>& spots, Vec3 at);
const Spot* fish_spot(const std::vector<Spot>& spots, Vec3 at);
// one go of the fish timer. spots and rain only count in the main zone
bool roll_bite(const GameData& game, const Rig& rig, const Level& level, Vec3 bobber, Vec3 angler,
               const std::vector<Spot>& spots, float& failed, std::mt19937& random, Bite& out);
std::string roll_loot(const GameData& game, const std::string& table, std::mt19937& random);
// 5 winning numbers then 20 of yours
std::vector<TicketSpot> roll_ticket(int type, std::mt19937& random);

Variant pack_fish(const Catch& fish);
bool unpack_fish(const Variant& v, Catch& out);
Variant pack_bite(const Bite& bite);
bool unpack_bite(const Variant& v, Bite& out);

}  // namespace chicago
