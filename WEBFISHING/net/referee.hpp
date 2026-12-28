// server authority over movement
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <random>
#include <vector>

#include "fishing/fishing.hpp"
#include "fishing/odds.hpp"
#include "net/ledger.hpp"
#include "net/sim.hpp"
#include "net/spots.hpp"

namespace chicago {

class Referee {
public:
    explicit Referee(std::filesystem::path zones);

    void add(std::uint64_t id) { players_[id]; }
    void remove(std::uint64_t id) { players_.erase(id), propped_.clear(); }
    // real time passing: each player may only move as many ticks as have gone by
    void update(float dt);

    // a change of zone or a way back home
    bool warp(std::uint64_t id, const std::string& zone, const std::string& spawn, const Variant* at,
              const std::vector<Spot>& spots);
    void inputs(std::uint64_t id, const Variant& list);
    void respawn(std::uint64_t id);
    void props(std::uint64_t id, const Variant& list);  // what they have placed
    void host_props(const Variant& list);  // the host's own, taken as they come
    Variant placed(std::uint64_t id) const;  // what of theirs stands, for everyone else
    void punch(std::uint64_t by, Vec3 from, float yaw, const std::string& zone, bool super);
    // "Griefable: Disallowed": gloves pass them by
    void spare(std::uint64_t id, bool spared);
    // whether that player could have cast to `at` from where they are
    bool can_reach(std::uint64_t id, Vec3 at) const;
    // moves everyone whose inputs have arrived, each on whichever thread is free
    void run();

    // drinking smth they have, the boost runs out on the servers clock too
    void drink(std::uint64_t id, std::int64_t ref);
    // they popped a challenge lure star
    void star(std::uint64_t id, int star);
    void spent(std::uint64_t id, std::int64_t serial);  // a scratched ticket, never again
    void threw(std::uint64_t id, int punches);
    // the day's clock, for the night quests
    void set_time(float ticks) { dark_ = ticks > 11800 && ticks < 23600, phase_ = day_phase(ticks); }
    // a line in the water, or pulled out of it
    void line(std::uint64_t id, const Variant& message);
    // the reel was won: the fish is theirs, unless that was faster than any reel
    bool landed(std::uint64_t id);
    bool anyone_fishing() const {
        for (const auto& [id, p] : players_)
            if (p.fishing) return true;
        return false;
    }
    // their inventory and money changing. how many things didnt add up
    int wallet(std::uint64_t id, const Variant& message);
    // takes out of a letter whatever isnt theirs to give, and marks the rest as the other ones
    int post(std::uint64_t from, std::uint64_t to, Variant& letter);
    bool keeps_books() { return data() != nullptr; }  // no game files, nothing to check against
    const Ledger* ledger(std::uint64_t id) const {
        const auto found = players_.find(id);
        return found == players_.end() ? nullptr : &found->second.ledger;
    }
    // runs everyones fish timer, gives back who got a bite
    std::vector<std::pair<std::uint64_t, Variant>> fish(float dt, const std::vector<Spot>& spots);
    // digs, scratch tickets, chests, buddies. nothing back means no
    std::optional<Variant> roll(std::uint64_t id, const Variant& ask, const std::vector<Spot>& spots);
    // the answer to the keys handled since the last one
    std::optional<Variant> ack(std::uint64_t id);
    bool where(std::uint64_t id, Vec3& position, std::string& zone) const;
    // what of a chalk message this player may draw
    bool chalk(std::uint64_t id, const Variant& data, Variant& allowed);

private:
    struct Prop { std::string code; Vec3 at; float yaw; std::string zone; };
    struct Player {
        Mover mover;
        bool spared = false;
        std::vector<MoveInput> queued;
        std::string zone;  // empty until placed
        std::uint32_t seq = 0;
        float credit = 30;
        bool drowned = false, fresh = false;
        std::vector<Prop> props;
        std::map<std::string, Vec3> left;  // where each zone was left from
        struct Return { std::string zone; Vec3 at, entry; };
        std::vector<Return> returns;  // the flags travelled by, newest last
        // fishing
        bool fishing = false, hooked = false;  // hooked: nothing more bites till the line comes in
        Vec3 bobber{};
        bool cloud = false;  // their rain lure rolled a cloud thats not out yet
        Rig rig;
        float failed = 0, wait = 0;
        std::string dry;  // bait they cast with that we count none of, to tell them
        // what theyve drunk and the seconds it has left
        Brewed speedy, bouncy, lucky;
        float speedy_left = 0, bouncy_left = 0, lucky_left = 0;
        // how many more of each roll they can have right now
        float digs = 3, tickets = 3, chests = 3, buddies = 0;
        std::vector<Vec3> dug;
        // scratch tickets by serial: what each rolled, and the ones used up
        std::map<std::int64_t, Variant> rolled;
        std::set<std::int64_t> used_up;
        // challenge lure: what a star of this catch pays, how many popped, seconds since the bite
        int star_worth = 0;
        std::uint32_t star_seed = 0, stars_paid = 0;
        float star_time = 0;
        int bounces = 0;
        // whats on the hook, and how long its been fought
        std::optional<Bite> on_hook;
        float fought = 0, least = 0;
        Ledger ledger;
    };
    const GameData* data();
    const Level* level(const std::string& zone);
    const Level* level_for(Player& player);
    static std::vector<Prop> read_props(const Variant& list);

    std::filesystem::path zones_;
    std::map<std::string, std::unique_ptr<Level>> levels_;
    // each zone with everybodys props standing in it, built again when any change
    std::map<std::string, std::unique_ptr<Level>> propped_;
    std::vector<Prop> host_;
    std::multimap<std::string, std::string> shapes_;  // zones/props.txt
    std::map<std::uint64_t, Player> players_;
    std::optional<GameData> data_;
    Prices prices_;
    bool no_data_ = false, dark_ = false;
    int phase_ = -1;
    std::mt19937 random_{std::random_device{}()};
};

}  // namespace chicago
