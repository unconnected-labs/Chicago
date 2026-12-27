#include "save/wardrobe.hpp"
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

std::string unquoted(std::string v) {
    if (v.size() < 2 || v.front() != '"' || v.back() != '"') return v;
    std::string out;
    for (std::size_t i = 1; i + 1 < v.size(); ++i) {
        if (v[i] == '\\' && i + 2 < v.size()) {
            const char next = v[++i];
            out += next == 'n' ? '\n' : next == 't' ? '\t' : next;
        } else {
            out += v[i];
        }
    }
    return out;
}

// the strings of a ["a", "b"] array
std::vector<std::string> strings(const std::string& v) {
    std::vector<std::string> out;
    for (std::size_t at = 0; (at = v.find('"', at)) != std::string::npos;) {
        std::size_t end = at + 1;
        while (end < v.size() && v[end] != '"') end += v[end] == '\\' ? 2 : 1;
        if (end >= v.size()) break;
        out.push_back(v.substr(at + 1, end - at - 1));
        at = end + 1;
    }
    return out;
}

// without the [color] and [wave] tags of RichTextLabel
std::string plain(const std::string& s) {
    std::string out;
    bool tag = false;
    for (const char c : s) {
        if (c == '[') tag = true;
        else if (c == ']') tag = false;
        else if (!tag) out += c;
    }
    return out;
}

struct Node { std::string name, parent; std::map<std::string, std::string> props; };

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

