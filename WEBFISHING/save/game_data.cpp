#include "save/wardrobe.hpp"
#include "save/game_data.hpp"

#include <tuple>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <stdexcept>
#include <system_error>

namespace chicago {
namespace {

std::string unquoted(const std::string& value) {
    if (value.size() < 2 || value.front() != '"') return value;
    // .tres strings escape quotes and backslashes
    std::string out;
    for (std::size_t i = 1; i + 1 < value.size(); ++i) {
        if (value[i] == '\\' && i + 2 < value.size()) {
            const char next = value[++i];
            out += next == 'n' ? '\n' : next == 't' ? '\t' : next;
        } else {
            out += value[i];
        }
    }
    return out;
}

}  // namespace

GameData load_game_data(const std::filesystem::path& game_dir) {
    GameData data;
    std::error_code error;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(game_dir / "Resources", error)) {
        if (entry.path().extension() != ".tres") continue;
        GameData::Item item;
        GameData::Cosmetic cosmetic;
        bool is_item = false, is_cosmetic = false;
        std::ifstream in(entry.path());
        std::map<std::string, std::string> resources;  // ext_resource id to path
        for (std::string line; std::getline(in, line);) {
            if (line.find("item_resource.gd") != std::string::npos) is_item = true;
            if (line.find("cosmetic_resource.gd") != std::string::npos) is_cosmetic = true;
            if (line.rfind("[ext_resource path=\"res://", 0) == 0) {
                const std::size_t end = line.find('"', 26), id = line.find(" id=");
                if (end != std::string::npos && id != std::string::npos)
                    resources[line.substr(id + 4, line.find(']', id) - id - 4)] = line.substr(26, end - 26);
            }
            const std::size_t equals = line.find(" = ");
            if (equals == std::string::npos) continue;
            const std::string key = line.substr(0, equals), value = line.substr(equals + 3);
            if (key == "category") item.category = unquoted(value);
            if (key == "prop_code") item.prop_code = unquoted(value);
            if (key == "loot_table") item.loot_table = unquoted(value);
            if (key == "item_name") item.name = unquoted(value);
            if (key == "help_text") item.help_text = unquoted(value);
            if (key == "catch_blurb") item.catch_blurb = unquoted(value);
            if (key == "item_description") {
                item.description = unquoted(value);
                if (!item.description.empty() && item.description.front() == '"') item.description.erase(0, 1);
            }
            if (key == "icon" && value.rfind("ExtResource( ", 0) == 0)
                item.icon = resources[value.substr(13, value.find(' ', 13) - 13)];
            auto number = [&] { return std::strtof(value.c_str(), nullptr); };
            if (key == "hold_offset") item.hold_offset = number();
            if (key == "arm_value") item.arm_value = number();
            if (key == "stackable") item.stackable = value == "true";
            if (key == "max_stacks") item.max_stacks = int(number());
            if (key == "uses_size") item.uses_size = value != "false";
            if (key == "alive") item.alive = value != "false";
            if (key == "tier") item.tier = int(number());
            if (key == "obtain_xp") item.obtain_xp = int(number());
            if (key == "catch_difficulty") item.catch_difficulty = number();
            if (key == "loot_weight") item.loot_weight = number();
            if (key == "average_size") item.average_size = number();
            if (key == "sell_value") item.sell_value = number();
            if (key == "generate_worth") item.generate_worth = value == "true";
            if (key == "can_be_sold") item.can_be_sold = value == "true";
            if (key == "unselectable") item.unselectable = value == "true";
            if (key == "unrenamable") item.unrenamable = value == "true";
            if (key == "rare") item.rare = value == "true";
            if (key == "category") cosmetic.category = unquoted(value);
            if (key == "chest_reward") cosmetic.chest_reward = value == "true";
            if (key == "name") cosmetic.name = unquoted(value);
            if (key == "desc") cosmetic.desc = unquoted(value);
            if (key == "title") cosmetic.title = unquoted(value);
            if (key == "icon" && value.rfind("ExtResource( ", 0) == 0)
                cosmetic.icon = resources[value.substr(13, value.find(' ', 13) - 13)];
            if (key == "main_color") {
                Color& c = cosmetic.main_color;
                std::sscanf(value.c_str(), "Color( %f, %f, %f, %f )", &c.r, &c.g, &c.b, &c.a);
            }
        }
        const std::string name = entry.path().stem().string();
        // an AnimatedTexture: its frames, the first one shown untill the game steps it
        if (is_item && item.icon.ends_with(".tres")) {
            std::ifstream animated(game_dir / item.icon);
            std::map<std::string, std::string> files;
            int count = 0;
            std::map<int, std::string> frames;
            for (std::string row; std::getline(animated, row);) {
                const std::size_t at = row.find(" id=");
                if (row.rfind("[ext_resource path=\"res://", 0) == 0 && at != std::string::npos)
                    files[row.substr(at + 4, row.find(']', at) - at - 4)] = row.substr(26, row.find('"', 26) - 26);
                int frame = 0;
                char id[32]{};
                if (row.rfind("frames = ", 0) == 0) count = std::atoi(row.c_str() + 9);
                if (row.rfind("fps = ", 0) == 0) item.fps = std::strtof(row.c_str() + 6, nullptr);
                if (std::sscanf(row.c_str(), "frame_%d/texture = ExtResource( %31[0-9]", &frame, id) == 2)
                    frames[frame] = files[id];
            }
            for (const auto& [n, file] : frames)
                if (n < count || count == 0) item.frames.push_back(file);
            if (!item.frames.empty()) item.icon = item.frames.front();
        }
        if (is_item) data.items[name] = item;
        if (is_cosmetic) data.cosmetics[name] = cosmetic;
    }
    if (data.items.empty() || data.cosmetics.empty())
        throw std::runtime_error("no items or cosmetics under " + (game_dir / "Resources").string());
    // the shades as they first came over here, solid: kept beside the real ones
    if (const auto like = data.cosmetics.find("accessory_shades"); like != data.cosmetics.end()) {
        GameData::Cosmetic dark = like->second;
        dark.name = "Dark Shades", dark.desc = "Nobody sees your eyes.", dark.chest_reward = false;
        data.cosmetics["accessory_shades_dark"] = dark;
    }
    // earrings and collars from the Nexus accessory pack, sold in the shop
    for (const auto& [id, name, desc] :
         {std::tuple{"earring1", "Earring", "i always got my earring on"},
          std::tuple{"earring1_gold", "Gold Earring", "i always got my earring on"},
          std::tuple{"earring2", "2 Earrings", "it takes two to tango"},
          std::tuple{"earring2_gold", "2 Gold Earrings", "it takes two to tango"},
          std::tuple{"earring3", "3 Earrings", "rule of threes"},
          std::tuple{"earring3_gold", "3 Gold Earrings", "rule of threes"},
          std::tuple{"collar_fish", "Gold Fish Collar", "Piss Fish"},
          std::tuple{"collar_paw", "Gold Dog Collar", "Who let the dogs out !"}}) {
        GameData::Cosmetic c;
        c.category = "accessory", c.name = name, c.desc = desc;
        c.icon = std::string("engine/assets/items/nexus_") + id + ".png";
        data.cosmetics[std::string("accessory_nexus_") + id] = c;
    }
    // the rabbit pack's species and tails, and the fur and cap pack
    {
        const Color ink{0.0627f, 0.1098f, 0.1922f, 1}, cream{1, 0.8706f, 0.6863f, 1};
        const std::string mods = "engine/assets/mods/", icons = "Assets/Textures/CosmeticIcons/cosmetic_icons";
        const auto add = [&](const char* id, const char* category, const char* name, const char* desc,
                             const std::string& icon, Color tint) {
            GameData::Cosmetic c;
            c.category = category, c.name = name, c.desc = desc, c.icon = icon, c.main_color = tint;
            data.cosmetics[id] = c;
        };
        add("species_rabbit", "species", "Rabbit", "hop hop!", mods + "icon_rabbit.png", ink);
        add("species_lop", "species", "Lop", "hop hop!", mods + "icon_lop.png", ink);
        add("species_bunny", "species", "Bunny", "hop hop!", mods + "icon_bunny.png", ink);
        add("species_lop_bunny", "species", "Lop Bunny", "fop flop!", mods + "icon_lop_bunny.png", ink);
        add("tail_rabbit", "tail", "Rabbit Tail", "wiggle wiggle", mods + "icon_tail.png", ink);
        add("tail_bunny", "tail", "Bunny Tail", "wiggle wiggle (but bigger)", mods + "icon_tail.png", ink);
        add("pattern_siamese", "pattern", "Siamese Pattern", "Pointed!", icons + "61.png", {0, 0, 0, 1});
        add("pattern_wireframe", "pattern", "Wireframe Pattern", "I can see into the matrix", icons + "61.png", {0, 0, 0, 1});
        add("pcolor_twi_cream", "primary_color", "Cream Fur", "Creamy!", icons + "4.png", cream);
        add("scolor_twi_cream", "secondary_color", "Cream Fur", "Creamy!", icons + "4.png", cream);
        add("hat_twi_fishing_cap", "hat", "I Joined To Fish Cap", "Bit fishy...", icons + "34.png",
            {0.027451f, 0.219608f, 0.545098f, 1});
    }
    // PennysCosmetics, the wizard hat and the hoodies in new colours
    for (const auto& f : wardrobe_lines(game_dir)) {
        if (f[0] != "item" && f[0] != "dyed") continue;
        GameData::Cosmetic c;
        c.category = f[2], c.name = f[3], c.desc = f[4], c.icon = f[6];
        c.main_color = Color{std::strtof(f[7].c_str(), nullptr), std::strtof(f[8].c_str(), nullptr),
                             std::strtof(f[9].c_str(), nullptr), 1};
        data.cosmetics[f[1]] = c;
    }
    // our own drinks for the vending machine
    for (const auto& [id, name, desc] :
         {std::tuple{"potion_coffee", "Iced Coffee", "A little pep in your step."},
          std::tuple{"potion_milk", "Milk", "Takes the edge off your buzz without changing your size."},
          std::tuple{"potion_fizz", "Fizzy Pop", "So bubbly you might float for a moment."}}) {
        const auto like = data.items.find("potion_revert");
        if (like == data.items.end()) break;
        GameData::Item item = like->second;
        item.name = name, item.description = desc;
        item.icon = std::string("engine/assets/items/") + (id + 7) + ".png";
        item.frames.clear();
        data.items[id] = item;
    }
    // and a flashlight for the dark, with batteries to keep it going
    for (const auto& [id, name, desc] :
         {std::tuple{"flashlight", "Flashlight", "Click to switch it on. Stays lit while you fish. Runs on batteries, and the bulb will not last forever."},
          std::tuple{"battery", "Batteries", "Click to put fresh batteries in your flashlight."},
          std::tuple{"flashlight_dead", "Burnt Out Flashlight", "Its bulb is gone. A new flashlight replaces it."},
          std::tuple{"lantern", "Oil Lantern", "Lights around you while held. Click to set it down, click again or press interact to take it."},
          std::tuple{"oil", "Cannister", "why is this not used for gas? are we stupid?"}}) {
        const auto like = data.items.find("tambourine");
        if (like == data.items.end()) break;
        GameData::Item item = like->second;
        item.name = name, item.description = desc;
        item.icon = std::string("engine/assets/items/") + id + ".png";
        item.frames.clear();
        if (std::string(id) == "battery" || std::string(id) == "oil") item.stackable = true, item.max_stacks = 99;  // as the bait stations
        if (std::string(id) == "lantern") item.prop_code = "lantern";
        const std::string what = id;  // the corner's "click to ..." words
        item.help_text = what == "lantern" ? "set down" : what == "oil" ? "refill lantern"
                         : what == "flashlight" ? "switch" : what == "battery" ? "reload" : "";
        data.items[id] = item;
    }
    // Lez.SkateFishing's boards, bought rather than handed out
    constexpr std::tuple<const char*, const char*, const char*> kDecks[]{
        {"skateboard", "Skateboard", "Time to shred some gnar."},
        {"skateboard_xkill", "XKill Skateboard", "For those looking to pack some heat."},
        {"skateboard_lexxie", "Lexxie Skateboard", "Ponder no sorrows."},
        {"skateboard_lastlife", "LastLife Skateboard", "Do it or die trying."},
        {"skateboard_naginata", "Naginata Skateboard", "...and so she became something else entirely, something... more..."}};
    for (int i = 0; i < 5; ++i) {
        const auto like = data.items.find("tambourine");
        if (like == data.items.end()) break;
        GameData::Item item = like->second;
        const auto& [id, name, desc] = kDecks[i];
        item.name = name, item.description = desc;
        item.icon = "engine/assets/mods/skate_icon_" + std::to_string(i) + ".png";
        item.frames.clear();
        item.arm_value = 0.1f, item.hold_offset = 0.25f;
        item.help_text = "ride (SPRINT manual, JUMP trick)";
        data.items[id] = item;
    }
    // and its park pieces, sold at the general store
    constexpr std::tuple<const char*, const char*, const char*> kPieces[]{
        {"skate_block", "Skate block", "Staple of any skatepark"},
        {"skate_boostpark", "Boost park", "It's fast, it's fun, it's SkateFishing!"},
        {"skate_boostring", "Boost Ring", "Must be magic..."},
        {"skate_curve", "Curve Grind", "Good luck with this one."},
        {"skate_ramp", "Stair ramp", "A boost for when you need it."},
        {"skate_stairs", "Stair grind", "Send it."}};
    for (const auto& [id, name, desc] : kPieces) {
        const auto like = data.items.find("tambourine");
        if (like == data.items.end()) break;
        GameData::Item item = like->second;
        item.name = name, item.description = desc;
        item.icon = std::string("engine/assets/mods/skate_icon_") + id + ".png";
        item.frames.clear();
        item.category = "furniture", item.prop_code = id, item.help_text = "";
        item.can_be_sold = false;
        data.items[id] = item;
    }
    for (auto& [id, item] : data.items)
        if (id.rfind("chalk_", 0) == 0) item.help_text = "draw (SPRINT big, SNEAK small, X line)";  // no wider than the corner
    return data;
}

}  // namespace chicago
