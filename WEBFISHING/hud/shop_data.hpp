// the shops (HUD/Shop/ShopSetups/*.tscn), read from the decompiled scenes
#pragma once
#include <cmath>
#include <string_view>
#include <utility>
#include <filesystem>
#include <string>
#include <vector>

#include "save/game_data.hpp"
#include "core/variant.hpp"

namespace chicago {

// what the next level of an upgrade costs, by the level youre on
inline constexpr int kUpgradeCost[]{100, 350, 1000, 5000, 10000, 12500, 17500, 25000, 30000, 40000, 50000};

// what filling a bait back up costs, by how empty it is (PlayerData.BAIT_DATA)
inline int restock_cost(std::string_view bait, std::int64_t have, std::int64_t most) {
    constexpr std::pair<std::string_view, int> kFull[]{{"cricket", 20},  {"leech", 50},     {"minnow", 100},
                                                       {"squid", 200},   {"nautilus", 500}, {"gildedworm", 1200}};
    for (const auto& [id, cost] : kFull)
        if (id == bait) return int(std::ceil(float(cost) * (1 - float(have) / float(most))));
    return 0;  // worms
}

struct ShopSetup {
    enum class Kind { Item, Cosmetic, Lure, License, Upgrade, BaitUp, Stamina };
    struct Entry {
        Kind kind = Kind::Item;
        std::string id, name, desc, warning, tag, tag_warning, icon;
        std::vector<std::string> require;  // items handed over
        int cost = 0, level = -1, loan = -1, type = 0, max_add = 0, max_req = 0, max_owned = -1;
        bool no_duplicates = false;
    };
    struct Category {
        std::string title;
        bool restock = false, sell = false, camp = false, quests = false;
        int loan_lock = 0;
        std::vector<Entry> entries;
    };
    std::string title, voice;  // voice: under the game folder
    std::vector<std::string> greet, thanks;
    std::vector<Category> categories;
    bool empty() const { return title.empty(); }
};

// `id` is a shop_id of shop.gd ("sell", "general_shop", ...)
ShopSetup load_shop(const std::filesystem::path& game_dir, const std::string& id);

// what an entry shows and whether it can be bought now
struct Offer {
    std::string name, desc, icon, price;
    Color tint{1, 1, 1, 1};
    int cost = 0;
    bool owned = false, locked = false, hidden = false;  // hidden: not yet unlocked by camp tier
};
Offer offer(const ShopSetup::Entry& entry, const Variant& player, const GameData& game);
// takes the money and hands over the goods
std::string buy(const ShopSetup::Entry& entry, Variant& player, const GameData& game);

void add_item(Variant& player, const GameData& game, const std::string& id);

// the camp tier's loan (loan_button.gd)
struct Camp { int tier = 0, pay = 0, left = 0, total = 1; };
Camp camp(const Variant& player);
bool pay_camp(Variant& player, const GameData& game);

// the questboard's claim (_complete_quest)
std::string claim_quest(Variant& player, const GameData& game, std::int64_t id);

}  // namespace chicago
