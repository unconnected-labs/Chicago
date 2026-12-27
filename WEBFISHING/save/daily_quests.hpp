#pragma once
// Chicago's daily quests: one easy, one medium and one hard, drawn by the date
#include "save/starting_save.hpp"

namespace chicago {

#define FISH(n) "res://Assets/Textures/Creatures/creature_main" #n ".png"
#define DAILY(title, action, goal_id, goal, pay, icon) {title, action, goal_id, goal, pay, {}, icon, 1, false}
inline constexpr QuestSpec kDailyEasy[]{
    DAILY("Daily Easy: Catch 8 Creatures", "catch_any", "", 8, 50, FISH(1)),
    DAILY("Daily Easy: Catch 5 Lake Fish", "catch_type", "lake", 5, 50, FISH(2)),
    DAILY("Daily Easy: Catch 5 Ocean Fish", "catch_type", "ocean", 5, 50, FISH(32)),
    DAILY("Daily Easy: Catch 3 Tiny Creatures", "catch_small", "", 3, 50, FISH(15)),
    DAILY("Daily Easy: Catch 3 Huge Creatures", "catch_big", "", 3, 50, FISH(74)),
    DAILY("Daily Easy: Sell 10 Things", "sell", "", 10, 50, FISH(10)),
    DAILY("Daily Easy: Bounce on Mushrooms 5 Times", "bounce", "", 5, 50, FISH(17)),
    DAILY("Daily Easy: Drink a Beverage", "drink", "", 1, 50, FISH(30)),
    DAILY("Daily Easy: Catch 3 Bluegill", "catch", "fish_lake_bluegill", 3, 50, FISH(6)),
    DAILY("Daily Easy: Catch 3 Carp", "catch", "fish_lake_carp", 3, 50, FISH(4)),
};
inline constexpr QuestSpec kDailyMedium[]{
    DAILY("Daily Medium: Catch 25 Creatures", "catch_any", "", 25, 150, FISH(1)),
    DAILY("Daily Medium: Catch 15 Lake Fish", "catch_type", "lake", 15, 150, FISH(2)),
    DAILY("Daily Medium: Catch 15 Ocean Fish", "catch_type", "ocean", 15, 150, FISH(32)),
    DAILY("Daily Medium: Catch 8 Huge Creatures", "catch_big", "", 8, 150, FISH(74)),
    DAILY("Daily Medium: Catch 8 Tiny Creatures", "catch_small", "", 8, 150, FISH(15)),
    DAILY("Daily Medium: Catch 5 Rare Creatures", "catch_hightier", "", 5, 150, FISH(29)),
    DAILY("Daily Medium: Catch 10 Creatures at Night", "catch_night", "", 10, 150, FISH(9)),
    DAILY("Daily Medium: Catch 3 Shining or Better", "catch_shiny", "", 3, 150, FISH(36)),
    DAILY("Daily Medium: Fish Up 8 Pieces of Water Trash", "catch_type", "water_trash", 8, 150, FISH(13)),
    DAILY("Daily Medium: Sell 30 Things", "sell", "", 30, 150, FISH(10)),
};
inline constexpr QuestSpec kDailyHard[]{
    DAILY("Daily Hard: Catch 70 Creatures", "catch_any", "", 70, 400, FISH(1)),
    DAILY("Daily Hard: Catch 40 Lake Fish", "catch_type", "lake", 40, 400, FISH(2)),
    DAILY("Daily Hard: Catch 40 Ocean Fish", "catch_type", "ocean", 40, 400, FISH(32)),
    DAILY("Daily Hard: Catch 15 Rare Creatures", "catch_hightier", "", 15, 400, FISH(29)),
    DAILY("Daily Hard: Catch 10 Shining or Better", "catch_shiny", "", 10, 400, FISH(36)),
    DAILY("Daily Hard: Catch 25 Creatures at Night", "catch_night", "", 25, 400, FISH(9)),
    DAILY("Daily Hard: Catch 20 Huge Creatures", "catch_big", "", 20, 400, FISH(74)),
    DAILY("Daily Hard: Catch 2 Treasure Chests", "catch_treasure", "", 2, 400, FISH(8)),
    DAILY("Daily Hard: Sell 80 Things", "sell", "", 80, 400, FISH(10)),
};
#undef DAILY
#undef FISH

}  // namespace chicago
