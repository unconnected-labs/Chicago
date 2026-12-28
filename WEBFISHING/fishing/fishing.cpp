#include "fishing/fishing.hpp"

#include <map>
#include <algorithm>
#include <cmath>

namespace chicago {
namespace {

struct Bait {
    const char* id;
    float chance;
    int max_tier;
    std::vector<float> quality;
};
const Bait& bait_data(const std::string& id) {
    static const Bait baits[]{{"", 0, 0, {}},
                              {"worms", 0.06f, 1, {1}},
                              {"cricket", 0.06f, 2, {1, 0.05f}},
                              {"leech", 0.06f, 2, {1, 0.15f, 0.05f}},
                              {"minnow", 0.06f, 2, {1, 0.5f, 0.25f, 0.05f}},
                              {"squid", 0.06f, 2, {1, 0.8f, 0.45f, 0.15f, 0.05f}},
                              {"nautilus", 0.06f, 2, {1, 0.98f, 0.75f, 0.55f, 0.25f, 0.05f}},
                              {"gildedworm", 0.06f, 2, {1, 0.99f, 0.85f, 0.75f, 0.55f, 0.12f}}};
    for (const Bait& b : baits)
        if (id == b.id) return b;
    return baits[0];
}

struct Quality { float diff, bdiff, worth; };
constexpr Quality kQuality[]{{1, 0, 1}, {1.5f, 3, 1.8f}, {2.5f, 8, 4}, {4, 14, 6}, {5, 24, 10}, {5.5f, 32, 15}};

float random01(std::mt19937& r) { return std::uniform_real_distribution<float>(0, 1)(r); }

Variant& child(Variant& parent, const std::string& key, Variant fallback) {
    if (!parent.find(key)) parent.set(key, std::move(fallback));
    return *parent.find(key);
}

}  // namespace

float bite_chance(const std::string& bait, float failed_casts, float area_boost) {
    const float base = bait_data(bait).chance;
    float chance = base + base * failed_casts;
    chance += area_boost * chance;
    return chance;
}

std::string lure_effect(const std::string& lure) {
    constexpr const char* kEffects[][2]{
        {"fly_hook", "small"},       {"lucky_hook", "lucky"},           {"patient_lure", "patient"},
        {"quick_jig", "quick"},      {"salty_lure", "salty"},           {"fresh_lure", "fresh"},
        {"efficient_lure", "efficient"}, {"magnet_lure", "magnet"},     {"large_lure", "large"},
        {"attractive_angler", "attractive"}, {"sparkling_lure", "sparkling"}, {"double_hook", "double"},
        {"gold_hook", "gold"},       {"challenge_lure", "challenge"},   {"rain_lure", "rain"}};
    for (const auto& [id, effect] : kEffects)
        if (lure == id) return effect;
    return "";
}

std::string brew_of(const std::string& item) {
    // the action_params of Resources/Items/potion_*.tres
    constexpr std::pair<const char*, const char*> kBrews[]{
        {"beer", "beer"}, {"wine", "beer_big"}, {"bounce", "bounce"}, {"bouncebig", "bounce_big"},
        {"catch", "catch"}, {"catch_big", "catch_big"}, {"catch_deluxe", "catch_deluxe"}, {"grow", "growth"},
        {"small", "shrink"}, {"revert", "revert"}, {"speed", "speed"}, {"speed_burst", "speed_burst"},
        {"coffee", "coffee"}, {"milk", "milk"}, {"fizz", "fizz"}};
    if (item.rfind("potion_", 0) == 0)
        for (const auto& [name, kind] : kBrews)
            if (item.substr(7) == name) return kind;
    return "";
}

Brewed brewed(const std::string& kind) {
    if (kind == "speed") return {1.3f, 0, 0, 0, 18000};
    if (kind == "speed_burst") return {4, 0, 0, 0, 900};
    if (kind == "coffee") return {1.3f, 0, 0, 0, 10800};
    if (kind == "fizz") return {0, 2, 2, 0, 900};
    if (kind == "bounce") return {0, 2, 2, 0, 1200};
    if (kind == "bounce_big") return {0, 4, 3.5f, 0, 600};
    if (kind == "catch") return {0, 0, 0, 1.15f, 18000, 1.25f};
    if (kind == "catch_big" || kind == "catch_deluxe") return {0, 0, 0, 1.3f, 18000, 1.45f};
    return {};
}

namespace {
float line_speed(float difficulty) { return std::max(0.25f - difficulty * 0.001f, 0.09f); }
}  // namespace

float reel_factor(int rod_speed, float brew, bool quick) {
    constexpr float kSpeed[]{0, 0.1f, 0.24f, 0.4f, 0.7f, 1};
    // fishing3.gd: (reel_mult + speed), quick jig on top of that, then reel_mult again
    float mult = brew + kSpeed[std::clamp(rod_speed, 0, 5)];
    if (quick) mult *= 1.25f;
    return mult * brew;
}

int fastest_reel(float difficulty, float factor) {
    // a second of struggling, the 3 2 1, then the line with nothing in the way
    return 60 + 120 + int(Reel::kEnd / (line_speed(difficulty) * factor));
}

// player.gd _on_fish_timer_timeout, from the pool to the quality
int day_phase(float ticks) {
    if (ticks >= 13500 && ticks < 22500) return kByNight;
    return ticks >= 11000 ? kTwilight : kByDay;  // dusk, and dawn at the end of the night
}

float activity(const std::string& fish, int phase) {
    // the ones that dont care (flounder, herring, whales, mantas and such) are left out
    static const std::map<std::string, Phase> kHabit{
        {"fish_lake_catfish", kByNight},      {"fish_lake_carp", kByNight},          {"fish_lake_frog", kByNight},
        {"fish_lake_toad", kByNight},         {"fish_lake_leech", kByNight},         {"fish_lake_crayfish", kByNight},
        {"fish_lake_axolotl", kByNight},      {"fish_lake_crab", kByNight},          {"fish_lake_snail", kByNight},
        {"fish_ocean_eel", kByNight},         {"fish_ocean_swordfish", kByNight},    {"fish_ocean_squid", kByNight},
        {"fish_ocean_octopus", kByNight},     {"fish_ocean_lobster", kByNight},      {"fish_ocean_shrimp", kByNight},
        {"fish_ocean_krill", kByNight},       {"fish_ocean_stingray", kByNight},     {"fish_ocean_coalacanth", kByNight},
        {"fish_lake_walleye", kTwilight},     {"fish_lake_bass", kTwilight},         {"fish_lake_golden_bass", kTwilight},
        {"fish_lake_crappie", kTwilight},     {"fish_lake_bowfin", kTwilight},       {"fish_lake_gar", kTwilight},
        {"fish_lake_sturgeon", kTwilight},    {"fish_lake_rainbowtrout", kTwilight}, {"fish_lake_bullshark", kTwilight},
        {"fish_ocean_greatwhiteshark", kTwilight}, {"fish_ocean_hammerhead_shark", kTwilight},
        {"fish_ocean_bluefish", kTwilight},   {"fish_ocean_lionfish", kTwilight},    {"fish_ocean_grouper", kTwilight},
        {"fish_lake_perch", kByDay},          {"fish_lake_pike", kByDay},            {"fish_lake_muskellunge", kByDay},
        {"fish_lake_bluegill", kByDay},       {"fish_lake_goldfish", kByDay},        {"fish_lake_koi", kByDay},
        {"fish_lake_guppy", kByDay},          {"fish_lake_pupfish", kByDay},         {"fish_lake_turtle", kByDay},
        {"fish_ocean_clownfish", kByDay},     {"fish_ocean_angelfish", kByDay},      {"fish_ocean_seahorse", kByDay},
        {"fish_ocean_marlin", kByDay},        {"fish_ocean_tuna", kByDay},           {"fish_ocean_sunfish", kByDay},
        {"fish_ocean_sea_turtle", kByDay}};
    const auto found = kHabit.find(fish);
    if (phase < 0 || found == kHabit.end()) return 1;
    // gentle on purpose, the hour tips the odds and the catch stays mixed
    constexpr float kTimes[3][3]{// by day, at twilight, at night
                                 {1.25f, 1.0f, 0.75f},   // a day fish
                                 {0.85f, 1.6f, 1.0f},    // a dawn and dusk one
                                 {0.75f, 1.15f, 1.6f}};  // a night one
    return kTimes[found->second][phase];
}

bool roll_catch(const GameData& game, const Cast& cast, std::mt19937& random, Catch& out) {
    const Bait& b = bait_data(cast.bait);
    const bool magnet = cast.lure == "magnet";
    std::string from = cast.table;
    int max_tier = b.max_tier;
    bool average = false;
    if (!cast.locked && cast.lure == "salty") from = "ocean";
    if (!cast.locked && cast.lure == "fresh") from = "lake";
    if (random01(random) < 0.05f * (magnet ? 3.0f : cast.junk) && !cast.locked) {
        from = "water_trash";
        max_tier = 0;
        average = true;
    }
    if (cast.in_rain && random01(random) < 0.08f && !cast.locked) from = "rain";

    // weighted by loot_weight, fish above the bait's tier are rolled again
    std::vector<const std::pair<const std::string, GameData::Item>*> entries;
    std::vector<float> weights;
    for (const auto& entry : game.items)
        if (entry.second.category == "fish" && entry.second.loot_table == from && entry.second.tier <= max_tier) {
            entries.push_back(&entry);
            weights.push_back(entry.second.loot_weight * activity(entry.first, cast.phase));
        }
    if (entries.empty()) return false;
    std::discrete_distribution<std::size_t> pick(weights.begin(), weights.end());

    // three are rolled, some lures choose among them, else the last stands
    const std::pair<const std::string, GameData::Item>* chosen = nullptr;
    float chosen_size = 0;
    for (int i = 0; i < 3; ++i) {
        const auto* entry = entries[pick(random)];
        const float average_size = entry->second.average_size;
        // _roll_item_size
        float size = std::normal_distribution<float>(average_size * 1.25f, average_size * 0.55f)(random);
        size = std::max(std::abs(std::round(size * 100) / 100), 0.01f);
        const bool keep = !chosen ? true
                          : cast.lure == "small"     ? size < chosen_size
                          : cast.lure == "large"     ? size > chosen_size
                          : cast.lure == "sparkling" ? entry->second.tier > chosen->second.tier
                          : cast.lure == "gold"      ? entry->second.rare
                                                     : true;
        if (keep) chosen = entry, chosen_size = size;
    }

    out.quality = 0;
    for (int q = 0; q < int(b.quality.size()); ++q)
        if (random01(random) < b.quality[std::size_t(q)] * cast.quality_boost) out.quality = q;

    if (random01(random) < 0.02f * (magnet ? 2.0f : 1.0f) && !cast.locked) {
        const auto chest = game.items.find("treasure_chest");
        if (chest != game.items.end()) chosen = &*chest, chosen_size = 60, out.quality = 0;
    }
    const GameData::Item& item = chosen->second;
    out.id = chosen->first;
    out.size = average ? item.average_size : chosen_size;
    out.rain = cast.in_rain;

    const Quality& quality = kQuality[out.quality];
    const float ratio = out.size / item.average_size;
    out.difficulty = std::clamp(item.catch_difficulty * std::clamp(ratio, 0.7f, 1.8f) * quality.diff + quality.bdiff,
                                1.0f, 250.0f);
    float xp = ratio < 0.15f ? 1.25f + ratio : ratio;
    xp = std::max(0.5f, xp);
    out.xp = int(std::ceil(item.obtain_xp * xp * quality.worth));
    return true;
}

// fish_trap.gd _on_Timer_timeout, with _roll_loot_table(type, 2)
bool roll_buddy(const GameData& game, const std::string& table, int level, std::mt19937& random, Catch& out,
                int phase) {
    std::vector<const std::pair<const std::string, GameData::Item>*> entries;
    std::vector<float> weights;
    for (const auto& entry : game.items)
        if (entry.second.category == "fish" && entry.second.loot_table == table && entry.second.tier <= 2) {
            entries.push_back(&entry);
            weights.push_back(entry.second.loot_weight * activity(entry.first, phase));
        }
    if (entries.empty()) return false;
    const auto* chosen = entries[std::discrete_distribution<std::size_t>(weights.begin(), weights.end())(random)];
    const float average = chosen->second.average_size;
    float size = std::normal_distribution<float>(average * 1.25f, average * 0.55f)(random);
    size = std::max(std::abs(std::round(size * 100) / 100), 0.01f);
    constexpr float kChances[6][6]{{1},
                                   {1, 0.05f},
                                   {1, 0.15f, 0.05f},
                                   {1, 0.5f, 0.25f, 0.05f},
                                   {1, 0.8f, 0.45f, 0.15f, 0.05f},
                                   {1, 0.98f, 0.75f, 0.55f, 0.25f, 0.05f}};
    level = std::clamp(level, 0, 5);
    int quality = 0;
    for (int i = 0; i < level; ++i)
        if (random01(random) < kChances[level][i + 1]) ++quality;
    out = Catch{};
    out.id = chosen->first;
    out.size = size;
    out.quality = quality;
    return true;
}

int item_worth(const GameData& game, const Variant& entry) {
    const Variant* id = entry.find("id");
    if (!id) return 0;
    const auto found = game.items.find(id->as_string());
    if (found == game.items.end()) return 0;
    const GameData::Item& item = found->second;
    const Variant* size = entry.find("size");
    const Variant* quality = entry.find("quality");
    const float ratio = (size ? float(size->as_real(1)) : 1.0f) / item.average_size;
    float mult = 1;
    for (const auto& [from, value] : {std::pair{0.1f, 1.75f}, {0.25f, 0.6f}, {0.5f, 0.8f}, {1.0f, 1.0f},
                                      {1.5f, 1.5f}, {2.0f, 2.5f}, {3.0f, 4.25f}}) {
        if (from > ratio) break;
        mult = value;
    }
    double value = item.sell_value;
    if (item.generate_worth) {
        const double w = item.loot_weight;
        value = std::pow(5 * (1.0 + 0.25 * item.tier), 2.5 - w);
        if (w < 0.4) value *= 1.1;
        if (w < 0.15) value *= 1.25;
        if (w < 0.05) value *= 1.5;
    }
    const int q = std::clamp(int(quality ? quality->as_int() : 0), 0, 5);
    return int(std::ceil(value * mult * kQuality[q].worth));
}

void unlock_cosmetic(Variant& player, const std::string& id) {
    // already theirs: not new again (_unlock_cosmetic)
    if (const Variant* have = player.find("cosmetics_unlocked"); have && have->contains(id)) return;
    for (const char* key : {"cosmetics_unlocked", "new_cosmetics"}) {
        Variant& list = child(player, key, Variant::array());
        if (!list.contains(id)) list.items().emplace_back(id);
    }
}

void add_xp(Variant& player, std::int64_t amount) {
    const Variant* level_stored = player.find("level");
    const Variant* xp_stored = player.find("xp");
    std::int64_t level = level_stored ? level_stored->as_int(1) : 1;
    std::int64_t xp = (xp_stored ? xp_stored->as_int() : 0) + amount;
    auto goal = [](std::int64_t l) {
        return 100 + (l - 1) * 50 + std::int64_t(std::floor(double(l * l) * 0.15 * 75 / 50 + 0.5) * 50);
    };
    while (level < kMaxLevel && xp >= goal(level)) {
        xp -= goal(level++);
        if (level % 5 == 0 && level <= 50) unlock_cosmetic(player, "title_rank_" + std::to_string(level));
    }
    player.set("level", level);
    player.set("xp", xp);
}

namespace {

// one more for a quest, true the time that finishes it
bool advance(Variant& player, Variant& q) {
    const Variant *progress = q.find("progress"), *most = q.find("goal_amt"), *title = q.find("title");
    const std::int64_t now = (progress ? progress->as_int() : 0) + 1;
    q.set("progress", Variant(now));
    if (!most || now != most->as_int()) return false;
    q.set("hidden", Variant(false));
    child(player, "completed_quests", Variant::array()).items().emplace_back(title ? title->as_string() : "");
    return true;
}

}  // namespace

std::vector<std::string> quest_event(Variant& player, const std::string& event) {
    std::vector<std::string> done;
    if (Variant* quests = player.find("quests"))
        for (auto& [key, q] : quests->pairs())
            if (const Variant* action = q.find("action"); action && action->as_string() == event && advance(player, q))
                done.push_back(q.find("title") ? q.find("title")->as_string() : "");
    return done;
}

bool catch_counts(const std::string& a, const std::string& goal, const GameData::Item& item, const Catch& fish) {
    const float ratio = fish.size / item.average_size;
    return (a == "catch" && goal == fish.id) || (a == "catch_type" && goal == item.loot_table) ||
           (a == "catch_small" && ratio >= 0.1f && ratio < 0.5f) || (a == "catch_big" && ratio >= 2.25f) ||
           (a == "catch_treasure" && fish.id == "treasure_chest") || (a == "catch_hightier" && item.tier == 2) ||
           (a == "catch_rain" && fish.rain) || a == "catch_any" || (a == "catch_shiny" && fish.quality >= 1);
}

namespace {

// _quest_progress for one landed fish
std::vector<std::string> quest_progress(Variant& player, const GameData::Item& item, const Catch& fish) {
    std::vector<std::string> done;
    Variant* quests = player.find("quests");
    if (!quests) return done;
    for (auto& [key, q] : quests->pairs()) {
        const Variant *action = q.find("action"), *goal_id = q.find("goal_id");
        if (!action) continue;
        const std::string a = action->as_string(), goal = goal_id ? goal_id->as_string() : "";
        if (!catch_counts(a, goal, item, fish)) continue;
        if (advance(player, q)) done.push_back(q.find("title") ? q.find("title")->as_string() : "");
    }
    return done;
}

}  // namespace

std::vector<std::string> keep_catch(Variant& player, const GameData& game, const Catch& fish, std::mt19937& random) {
    Variant& inventory = child(player, "inventory", Variant::array());
    inventory.items().push_back(Variant::dictionary({{"id", fish.id},
                                                     {"ref", std::int64_t(random())},
                                                     {"size", double(fish.size)},
                                                     {"quality", fish.quality},
                                                     {"tags", Variant::array()},
                                                     {"custom_name", ""}}));
    const auto found = game.items.find(fish.id);
    if (found != game.items.end()) {
        Variant* journal = player.find("journal");
        Variant* table = journal ? journal->find(found->second.loot_table) : nullptr;
        if (Variant* entry = table ? table->find(fish.id) : nullptr) {
            const Variant* count = entry->find("count");
            entry->set("count", (count ? count->as_int() : 0) + 1);
            const Variant* record = entry->find("record");
            if (!record || record->as_real() < fish.size) entry->set("record", double(fish.size));
            Variant& caught = child(*entry, "quality", Variant::array());
            if (std::none_of(caught.items().begin(), caught.items().end(),
                             [&](const Variant& q) { return q.as_int(-1) == fish.quality; }))
                caught.items().emplace_back(fish.quality);
        }
    }
    add_xp(player, fish.xp);
    return found != game.items.end() ? quest_progress(player, found->second, fish) : std::vector<std::string>{};
}

std::vector<std::int64_t> sellable(const Variant& player, const GameData& game) {
    std::vector<std::pair<int, std::int64_t>> found;  // worth, ref
    const Variant* inventory = player.find("inventory");
    const Variant* locked = player.find("locked_refs");
    if (inventory)
        for (const Variant& entry : inventory->items()) {
            const Variant *id = entry.find("id"), *ref = entry.find("ref");
            const auto item = id ? game.items.find(id->as_string()) : game.items.end();
            if (!ref || item == game.items.end() || item->second.unselectable || !item->second.can_be_sold) continue;
            if (locked && std::find(locked->items().begin(), locked->items().end(), *ref) != locked->items().end())
                continue;
            found.emplace_back(item_worth(game, entry), ref->as_int());
        }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<std::int64_t> out;
    for (const auto& entry : found) out.push_back(entry.second);
    return out;
}

int sell_one(Variant& player, const GameData& game, std::int64_t ref) {
    Variant* inventory = player.find("inventory");
    if (!inventory) return 0;
    int earned = 0;
    std::erase_if(inventory->items(), [&](const Variant& entry) {
        const Variant* own = entry.find("ref");
        if (!own || own->as_int() != ref) return false;
        earned += item_worth(game, entry);
        return true;
    });
    const Variant* money = player.find("money");
    player.set("money", (money ? money->as_int() : 0) + earned);
    if (earned > 0) quest_event(player, "sell");
    return earned;
}

int sell_all(Variant& player, const GameData& game, int& earned) {
    earned = 0;
    Variant* inventory = player.find("inventory");
    if (!inventory) return 0;
    const Variant* locked = player.find("locked_refs");
    int sold = 0;
    std::erase_if(inventory->items(), [&](const Variant& entry) {
        const Variant* id = entry.find("id");
        const auto found = id ? game.items.find(id->as_string()) : game.items.end();
        if (found == game.items.end() || found->second.unselectable || !found->second.can_be_sold) return false;
        const Variant* ref = entry.find("ref");
        if (locked && ref &&
            std::find(locked->items().begin(), locked->items().end(), *ref) != locked->items().end())
            return false;
        earned += item_worth(game, entry);
        ++sold;
        return true;
    });
    const Variant* money = player.find("money");
    player.set("money", (money ? money->as_int() : 0) + earned);
    for (int i = 0; i < sold; ++i) quest_event(player, "sell");
    return sold;
}

bool use_bait(Variant& player, const std::string& bait) {
    Variant* stock = player.find("bait_inv");
    if (!stock) return false;
    Variant* count = stock->find(bait);
    if (bait.empty() || !count || count->as_int() <= 0) return false;
    stock->set(bait, count->as_int() - 1);
    return true;
}

int star_worth(const GameData& game, const std::string& id, int quality) {
    const auto found = game.items.find(id);
    if (found == game.items.end()) return 0;
    const double w = found->second.loot_weight;
    double value = std::pow(5 * (1.0 + 0.25 * found->second.tier), 2.5 - w) * kQuality[std::clamp(quality, 0, 5)].worth;
    if (w < 0.4) value *= 1.1;
    if (w < 0.15) value *= 1.25;
    if (w < 0.05) value *= 1.5;
    return int(std::ceil(value * 0.04));
}

void Reel::challenge(std::uint32_t seed) {
    star_random_.seed(seed);
    star_wait_ = int(star_random_() % 120) + 60;
}

// the same draws as step(), so the server knows what has turned up
int stars_by(std::uint32_t seed, int frames) {
    std::mt19937 random(seed);
    int at = int(random() % 120) + 60, n = 0;
    while (at <= frames && n < 20) {
        ++n;
        const int wait = int(random() % 180) + 60;
        random();  // where it sits
        at += wait;
    }
    return n;
}

bool Reel::pop(int id) {
    return std::erase_if(stars_, [&](const Star& s) { return s.id == id; }) > 0;
}

Reel::Reel(float d, int damage, std::mt19937& random, float rod_speed, bool patient)
    : random_(random), damage_(damage), waiting_(patient) {
    const float most = std::min(std::floor(d / 2.2f) + 1, 5.0f);
    const int count =
        std::clamp(int(std::ceil(std::uniform_real_distribution<float>(1, most)(random))), 1, 6);
    const float total = std::ceil(d * d * 0.35f * 2);
    int last = 0;
    for (int i = 0; i < count; ++i) {
        last = std::clamp(last + 10 + int(random() % unsigned(60 / count)), 5, 75);
        const int health = std::max(
            1, int(std::ceil(std::uniform_real_distribution<float>(0.5f, 1.2f)(random) * (total / float(count)))));
        yanks_.push_back({float(last), health, health});
    }
    thrash_max_ = std::max(1, int(280 - 14 * d));
    thrash_min_ = d < 2 ? 99999 : int(100 - 3.6f * d);
    thrash_wait_ = 999;
    speed_ = line_speed(d) * (1 + rod_speed);
    bad_speed_ = std::max(0.15f - d * 0.001f, 0.1f);
}

void Reel::step(bool held, bool clicked) {
    reeling_ = false;
    if (over_) return;
    if (countdown_ > 0) {
        // patient lure: the panel comes in, then the 3 2 1 waits for a click
        if (waiting_ && countdown_ == 72) {
            waiting_ = !clicked;
            return;
        }
        --countdown_;
        return;
    }
    bool timer = false;
    if ((auto_wait_ += 1.0f / 60) >= 0.11f) auto_wait_ -= 0.11f, timer = true;
    if ((autoclick_ ? timer : clicked) && at_yank_ && !yanks_.empty()) {
        yanks_.front().health -= damage_;
        if (yanks_.front().health <= 0) {
            yanks_.erase(yanks_.begin());
            at_yank_ = false;
        }
    }
    if (held && progress_ < kEnd && thrash_ <= 0) {
        if (!yanks_.empty() && progress_ > yanks_.front().position) at_yank_ = true;
        else progress_ += speed_, reeling_ = true;
    }
    // a star nobody popped: the fish gains on you, over 0.3 s
    for (Star& s : stars_)
        if (--s.left <= 0) penalty_ += 18;
    std::erase_if(stars_, [](const Star& s) { return s.left <= 0; });
    if (star_wait_ > 0 && --star_wait_ == 0) {
        star_wait_ = int(star_random_() % 180) + 60;
        stars_.push_back({++next_star_, int(star_random_() % 9), 120});
    }
    if (penalty_ > 0) --penalty_, bad_ += 20.0f / 18;
    bad_ += bad_speed_;
    if (progress_ >= kEnd) over_ = won_ = true;
    else if (bad_ > progress_) over_ = true;
    // the fish thrashes: no reeling for a second, then it takes line back
    if (thrash_wait_-- <= 0 && progress_ < kEnd - 5 && thrash_ <= 0) {
        thrash_ = 60;
        thrash_wait_ = int(random_() % unsigned(thrash_max_)) + thrash_min_;
    } else if (thrash_ > 0 && --thrash_ == 0) {
        progress_ -= 15;
    }
    progress_ = std::clamp(progress_, 0.0f, kEnd);
}

}  // namespace chicago
