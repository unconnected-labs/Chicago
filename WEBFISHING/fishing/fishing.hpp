// the rules of catching and selling a fish, from player.gd, fishing3.gd
#pragma once
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "save/game_data.hpp"
#include "render/color.hpp"
#include "core/variant.hpp"

namespace chicago {

// same as the orignal. a save thats higher keeps its number, just shows as 50
inline constexpr int kMaxLevel = 50;

struct Catch {
    std::string id;
    float size = 0;
    int quality = 0;  // index into kQualityNames
    float difficulty = 1;
    int xp = 0;
    bool rain = false;  // caught under a rain cloud
};

// where and with what a bite happened
struct Cast {
    std::string table = "ocean", bait, lure;  // lure: its effect_id
    float junk = 1, quality_boost = 1;
    bool locked = false, in_rain = false;
    int phase = -1;  // day_phase(), -1: the hour makes no difference
};
// ours: some fish are about more by day, at dawn and dusk, or at night, like real ones
enum Phase { kByDay, kTwilight, kByNight };
int day_phase(float ticks);                              // the 24000 tick day
float activity(const std::string& fish, int phase);      // times its loot weight
// LURE_DATA's effect_id for a lure
std::string lure_effect(const std::string& lure);

// what drinking a potion item does (player.gd _consume_item). "" if it isnt one
std::string brew_of(const std::string& item);
// the parts the server checks too, frames are at 60 hz
struct Brewed { float speed = 0, jump = 0, dive = 0, chance = 0; int frames = 0; float reel = 1; };
Brewed brewed(const std::string& kind);

// how much faster than a bare rod it reels: the rods speed level, a catch drink, the quick jig
float reel_factor(int rod_speed, float brew, bool quick);
// no fight can end in fewer frames than this, from the bite
int fastest_reel(float difficulty, float factor);

// QUALITY_DATA "color", for borders
inline constexpr Color kQualityColors[]{{0, 0, 0, 0},         {0.835f, 0.667f, 0.451f, 1}, {0.643f, 0.616f, 0.612f, 1},
                                        {0, 0.522f, 0.514f, 1}, {0.902f, 0.616f, 0, 1},     {0.804f, 0.016f, 0.384f, 1}};
inline constexpr const char* kQualityNames[]{"", "Shining ", "Glistening ", "Opulent ", "Radiant ", "Alpha "};

// playerdata.gd _get_item_name: "Tiny ", "Huge " and the like
inline const char* size_prefix(double size, double average) {
    constexpr struct { double from; const char* name; } kSizes[]{{0.1, "Microscopic "}, {0.25, "Tiny "}, {0.5, "Small "},
        {1.0, ""}, {1.5, "Large "}, {1.75, "Huge "}, {2.25, "Massive "}, {2.75, "Gigantic "}, {3.25, "Colossal "}};
    const char* out = "";
    for (const auto& s : kSizes) {
        if (s.from > size / average) break;
        out = s.name;
    }
    return out;
}

// _get_item_name: a name given with the hand labeler stands for the kind's own
inline std::string item_label(const Variant& entry, const std::string& name, bool uses_size, double average) {
    if (const Variant* custom = entry.find("custom_name")) {
        std::string given = custom->as_string();
        std::erase_if(given, [](char c) { return c == '[' || c == ']'; });
        if (!given.empty()) return given.substr(0, 112) + " (edit)";
    }
    const Variant* size = entry.find("size");
    return uses_size ? size_prefix(size ? size->as_real() : 0, average) + name : name;
}


// one check of the fish timer's chance for worms and the other baits
float bite_chance(const std::string& bait, float failed_casts, float area_boost);
// picks a fish for a bite: false if the table has none the bait can catch
bool roll_catch(const GameData& game, const Cast& cast, std::mt19937& random, Catch& out);
// what a fishing buddy brings up: nothing above tier 2
bool roll_buddy(const GameData& game, const std::string& table, int level, std::mt19937& random, Catch& out,
                int phase = -1);
// what the shop pays for an inventory entry
int item_worth(const GameData& game, const Variant& item);
// puts a catch in the player's inventory, journal and experience
std::vector<std::string> quest_event(Variant& player, const std::string& action);
std::vector<std::string> keep_catch(Variant& player, const GameData& game, const Catch& fish, std::mt19937& random);
void add_xp(Variant& player, std::int64_t amount);  // with the rank's title rewards
void unlock_cosmetic(Variant& player, const std::string& id);
// sells one inventory entry by its ref
int sell_one(Variant& player, const GameData& game, std::int64_t ref);
// the inventory refs the shop will buy, dearest first
std::vector<std::int64_t> sellable(const Variant& player, const GameData& game);
// "Sell all", returns how many items went
int sell_all(Variant& player, const GameData& game, int& earned);
// takes one of that bait
bool use_bait(Variant& player, const std::string& bait);
// how many challenge stars have turned up that far into a fight
int stars_by(std::uint32_t seed, int frames);
// whether landing that counts for a quest
bool catch_counts(const std::string& action, const std::string& goal, const GameData::Item& item, const Catch& fish);
// what a challenge lure star pays for that catch
int star_worth(const GameData& game, const std::string& id, int quality);

// the reeling minigame: hold to reel, click to break the yank spots
class Reel {
public:
    // `patient` holds the countdown untill a click
    Reel(float difficulty, int damage, std::mt19937& random, float rod_speed = 0, bool patient = false);
    void step(bool held, bool clicked);
    // the autoclick setting: yank zones are clicked for the palyer, not by them
    void set_autoclick(bool on) { autoclick_ = on; }

    static constexpr float kEnd = 95;
    float progress() const { return progress_; }
    float chasing() const { return bad_; }
    bool counting_down() const { return countdown_ > 0; }
    bool waiting() const { return waiting_; }
    // challenge lure: stars turn up, pop them for cash before they run out
    void challenge(std::uint32_t seed);
    struct Star { int id, point, left; };  // point: one of the nine places, left: frames of 120
    const std::vector<Star>& stars() const { return stars_; }
    bool pop(int id);
    bool thrashing() const { return thrash_ > 0; }
    bool reeling() const { return reeling_; }
    bool at_yank() const { return at_yank_; }
    struct Yank { float position; int health, max_health; };
    const std::vector<Yank>& yanks() const { return yanks_; }
    bool over() const { return over_; }
    bool won() const { return won_; }

private:
    std::mt19937& random_;
    std::vector<Yank> yanks_;
    float progress_ = 0, bad_ = -20, speed_, bad_speed_;
    int damage_, countdown_ = 120, thrash_ = 0, thrash_wait_, thrash_min_, thrash_max_;
    bool autoclick_ = false;
    std::vector<Star> stars_;
    std::mt19937 star_random_;
    int star_wait_ = 0, next_star_ = 0, penalty_ = 0;  // star_wait_ 0: not a challenge
    float auto_wait_ = 0;  // autoclick_timer, in seconds
    bool at_yank_ = false, over_ = false, won_ = false, waiting_ = false, reeling_ = false;
};

}  // namespace chicago
