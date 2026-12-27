// reading the shops out of the scenes. the server does this too, for the prices
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>

#include "hud/shop_data.hpp"
#include "save/boards.hpp"
#include "save/wardrobe.hpp"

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

}  // namespace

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

}  // namespace chicago
