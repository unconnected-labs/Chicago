// the parts of Resources/*/*.tres that the save system needs
#pragma once
#include <vector>
#include <filesystem>
#include <map>
#include <string>

#include "render/color.hpp"

namespace chicago {

struct GameData {
    struct Item {
        std::string category = "none", loot_table = "none", prop_code;
        // what fishing and selling use
        std::string name, catch_blurb, description;
        mutable std::string icon;  // under the game folder, an animated one is stepped by the game
        std::vector<std::string> frames;  // of an AnimatedTexture
        float fps = 0;
        int tier = 0, obtain_xp = 30;
        std::string help_text;  // what a click does, shown bottom right
        float catch_difficulty = 1, loot_weight = 1, average_size = 75, sell_value = 5, hold_offset = 0, arm_value = 0;
        bool generate_worth = true, can_be_sold = true, unselectable = false, unrenamable = false, rare = false, uses_size = true, stackable = false, alive = true;
        int max_stacks = 99;
    };
    struct Cosmetic {
        Color main_color{1, 1, 1, 1};
        std::string category, name, desc, title, icon;
        bool chest_reward = false;
    };
    // by file name without ".tres", ordered, so journals come out as the original writes them
    std::map<std::string, Item> items;
    std::map<std::string, Cosmetic> cosmetics;
};

GameData load_game_data(const std::filesystem::path& game_dir);

}  // namespace chicago
