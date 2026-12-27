#include "save/saves.hpp"
#include "hud/shop_data.hpp"
#include "player/character.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <random>

#include "fishing/fishing.hpp"

namespace chicago {
namespace {

std::int64_t whole(const Variant* v, std::int64_t otherwise = 0) { return v ? v->as_int() : otherwise; }

Variant& list(Variant& player, const char* key) {
    if (!player.find(key)) player.set(key, Variant::array());
    return *player.find(key);
}

bool has(const Variant& player, const char* key, const std::string& id) {
    const Variant* v = player.find(key);
    return v && v->contains(id);
}

int count_of(const Variant& player, const std::string& id) {
    int n = 0;
    if (const Variant* inventory = player.find("inventory"))
        for (const Variant& e : inventory->items())
            if (const Variant* own = e.find("id"); own && own->as_string() == id)
                n += int(std::max<std::int64_t>(whole(e.find("count"), 1), 1));
    return n;
}

struct Named { const char *id, *name, *icon, *desc; };
constexpr Named kBait[]{{"cricket", "Crickets", "3", ""}, {"leech", "Leeches", "4", ""},
                        {"minnow", "Minnows", "5", ""},   {"squid", "Squid", "6", ""},
                        {"nautilus", "Nautiluses", "7", ""}, {"gildedworm", "Gilded Worm", "25", ""},
                        {"worms", "Worms", "2", ""}};
constexpr Named kLures[]{
    {"fly_hook", "Fly Hook", "10", "Catches have a higher chance of being smaller fish"},
    {"lucky_hook", "Lucky Hook", "11", "Gain a small amount of cash on every catch"},
    {"patient_lure", "Patient Lure", "12", "Catches wait for your input before beginning to reel in"},
    {"quick_jig", "Quick Jig", "13", "Reel Quicker and gain Rod Power"},
    {"salty_lure", "Salty Lure", "19", "Always catch Saltwater fish, no matter the body of water."},
    {"fresh_lure", "Fresh Lure", "21", "Always catch Freshwater fish, no matter the body of water."},
    {"efficient_lure", "Efficient Lure", "14", "Chance to not consume bait on catch"},
    {"magnet_lure", "Magnet Lure", "15", "Higher chance of catching treasure (and garbage...)"},
    {"large_lure", "Large Lure", "16", "Higher chance of catching bigger fish"},
    {"attractive_angler", "Attractive Angler", "17", "Higher catch chance"},
    {"sparkling_lure", "Sparkling Lure", "18", "Higher chance of catching greater tiers of fish"},
    {"double_hook", "Double Hook", "20", "Low Chance of doubling fish on catch"},
    {"gold_hook", "Golden Hook", "22", "Higher chance of catching extremely rare fish"},
    {"challenge_lure", "Challenge Lure", "23", "Popups appear during the fishing minigame"},
    {"rain_lure", "Shower Lure", "24", "On catch, small chance to summon a tiny rainstorm above you."}};

template <std::size_t N>
const Named* named(const Named (&table)[N], const std::string& id) {
    for (const Named& n : table)
        if (id == n.id) return &n;
    return nullptr;
}

// button_rod_upgrade.gd
struct Upgrade { const char *title, *key, *what; int max; };
constexpr Upgrade kUpgrades[]{{"Rod Power", "rod_power", "Increase Rod Power ", 8},
                              {"Rod Speed", "rod_speed", "Increase Rod Reel Speed ", 5},
                              {"Rod Chance", "rod_chance", "Increase Rod Catch Chance ", 5},
                              {"Tacklebox Upgrade", "max_bait", "Increase Max Bait ", 9},
                              {"Buddy Quality Upgrade", "buddy_level", "Increase your Fishing Buddy's Fishing Highest Quality ", 5},
                              {"Buddy Speed Upgrade", "buddy_speed", "Increase your Fishing Buddy's Catch Speed ", 5},
                              {"Rod Luck", "rod_luck", "Increase Rod Luck (Chance of catching bonus loot) ", 5}};
constexpr int kUpgradeCost[]{100, 350, 1000, 5000, 10000, 12500, 17500, 25000, 30000, 40000, 50000};

int upgrade_level(const Variant& player, int type) {
    if (type == 3) return std::max(int(whole(player.find("max_bait"), 5) / 5) - 1, 0);
    return int(whole(player.find(kUpgrades[type].key)));
}

std::string upgrade_value(int type, int level) {
    constexpr int kPower[]{1, 3, 10, 20, 35, 50, 70, 90, 125, 125};
    constexpr const char* kQuality[]{"Normal", "Shining", "Glistening", "Opulent", "Radiant", "Alpha", "Alpha"};
    if (type == 0) return std::to_string(kPower[std::clamp(level, 0, 9)]);
    if (type == 3) return std::to_string(std::min(5 * (level + 1), 50));
    if (type == 4) return kQuality[std::clamp(level, 0, 6)];
    if (type == 5) return std::to_string(std::clamp(level + 1, 1, 6));
    return std::to_string(std::clamp(level, 0, 5));
}

constexpr int kLoan[]{250, 2500, 10000, 10000};

}  // namespace

std::string claim_quest(Variant& player, const GameData& game, std::int64_t id) {
    Variant* quests = player.find("quests");
    if (!quests) return {};
    auto& all = quests->pairs();
    const auto found = std::find_if(all.begin(), all.end(), [&](const auto& q) { return q.first.as_int() == id; });
    if (found == all.end()) return {};
    Variant& q = found->second;
    const std::int64_t progress = whole(q.find("progress")), goal = whole(q.find("goal_amt"), 1),
                       tier = whole(q.find("tier")), max_level = whole(q.find("max_level"), -1);
    if (progress < goal) return {};
    auto real = [&](const char* key) { const Variant* v = q.find(key); return v ? v->as_real() : 0.0; };
    const double gold = real("gold_reward"), xp = real("xp_reward");
    player.set("money", Variant(std::int64_t(whole(player.find("money")) + std::llround(gold))));
    q.set("progress", Variant(std::int64_t(progress - goal)));
    const Variant* rewards = q.find("rewards");
    if (rewards && std::int64_t(rewards->items().size()) > tier) {
        std::string reward = rewards->items()[std::size_t(tier)].as_string();
        if (reward.starts_with("$")) add_item(player, game, reward.substr(1));
        else if (reward.starts_with("*")) unlock_cosmetic(player, reward.substr(1)), unlock_cosmetic(player, "s" + reward.substr(1));
        else if (!reward.empty()) unlock_cosmetic(player, reward);
    }
    if (tier < 9) {
        q.set("tier", Variant(std::int64_t(tier + 1)));
        const Variant* goals = q.find("goal_array");
        const bool listed = goals && std::int64_t(goals->items().size()) > tier + 1;
        q.set("goal_amt", listed ? goals->items()[std::size_t(tier + 1)] : Variant(std::int64_t(goal * 2)));
        q.set("gold_reward", Variant(std::int64_t(std::ceil(gold * 2))));
        q.set("xp_reward", Variant(std::int64_t(std::ceil(xp * 2))));
    }
    if (max_level != -1 && max_level <= whole(q.find("tier"))) {
        all.erase(found);
        if (id >= 900001 && id <= 900200) {  // one of ours: the next goes up
            Variant done = player.find("chicago_quests_done") ? *player.find("chicago_quests_done") : Variant::array();
            done.items().push_back(Variant(id));
            player.set("chicago_quests_done", std::move(done));
            top_up_quests(player);
        }
    }
    add_xp(player, std::int64_t(xp));
    return "quest claimed!";
}

Offer offer(const ShopSetup::Entry& e, const Variant& player, const GameData& game) {
    Offer o;
    o.name = e.name;
    o.desc = e.desc;
    o.cost = e.cost;
    o.icon = e.icon;
    using K = ShopSetup::Kind;
    switch (e.kind) {
    case K::Item: {
        const auto found = game.items.find(e.id);
        if (found != game.items.end()) {
            o.name = found->second.name, o.desc = found->second.description, o.icon = found->second.icon;
        }
        const int have = count_of(player, e.id);
        o.owned = (e.no_duplicates && have > 0) || (e.max_owned != -1 && have >= e.max_owned);
        break;
    }
    case K::Cosmetic: {
        const auto found = game.cosmetics.find(e.id);
        if (found != game.cosmetics.end()) {
            const GameData::Cosmetic& c = found->second;
            o.name = c.name, o.desc = c.desc + "\n" + c.category, o.icon = c.icon;
            o.tint = {c.main_color.r * 0.9f, c.main_color.g * 0.9f, c.main_color.b * 0.9f, 1};
        }
        o.owned = has(player, "cosmetics_unlocked", e.id);
        break;
    }
    case K::Lure:
        if (const Named* n = named(kLures, e.id)) {
            o.name = n->name;
            o.icon = std::string("Assets/Textures/UI/bait_icons") + n->icon + ".png";
            o.desc = std::string("Unlocks the ") + n->name + " lure:\n\n" + n->desc;
        }
        o.owned = has(player, "lure_unlocked", e.id);
        break;
    case K::License:
        if (const Named* n = named(kBait, e.id)) o.icon = std::string("Assets/Textures/UI/bait_icons") + n->icon + ".png";
        o.owned = has(player, "bait_unlocked", e.id);
        break;
    case K::Upgrade: {
        const Upgrade& u = kUpgrades[e.type];
        const int level = upgrade_level(player, e.type);
        o.cost = kUpgradeCost[std::clamp(level, 0, 10)];
        if (e.type == 4) o.cost = int(std::ceil(o.cost * 1.5)) + 200;
        if (e.type == 5) o.cost = int(std::ceil(o.cost * 1.5)) + 150;
        o.name = std::string(u.title) + " " + std::to_string(level + 1);
        o.desc = u.what + std::string("from ") + upgrade_value(e.type, level) + " > " + upgrade_value(e.type, level + 1);
        if (level >= u.max) o.name = std::string(u.title) + " MAX", o.desc = u.what + std::string("MAXED"), o.owned = true;
        break;
    }
    case K::BaitUp:
        o.locked = whole(player.find("max_bait"), 5) < e.max_req;
        o.owned = whole(player.find("max_bait"), 5) > e.max_req;
        break;
    case K::Stamina: {
        const auto stamina = whole(player.find("max_stamina"), 0);
        o.cost = int(std::ceil(double(stamina * stamina) / 8));
        break;
    }
    }
    const std::int64_t money = whole(player.find("money")), rank = whole(player.find("level"), 1);
    if (e.level > 0 && rank < e.level) {
        o.locked = true;
        o.desc += "\nRequires a Rank of " + std::to_string(e.level) + " or higher.\nCurrent Rank: " + std::to_string(rank);
    }
    if (!e.warning.empty()) o.desc += "\n" + e.warning;
    for (const std::string& id : e.require)
        if (count_of(player, id) < int(std::count(e.require.begin(), e.require.end(), id))) o.locked = true;
    if (o.owned) o.desc += "\nAlready Owned.";
    if (!e.tag.empty() && !has(player, "saved_tags", e.tag)) o.locked = true, o.desc += "\n" + e.tag_warning;
    if (o.cost > 0) {
        o.desc += "\nCosts $" + std::to_string(o.cost);
        if (money < o.cost) o.locked = true, o.desc += ". Cannot Afford.";
    }
    o.price = o.owned ? "$MAX" : "$" + std::to_string(o.cost);
    if (e.loan > whole(player.find("loan_level"))) {
        o.locked = o.hidden = true;
        o.name = "UNKNOWN";
        o.desc = "Increase your CAMP TIER to unlock this...";
        o.icon = "Assets/Textures/questionmark.png";
        o.tint = {1, 1, 1, 1};
        o.price = "$???";
    }
    return o;
}

void add_item(Variant& player, const GameData& game, const std::string& id) {
    Variant& inventory = list(player, "inventory");
    if (inventory.items().size() >= 10000 || !game.items.count(id)) return;
    const GameData::Item& item = game.items.at(id);
    if (item.stackable)
        for (Variant& e : inventory.items()) {
            const Variant* own = e.find("id");
            const std::int64_t n = std::max<std::int64_t>(whole(e.find("count"), 1), 1);
            if (own && own->as_string() == id && n < item.max_stacks) {
                e.set("count", Variant(n + 1));
                return;
            }
        }
    static std::mt19937 random{std::random_device{}()};
    inventory.items().push_back(Variant::dictionary({{"id", id}, {"size", 1.0}, {"ref", std::int64_t(random())},
                                                     {"quality", std::int64_t{0}}, {"tags", Variant::array()}}));
}

std::string buy(const ShopSetup::Entry& e, Variant& player, const GameData& game) {
    const Offer o = offer(e, player, game);
    if (o.owned || o.locked) return {};
    // hand over what it asks for
    for (const std::string& id : e.require) {
        auto& items = list(player, "inventory").items();
        const auto found = std::find_if(items.begin(), items.end(), [&](const Variant& v) {
            const Variant* own = v.find("id");
            return own && own->as_string() == id;
        });
        if (found != items.end()) items.erase(found);
    }
    player.set("money", Variant(std::int64_t(whole(player.find("money")) - o.cost)));
    using K = ShopSetup::Kind;
    switch (e.kind) {
    case K::Item: {
        // a new flashlight: the burnt out ones are thrown away
        std::size_t binned = 0;
        if (e.id == "flashlight")
            binned = std::erase_if(list(player, "inventory").items(), [](const Variant& v) {
                const Variant* own = v.find("id");
                return own && own->as_string() == "flashlight_dead";
            });
        add_item(player, game, e.id);
        return o.name + (binned ? " obtained! you threw the burnt out one away" : " obtained!");
    }
    case K::Cosmetic:
        list(player, "cosmetics_unlocked").items().emplace_back(e.id);
        list(player, "new_cosmetics").items().emplace_back(e.id);
        return {};
    case K::Lure:
        list(player, "lure_unlocked").items().emplace_back(e.id);
        return o.name + " lure unlocked";
    case K::License: {
        list(player, "bait_unlocked").items().emplace_back(e.id);
        if (Variant* stock = player.find("bait_inv")) stock->set(e.id.c_str(), Variant(std::int64_t(whole(player.find("max_bait"), 5))));
        const Named* n = named(kBait, e.id);
        return std::string(n ? n->name : "") + " bait unlocked";
    }
    case K::Upgrade: {
        const Upgrade& u = kUpgrades[e.type];
        const int by = e.type == 3 ? 5 : 1;
        player.set(u.key, Variant(std::int64_t(whole(player.find(u.key), e.type == 3 ? 5 : 0) + by)));
        constexpr const char* kSaid[]{"Rod Power Upgraded!",    "Rod Reel Speed Upgraded!",
                                      "Rod Catch Chance Upgraded!", "Max Bait Upgraded!",
                                      "Fishing Buddy Quality Upgraded!", "Fishing Buddy Speed Upgraded!",
                                      "Rod Luck Upgraded!"};
        return kSaid[e.type];
    }
    case K::BaitUp:
        player.set("max_bait", Variant(std::int64_t(e.max_add)));
        return "Max Bait Increased!";
    case K::Stamina:
        player.set("max_stamina", Variant(std::int64_t(whole(player.find("max_stamina")) + 2)));
        return {};
    }
    return {};
}

Camp camp(const Variant& player) {
    Camp c;
    c.tier = int(std::clamp<std::int64_t>(whole(player.find("loan_level")), 0, 3));
    constexpr int kPay[]{10, 100, 500, 500};
    c.pay = kPay[c.tier];
    c.total = kLoan[c.tier];
    c.left = int(std::clamp<std::int64_t>(whole(player.find("loan_left"), c.total), 0, c.total));
    return c;
}

bool pay_camp(Variant& player, const GameData& game) {
    Camp c = camp(player);
    const std::int64_t money = whole(player.find("money"));
    if (c.tier > 2 || money < c.pay) return false;
    player.set("money", Variant(std::int64_t(money - c.pay)));
    int left = c.left - c.pay;
    if (left <= 0) {
        constexpr const char* kIslands[]{"prop_island_tiny", "prop_island_med", "prop_island_big"};
        add_item(player, game, kIslands[c.tier]);
        player.set("loan_level", Variant(std::int64_t(c.tier + 1)));
        left = kLoan[c.tier + 1];
    }
    player.set("loan_left", Variant(std::int64_t(left)));
    return true;
}

}  // namespace chicago
