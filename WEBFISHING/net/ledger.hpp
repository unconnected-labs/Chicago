// what the server reckons each player owns. their save is never touched, this is only the servers copy:
// stuff it cant explain just dont count here (no gifting it, no showing it off)
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/variant.hpp"
#include "fishing/fishing.hpp"
#include "save/game_data.hpp"

namespace chicago {

// what things cost and what can be had for free, from the shops and our quests
struct Prices {
    std::map<std::string, int> items, cosmetics;  // the cheapest anywhere
    std::map<std::string, int> lures, baits;  // unlocking them
    std::map<int, int> boxes;  // tacklebox: max bait it gets you, cost
    bool empty() const { return items.empty(); }  // no shop files: dont refuse on price
};
Prices load_prices(const std::filesystem::path& game_dir);

class Ledger {
public:
    // a "wallet" message off the network, gives back how many things got refused
    int apply(const Variant& message, const GameData& game, const Prices& prices);

    // things the server handed out itself
    void grant_item(const std::string& id, float size, int quality);
    void grant_money(std::int64_t amount) { budget_ += amount; }
    void grant_chest(const std::string& id);  // a chest they actualy have
    void grant_ticket(const std::string& id, std::int64_t most);
    void grant_catch(const GameData& game, const std::string& id, float size, int quality, int xp = 0);

    // a gift leaving in a letter. false if its not theirs to give
    bool send(const Variant& entry);

    bool refused(const std::string& cosmetic) const { return bad_cosmetics_.count(cosmetic) > 0; }
    // whether others get to see it on them
    bool shows(const std::string& cosmetic) const;
    bool heard() const { return heard_; }  // theyve sent a wallet at all
    std::int64_t money() const { return money_; }
    // fishing gear: unlocked bait, a lure that does that, rod upgrade levels
    bool has_bait(const std::string& id) const;  // unlocked, and some left
    bool has_lure_effect(const std::string& effect) const;
    int rod_chance() const { return rod_chance_; }
    int rod_luck() const { return rod_luck_; }
    int rod_speed() const { return rod_speed_; }
    // smth we saw them do, toward their quests
    void did(const std::string& action, int times = 1);
    void caught(const GameData& game, const Catch& fish, bool dark);
    int buddy_level() const { return buddy_level_; }
    // one off the hook. nothing left, nothing bites
    void use_bait(const std::string& id);
    std::int64_t bait_left(const std::string& id) const;  // as counted here, -1: not counting yet
    bool holds(const std::string& id) const;
    int level() const { return int(level_); }
    // one gets drunk, gives back what kind. "" if they havent got it
    std::string drink(std::int64_t ref);
    bool has(std::int64_t ref) const { return items_.count(ref) > 0; }
    // theyve got something that places this prop
    bool holds_prop(const std::string& code, const GameData& game) const;

private:
    struct Item { std::string id; double size = 1; std::int64_t quality = 0, count = 1; bool here = true, used = false; std::int64_t swigs = 0, opened = 0; bool unpaid = false; };  // unpaid: no use to anyone till the money adds up
    // turned up with no explanation yet, to be payed for by the money in the same report
    struct Owed { std::int64_t ref, count; };
    struct Quest { std::int64_t tier = 0; std::string title; std::int64_t progress = 0; };
    struct Stock { std::int64_t left = 0, said = 0; };  // said: what their save had last
    void add_xp(std::int64_t amount);
    bool take_grant(const Item& item);
    bool use(const std::string& id);

    std::map<std::int64_t, Item> items_;
    std::vector<Item> grants_;
    std::vector<Owed> owed_;
    std::set<std::string> cosmetics_, bad_cosmetics_;
    std::set<std::string> baits_, lures_;
    int rod_chance_ = 0, rod_luck_ = 0, buddy_level_ = 0, rod_speed_ = 0;
    std::set<std::string> paid_once_;  // quests nothing can count, payed one time
    std::map<std::string, Stock> stock_;
    std::int64_t max_bait_ = 5, level_ = 1, xp_ = 0;
    std::map<std::int64_t, Quest> quests_;
    std::int64_t money_ = 0, reported_ = 0, budget_ = 0;
    int passes_ = 0;  // cosmetics a chest or ring box may give
    bool open_ = true;  // still taking their save as it came in: till its money or a gift goes out
    bool heard_ = false;
};

// the players half: whats changed since last time, cut to fit in packets
struct WalletSent {
    std::map<std::int64_t, std::string> items;  // ref, what it looked like
    std::set<std::string> cosmetics;
    std::int64_t money = 0;
    std::string quests, gear, rank;
    bool any = false;
};
std::vector<Variant> wallet_changes(const Variant& player, WalletSent& sent);

}  // namespace chicago
