// generated from _reset_save in Scenes/Singletons/playerdata.gd
#pragma once
#include <array>

namespace chicago {

struct QuestSpec {
    const char* title;
    const char* action;
    const char* goal_id;
    int goal;          // 0: the [1, 5] tiers
    int reward;
    std::array<const char*, 2> rewards;
    const char* icon;
    int max_level;
    bool hidden;
};

inline constexpr std::array<QuestSpec, 40> kStartingQuests{{
    {"Catch Lake Fish", "catch_type", "lake", 5, 25, {}, "res://Assets/Textures/Creatures/creature_main1.png", -1, false},
    {"Catch Ocean Fish", "catch_type", "ocean", 5, 30, {}, "res://Assets/Textures/Creatures/creature_main32.png", -1, false},
    {"Catch Creatures that are Tiny, or Microscopic", "catch_small", "", 5, 25, {}, "res://Assets/Textures/Creatures/creature_main18.png", -1, false},
    {"Catch Creatures that Massive, Gigantic, or Colossal", "catch_big", "", 5, 25, {}, "res://Assets/Textures/Creatures/creature_main26.png", -1, false},
    {"Catch Treasure Chests", "catch_treasure", "", 1, 25, {}, "res://Assets/Textures/Items/toolicons4.png", -1, false},
    {"Catch Fish in the Rain", "catch_rain", "", 5, 25, {}, "res://Assets/Textures/Creatures/creature_main13.png", -1, false},
    {"Catch High Tier Fish", "catch_hightier", "", 5, 25, {}, "res://Assets/Textures/Creatures/creature_main29.png", -1, false},
    {"Catch Sturgeon", "catch", "fish_lake_sturgeon", 0, 25, {"undershirt_graphic_tshirt_milf", "overshirt_overall_green"}, "res://Assets/Textures/Creatures/creature_main8.png", 2, true},
    {"Catch Catfish", "catch", "fish_lake_catfish", 0, 25, {"title_catfisher", "overshirt_overall_tan"}, "res://Assets/Textures/Creatures/creature_main9.png", 2, true},
    {"Catch Koi", "catch", "fish_lake_koi", 0, 25, {"title_koiboy", "eye_plead"}, "res://Assets/Textures/Creatures/creature_main10.png", 2, true},
    {"Catch Frog", "catch", "fish_lake_frog", 0, 25, {"title_cozy", "accessory_rain_boots_green"}, "res://Assets/Textures/Creatures/creature_main17.png", 2, true},
    {"Catch Turtle", "catch", "fish_lake_turtle", 0, 25, {"nose_v", "overshirt_vest_olive"}, "res://Assets/Textures/Creatures/creature_main20.png", 2, true},
    {"Catch Toad", "catch", "fish_lake_toad", 0, 25, {"title_critter", "mouth_smirk"}, "res://Assets/Textures/Creatures/creature_main21.png", 2, true},
    {"Catch Leech", "catch", "fish_lake_leech", 0, 25, {"title_nightcrawler", "$prop_bush"}, "res://Assets/Textures/Creatures/creature_main24.png", 2, true},
    {"Catch Muskellunge", "catch", "fish_lake_muskellunge", 0, 25, {"undershirt_graphic_tshirt_threewolves", "title_musky"}, "res://Assets/Textures/Creatures/creature_main26.png", 2, true},
    {"Catch Gar", "catch", "fish_lake_gar", 0, 25, {"hat_bucket_tan", "overshirt_overall_olive"}, "res://Assets/Textures/Creatures/creature_main29.png", 2, true},
    {"Catch Axolotl", "catch", "fish_lake_axolotl", 0, 25, {"nose_booger", "hat_cowboyhat_pink"}, "res://Assets/Textures/Creatures/creature_main30.png", 2, true},
    {"Catch Alligator", "catch", "fish_lake_alligator", 0, 25, {"hat_bucket_green", "hat_cowboyhat_black"}, "res://Assets/Textures/Creatures/creature_main31.png", 2, true},
    {"Catch King Salmon", "catch", "fish_lake_kingsalmon", 0, 25, {"title_king", "hat_crown"}, "res://Assets/Textures/Creatures/creature_main32.png", 2, true},
    {"Catch Bull Shark", "catch", "fish_lake_bullshark", 0, 25, {"accessory_eyepatch", "overshirt_vest_green"}, "res://Assets/Textures/Creatures/creature_main33.png", 2, true},
    {"Catch Pupfish", "catch", "fish_lake_pupfish", 0, 25, {"title_pup", "$prop_rock"}, "res://Assets/Textures/Creatures/creature_main34.png", 2, true},
    {"Catch Mooneye", "catch", "fish_lake_mooneye", 0, 25, {"mouth_none", "mouth_dead"}, "res://Assets/Textures/Creatures/creature_main35.png", 2, true},
    {"Catch Golden Bass", "catch", "fish_lake_golden_bass", 0, 25, {"title_goldenbass", "accessory_shades_gold"}, "res://Assets/Textures/Creatures/creature_main36.png", 2, true},
    {"Catch Eel", "catch", "fish_ocean_eel", 0, 25, {"undershirt_graphic_tshirt_dare", "eye_serious"}, "res://Assets/Textures/Creatures/creature_main55.png", 2, true},
    {"Catch Sawfish", "catch", "fish_ocean_sawfish", 0, 25, {"nose_round", "title_shithead"}, "res://Assets/Textures/Creatures/creature_main56.png", 2, true},
    {"Catch Swordfish", "catch", "fish_ocean_swordfish", 0, 25, {"title_strongestwarrior", "overshirt_overall_grey"}, "res://Assets/Textures/Creatures/creature_main61.png", 2, true},
    {"Catch Hammerhead Shark", "catch", "fish_ocean_hammerhead_shark", 0, 25, {"title_sharkbait", "overshirt_overall_brown"}, "res://Assets/Textures/Creatures/creature_main62.png", 2, true},
    {"Catch Octopus", "catch", "fish_ocean_octopus", 0, 25, {"title_pretty", "*pcolor_pink_special"}, "res://Assets/Textures/Creatures/creature_main65.png", 2, true},
    {"Catch Seahorse", "catch", "fish_ocean_seahorse", 0, 25, {"undershirt_graphic_tshirt_burger", "mouth_chewing"}, "res://Assets/Textures/Creatures/creature_main66.png", 2, true},
    {"Catch Manta Ray", "catch", "fish_ocean_manta_ray", 0, 25, {"title_majestic", "overshirt_vest_grey"}, "res://Assets/Textures/Creatures/creature_main69.png", 2, true},
    {"Catch Coalacanth", "catch", "fish_ocean_coalacanth", 0, 25, {"title_ancient", "*pcolor_stone_special"}, "res://Assets/Textures/Creatures/creature_main70.png", 2, true},
    {"Catch Great White Shark", "catch", "fish_ocean_greatwhiteshark", 0, 25, {"title_elite", "overshirt_vest_tan"}, "res://Assets/Textures/Creatures/creature_main71.png", 2, true},
    {"Catch Man O' War", "catch", "fish_ocean_manowar", 0, 25, {"mouth_stitch", "mouth_monster"}, "res://Assets/Textures/Creatures/creature_main72.png", 2, true},
    {"Catch Sea Turtle", "catch", "fish_ocean_sea_turtle", 0, 25, {"title_dude", "eye_herbal"}, "res://Assets/Textures/Creatures/creature_main73.png", 2, true},
    {"Catch Whale", "catch", "fish_ocean_whale", 0, 25, {"mouth_shocked", "overshirt_vest_black"}, "res://Assets/Textures/Creatures/creature_main74.png", 2, true},
    {"Catch Squid", "catch", "fish_ocean_squid", 0, 25, {"eye_scribble", "*pcolor_midnight_special"}, "res://Assets/Textures/Creatures/creature_main75.png", 2, true},
    {"Catch Golden Ray", "catch", "fish_ocean_golden_manta_ray", 0, 25, {"title_goldenray", "accessory_goldsparkle_particles"}, "res://Assets/Textures/Creatures/creature_main76.png", 2, true},
    {"Catch Unidentified Fish Object", "catch", "fish_alien_dog", 0, 25, {"eye_alien", "accessory_alien_particles"}, "res://Assets/Textures/Creatures/alien_creature1.png", 2, true},
    {"Catch Helicoprion", "catch", "fish_rain_heliocoprion", 0, 25, {"title_special", "mouth_rabid"}, "res://Assets/Textures/Creatures/creature_main80.png", 2, true},
    {"Catch Leedsichthys", "catch", "fish_rain_leedsichthys", 0, 25, {"undershirt_graphic_tshirt_soup", "title_problematic"}, "res://Assets/Textures/Creatures/creature_bigfish.png", 2, true},
}};

// _missing_quest_check adds this one
inline constexpr QuestSpec kVoidQuest{"Catch CREATURE", "catch", "fish_void_voidfish", 0, 25,
                                      {"title_freaky", "eye_wobble"},
                                      "res://Assets/Textures/Creatures/VoidFish/void_fish_animated.tres", 2, true};

inline constexpr std::array<const char*, 77> kStartingCosmetics{
    "eye_halfclosed", "eye_spiral", "eye_closed", "eye_dot", "eye_sideeye",
    "eye_tired", "eye_x", "eye_drained", "eye_focused", "eye_glance",
    "eye_jolly", "eye_glamor", "eye_sassy", "eye_annoyed", "eye_dreaming",
    "mouth_default", "mouth_toothy", "mouth_aloof", "mouth_animal", "mouth_glad",
    "mouth_squiggle", "mouth_tongue", "nose_cat", "nose_dog", "nose_pink",
    "nose_whisker", "nose_none", "species_cat", "species_dog", "tail_none",
    "tail_cat", "tail_dog_thin", "tail_dog_fluffy", "tail_dog_short", "tail_fox",
    "legs_none", "shirt_none", "overshirt_none", "hat_none", "pcolor_white",
    "pcolor_tan", "pcolor_brown", "pcolor_red", "pcolor_maroon", "pcolor_grey",
    "pcolor_green", "pcolor_blue", "pcolor_purple", "pcolor_salmon", "pcolor_yellow",
    "pcolor_black", "pcolor_teal", "pcolor_olive", "pcolor_orange", "scolor_white",
    "scolor_tan", "scolor_brown", "scolor_red", "scolor_maroon", "scolor_grey",
    "scolor_green", "scolor_blue", "scolor_purple", "scolor_salmon", "scolor_yellow",
    "scolor_black", "scolor_teal", "scolor_olive", "scolor_orange", "pattern_none",
    "pattern_collie", "pattern_tux", "pattern_spotted", "pattern_calico", "title_none",
    "title_rank_1", "bobber_default",
};

}  // namespace chicago