ShopSetup load_shop(const std::filesystem::path& game_dir, const std::string& id) {
    static const std::map<std::string, std::string> kFiles{
        {"sell", "sell_shop"},           {"sell_alt", "sell_shop_tiny"},  {"general_shop", "general_shop"},
        {"progression_shop", "progression_shop"}, {"vending", "vending_shop"}, {"spectral", "spectral_shop"},
        {"boat", "boat_shop"},           {"bait_shop", "bait_shop"},      {"quest_board", "quest_board"}};
    ShopSetup shop;
    const auto file = kFiles.find(id);
    if (file == kFiles.end()) return shop;
    const std::filesystem::path dir = game_dir / "Scenes/HUD/Shop/ShopSetups";
    std::ifstream in(dir / (file->second + ".tscn"));
    std::map<std::string, std::string> resources;
    std::vector<Node> nodes;
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("[ext_resource path=\"res://", 0) == 0) {
            const std::size_t end = line.find('"', 26), at = line.find(" id=");
            if (end != std::string::npos && at != std::string::npos)
                resources[line.substr(at + 4, line.find(']', at) - at - 4)] = line.substr(26, end - 26);
        } else if (line.rfind("[node ", 0) == 0) {
            auto attribute = [&](const char* key) {
                const std::size_t at = line.find(std::string(key) + "=\"");
                if (at == std::string::npos) return std::string();
                const std::size_t from = at + std::string(key).size() + 2;
                return line.substr(from, line.find('"', from) - from);
            };
            nodes.push_back({attribute("name"), attribute("parent"), {}});
        } else if (const std::size_t equals = line.find(" = "); equals != std::string::npos && !nodes.empty()) {
            nodes.back().props[line.substr(0, equals)] = line.substr(equals + 3);
        }
    }
    auto path_of = [&](const std::string& v) {
        const std::size_t at = v.find("ExtResource( ");
        if (at == std::string::npos) return std::string();
        const std::size_t from = at + 13;
        return resources[v.substr(from, v.find(' ', from) - from)];
    };
    auto text = [](const Node& n, const char* key) {
        const auto found = n.props.find(key);
        return found == n.props.end() ? std::string() : unquoted(found->second);
    };
    auto number = [&](const Node& n, const char* key, int otherwise) {
        const std::string v = text(n, key);
        return v.empty() ? otherwise : int(std::strtol(v.c_str(), nullptr, 10));
    };
    std::map<std::string, std::size_t> at;  // category node name
    for (const Node& n : nodes) {
        if (n.parent.empty()) {
            // the small sell shop is the other one with its own words
            shop.title = text(n, "shop_title");
            shop.greet = strings(text(n, "dialogue_open"));
            shop.thanks = strings(text(n, "dialogue_buy"));
        } else if (n.parent == ".") {
            ShopSetup::Category c;
            c.title = text(n, "category_title");
            const int replace = number(n, "replace", 0);
            c.restock = replace == 4;
            c.sell = replace == 2;
            c.quests = replace == 3;
            c.loan_lock = number(n, "loan_level_lock", 0);
            at[n.name] = shop.categories.size();
            shop.categories.push_back(std::move(c));
        } else if (const auto category = at.find(n.parent); category != at.end()) {
            ShopSetup::Category& c = shop.categories[category->second];
            const auto script_of = n.props.find("script");
            const std::string script = script_of == n.props.end() ? std::string() : path_of(script_of->second);
            if (script.empty()) {
                c.camp = true;  // loan_button.tscn
                continue;
            }
            ShopSetup::Entry e;
            const std::string kind = std::filesystem::path(script).stem().string();
            using K = ShopSetup::Kind;
            e.kind = kind == "button_cosmetic_unlock" ? K::Cosmetic
                     : kind == "button_lure_unlock"   ? K::Lure
                     : kind == "button_bait_unlock"   ? K::License
                     : kind == "button_rod_upgrade"   ? K::Upgrade
                     : kind == "button_bait_max_up"   ? K::BaitUp
                     : kind == "button_stamina_add"   ? K::Stamina
                                                      : K::Item;
            for (const char* key : {"item_id", "cosmetic_unlock", "lure_add", "bait_add"})
                if (e.id.empty()) e.id = text(n, key);
            e.name = text(n, "slot_name");
            if (const auto i = n.props.find("icon"); i != n.props.end()) e.icon = path_of(i->second);
            e.desc = text(n, "slot_desc");
            e.warning = plain(text(n, "custom_warning"));
            e.tag = text(n, "tag_require");
            e.tag_warning = text(n, "tag_warning");
            e.require = strings(text(n, "item_require"));
            e.cost = number(n, "cost", 0);
            e.level = number(n, "level_require", -1);
            e.loan = number(n, "loan_level_require", -1);
            e.type = std::clamp(number(n, "type", 0), 0, 6);
            e.max_add = number(n, "max_add", 0);
            e.max_req = number(n, "max_req", 0);
            e.max_owned = number(n, "max_item_owned", -1);
            e.no_duplicates = text(n, "item_no_duplicates") == "true";
            c.entries.push_back(std::move(e));
        }
    }
    // the dark shades are sold beside the shades, for the same price
    for (auto& category : shop.categories)
        for (std::size_t i = 0; i < category.entries.size(); ++i)
            if (category.entries[i].id == "accessory_shades") {
                ShopSetup::Entry dark = category.entries[i];
                dark.id = "accessory_shades_dark";
                category.entries.insert(category.entries.begin() + std::ptrdiff_t(i) + 1, std::move(dark));
                break;
            }
    if (id == "general_shop") {
        // the store's one shelf of faces, parted by kind
        for (std::size_t i = 0; i < shop.categories.size(); ++i) {
            if (shop.categories[i].title != "face") continue;
            const ShopSetup::Category face = shop.categories[i];
            std::vector<ShopSetup::Category> parts;
            for (const auto& [prefix, title] : {std::pair{"eye_", "eyes"}, {"nose_", "noses"}, {"mouth_", "mouths"}}) {
                ShopSetup::Category part = face;
                part.title = title;
                std::erase_if(part.entries, [&](const ShopSetup::Entry& e) { return !e.id.starts_with(prefix); });
                parts.push_back(std::move(part));
            }
            shop.categories.erase(shop.categories.begin() + std::ptrdiff_t(i));
            shop.categories.insert(shop.categories.begin() + std::ptrdiff_t(i), parts.begin(), parts.end());
            break;
        }
        ShopSetup::Category c;
        c.title = "nexus accessories";
        for (const auto& [item, cost] : {std::pair{"earring1", 150}, {"earring2", 250}, {"earring3", 350},
                                         {"earring1_gold", 400}, {"earring2_gold", 550}, {"earring3_gold", 700},
                                         {"collar_fish", 600}, {"collar_paw", 600}}) {
            ShopSetup::Entry e;
            e.kind = ShopSetup::Kind::Cosmetic;
            e.id = std::string("accessory_nexus_") + item, e.cost = cost, e.level = e.loan = -1;
            e.max_owned = -1;
            c.entries.push_back(std::move(e));
        }
        shop.categories.push_back(std::move(c));
        // PennysCosmetics by kind, the wizard hat goes among the hats
        std::vector<ShopSetup::Entry> extra_hats;
        for (const auto& f : wardrobe_lines(game_dir)) {
            if (f[0] != "item" && f[0] != "dyed") continue;
            ShopSetup::Entry e;
            e.kind = ShopSetup::Kind::Cosmetic;
            e.id = f[1], e.cost = std::atoi(f[5].c_str()), e.level = e.loan = -1;
            e.max_owned = -1;
            if (f[2] == "hat") {
                extra_hats.push_back(std::move(e));
                continue;
            }
            const std::string title = f[0] == "dyed" ? "hoodies" : f[2] == "overshirt" ? "sweaters"
                                      : f[2] == "tail" ? "tails" : f[2] == "eye" ? "eyes" : "mouths";
            auto found = std::find_if(shop.categories.begin(), shop.categories.end(),
                                      [&](const ShopSetup::Category& k) { return k.title == title; });
            if (found == shop.categories.end()) {
                ShopSetup::Category made;
                made.title = title;
                found = shop.categories.insert(shop.categories.end(), std::move(made));
            }
            found->entries.push_back(std::move(e));
        }
        for (auto& category : shop.categories)
            if (category.title == "hats")
                category.entries.insert(category.entries.end(), extra_hats.begin(), extra_hats.end());
        // the fishing cap sits with the other hats
        for (ShopSetup::Category& category : shop.categories)
            if (category.title == "hats") {
                ShopSetup::Entry e;
                e.kind = ShopSetup::Kind::Cosmetic;
                e.id = "hat_twi_fishing_cap", e.cost = 150, e.level = e.loan = -1;
                e.max_owned = -1;
                category.entries.push_back(std::move(e));
                break;
            }
    }
    if (id == "general_shop") {
        ShopSetup::Category c;
        c.title = "skateboards";
        for (int board = 0; board < 5; ++board) {
            ShopSetup::Entry e;
            e.kind = ShopSetup::Kind::Item;
            e.id = kBoardIds[board], e.cost = kBoardCost[board], e.level = e.loan = -1;
            e.max_owned = 1;
            c.entries.push_back(std::move(e));
        }
        shop.categories.push_back(std::move(c));
    }
    if (id == "boat") {  // the park's pieces are sold down at the dock
        ShopSetup::Category park;
        park.title = "skate park";
        for (const auto& [item, cost] : {std::pair{"skate_ramp", 200}, {"skate_block", 250}, {"skate_curve", 300},
                                         {"skate_stairs", 350}, {"skate_boostring", 500}, {"skate_boostpark", 1200}}) {
            ShopSetup::Entry e;
            e.kind = ShopSetup::Kind::Item;
            e.id = item, e.cost = cost, e.level = e.loan = -1;
            e.max_owned = 1;
            park.entries.push_back(std::move(e));
        }
        shop.categories.push_back(std::move(park));
    }
    if (id == "vending" || id == "general_shop") {
        ShopSetup::Category c;
        c.title = "misc";
        auto home = std::find_if(shop.categories.begin(), shop.categories.end(),
                                 [](const ShopSetup::Category& k) { return k.title == "misc"; });
        using Stock = std::vector<std::pair<const char*, int>>;
        for (const auto& [item, cost] : id == "vending"
                 ? Stock{{"potion_coffee", 15}, {"potion_milk", 3}, {"potion_fizz", 10}}
                 : Stock{{"flashlight", 150}, {"battery", 30}, {"lantern", 300}, {"oil", 90}}) {
            ShopSetup::Entry e;
            e.kind = ShopSetup::Kind::Item;
            e.id = item, e.cost = cost, e.level = e.loan = -1;
            e.max_owned = e.id == "flashlight" || e.id == "lantern" ? 1 : -1;  // one is plenty
            c.entries.push_back(std::move(e));
        }
        // into the store's own "misc" where there is one
        if (home != shop.categories.end())
            home->entries.insert(home->entries.end(), c.entries.begin(), c.entries.end());
        else
            shop.categories.push_back(std::move(c));
    }
    for (std::string& line : shop.greet) line = plain(line);
    for (std::string& line : shop.thanks) line = plain(line);
    if (shop.title.empty() && !shop.categories.empty()) shop.title = "shop";
    // sell_shop_tiny.tscn instances sell_shop.tscn and changes its words
    if (id == "sell_alt") {
        ShopSetup base = load_shop(game_dir, "sell");
        if (!shop.greet.empty()) base.greet = shop.greet, base.thanks = shop.thanks;
        return base;
    }
    constexpr std::pair<const char*, int> kVoices[]{{"sell", 1}, {"general_shop", 4}, {"progression_shop", 2},
                                                    {"boat", 3}};
    for (const auto& [name, voice] : kVoices)
        if (id == name) shop.voice = "Sounds/npc_voice_" + std::to_string(voice) + ".ogg";
    return shop;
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
