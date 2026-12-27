#include "save/saves.hpp"

#include <set>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>
#include <system_error>

#include "save/daily_quests.hpp"
#include "save/quest_ladder.hpp"
#include "save/starting_save.hpp"

namespace chicago {
namespace {

namespace fs = std::filesystem;
using V = Variant;

constexpr double kGameVersion = 1.12;
// the keys _save_slot writes, in its order
constexpr const char* kSlotKeys[]{
    "inventory", "hotbar", "cosmetics_unlocked", "cosmetics_equipped", "new_cosmetics", "version",
    "muted_players", "hidden_players", "recorded_time", "money", "bait_inv", "bait_selected", "bait_unlocked",
    "shop", "journal", "quests", "completed_quests", "level", "xp", "max_bait", "lure_unlocked",
    "lure_selected", "saved_aqua_fish", "inbound_mail", "rod_power", "rod_speed", "rod_chance", "rod_luck",
    "saved_tags", "loan_level", "loan_left", "buddy_level", "buddy_speed", "guitar_shapes", "chicago_chalk", "fish_caught",
    "cash_total", "voice_pitch", "voice_speed", "locked_refs",
    "chicago_size",   // ours: the size the drinks left you
    "chicago_quests_done", "chicago_daily_day"};
// the dropdowns, under their names in player_options
constexpr std::pair<Choice, const char*> kPlainChoices[]{
    {kFullscreen, "fullscreen"}, {kVsync, "vsync"}, {kWater, "water"}, {kViewDistance, "view_distance"},
    {kPixel, "pixel"}, {kResizable, "resizeable"}, {kPunchable, "punchable"},
    {kSprintToggle, "sprint_toggle"}, {kChalk, "disable_chalk"}, {kCatchBell, "catch_bell"},
    {kChatFilter, "chat_filter"}, {kMailClose, "mail_close"}, {kAutoclick, "autoclick"},
    {kAltFont, "altfont"}, {kInvert, "mouse_invert"}, {kReelBars, "smooth_reel_bars"},
    {kVoice, "voice_chat"}, {kVoiceMode, "voice_mode"}, {kVoiceReach, "voice_reach"}};
constexpr std::pair<Slider, const char*> kVolumes[]{
    {kMainVolume, "main_vol"}, {kSfxVolume, "sfx_vol"}, {kMusicVolume, "music_vol"},
    {kInstrumentVolume, "instrument_vol"}, {kVoiceVolume, "voice_vol"}};
constexpr int kFpsLimits[]{30, 60, 120, 0};

V guitar_shapes() {
    V strings = V::array();
    for (int i = 0; i < 6; ++i) strings.items().emplace_back(0);
    V frets = V::array();
    for (int i = 0; i < 9; ++i) frets.items().push_back(strings);
    V shapes = V::array();
    for (int i = 0; i < 6; ++i) shapes.items().push_back(frets);
    return shapes;
}

V strings_of(std::initializer_list<const char*> list) {
    V out = V::array();
    for (const char* s : list)
        if (s) out.items().emplace_back(s);
    return out;
}

V item(const char* id, int ref) {
    return V::dictionary({{"id", id}, {"ref", ref}, {"size", 1.0}, {"quality", 0}, {"tags", V::array()},
                          {"custom_name", ""}, {"count", 1}});
}

// stepify(value, 5)
double nearest_five(double value) { return std::floor(value / 5 + 0.5) * 5; }

V quest(const QuestSpec& q) {
    V goals = q.goal ? V::array() : V::array({1, 5});
    return V::dictionary({{"title", q.title}, {"tier", 0}, {"action", q.action}, {"gold_reward", q.reward},
                          {"xp_reward", nearest_five(q.reward * 0.3)},
                          {"rewards", strings_of({q.rewards[0], q.rewards[1]})}, {"goal_id", q.goal_id},
                          {"icon", q.icon}, {"progress", 0}, {"max_level", q.max_level}, {"hidden", q.hidden},
                          {"goal_amt", q.goal ? q.goal : 1}, {"goal_array", goals}});
}

}  // namespace

Saves::Saves(fs::path folder, const GameData& game, bool read_only)
    : folder_(std::move(folder)), game_(game), read_only_(read_only) {
    // PlayerData before any slot is loaded
    player_ = V::dictionary({{"recorded_time", V::dictionary()}, {"shop", V::array()}});
}

fs::path Saves::slot_path(int slot) const { return folder_ / ("webfishing_save_slot_" + std::to_string(slot) + ".sav"); }

fs::path Saves::backup_path(int slot) const {
    return folder_ / ("webfishing_backup_save_slot_" + std::to_string(slot) + ".backup");
}

fs::path Saves::import_from(std::span<const fs::path> folders) {
    std::error_code error;
    if (read_only_) return {};
    auto files = [&] {
        std::vector<std::string> names{"webfishing_general_data.sav", "webfishing_migrated_data.save"};
        for (int i = 0; i < kSlots; ++i) {
            names.push_back(slot_path(i).filename().string());
            names.push_back(backup_path(i).filename().string());
        }
        return names;
    }();
    for (const std::string& name : files)
        if (fs::exists(folder_ / name, error)) return {};
    for (const fs::path& from : folders) {
        bool copied = false;
        for (const std::string& name : files)
            if (fs::is_regular_file(from / name, error))
                copied |= fs::copy_file(from / name, folder_ / name, fs::copy_options::skip_existing, error);
        if (copied) return from;
    }
    return {};
}

void Saves::start(Options& options) {
    const std::optional<V> stored = read_var_file(general_path());
    const V* player_options = stored ? stored->find("player_options") : nullptr;
    if (player_options && player_options->is_dictionary()) {
        general_ = *stored;
        options = options_from(*player_options);
        const V* last = stored->find("last_loaded_slot");
        last_ = last ? int(std::clamp<std::int64_t>(last->as_int(-1), -1, kSlots - 1)) : -1;
        if (last_ != -1) load_slot(last_);
    } else {
        std::error_code error;
        if (fs::exists(general_path(), error)) set_aside(general_path());
        last_ = -1;
        save_general(options);
    }

    // _migration_check: a save from before there were slots becomes slot 1
    std::error_code error;
    if (!read_only_ && !fs::exists(slot_path(0), error) && !fs::exists(backup_path(0), error))
        fs::copy_file(folder_ / "webfishing_migrated_data.save", slot_path(0), error);
}

void Saves::save_general(const Options& options) {
    V player_options = V::dictionary();
    if (const V* old = general_.find("player_options")) player_options = *old;
    options_into(options, player_options);
    general_.set("player_options", std::move(player_options));
    general_.set("last_loaded_slot", last_);
    if (!read_only_) write_var_file(general_path(), general_);
}

bool Saves::voice_muted() const {
    const V* muted = general_.find("voice_muted");
    return muted && muted->as_int() != 0;
}

void Saves::set_voice_muted(bool muted) {
    general_.set("voice_muted", muted);
    if (!read_only_) write_var_file(general_path(), general_);
}

// a file that cannot be read is about to be replaced
void Saves::set_aside(const fs::path& file) const {
    if (read_only_) return;
    std::error_code error;
    for (int i = 0; i < 100; ++i) {
        fs::path to = file;
        to += ".unreadable" + std::to_string(i);
        if (fs::exists(to, error)) continue;
        fs::copy_file(file, to, error);
        return;
    }
}

std::optional<V> Saves::quick_open(int slot) const {
    std::optional<V> data = read_var_file(slot_path(slot));
    if (!data || !data->is_dictionary() || data->pairs().empty()) return std::nullopt;
    return data;
}

void Saves::load_slot(int slot) {
    last_ = current_ = slot;
    std::error_code error;
    const bool has_save = fs::exists(slot_path(slot), error), has_backup = fs::exists(backup_path(slot), error);
    if (!has_save && !has_backup) return reset_slot(slot), repair();  // Chicago's quests too

    std::optional<V> loaded;
    for (const fs::path& file : {slot_path(slot), backup_path(slot)}) {
        if (!fs::exists(file, error)) continue;
        loaded = read_var_file(file);
        if (loaded && loaded->is_dictionary()) break;
        loaded.reset();
        set_aside(file);
    }
    if (!loaded) return reset_slot(slot), repair();

    // _load_save leaves the time and the shop as they are in memory
    player_.erase("chicago_size");
    player_.erase("chicago_quests_done");  // not left over from another slot
    player_.erase("chicago_daily_day");
    for (const auto& [key, value] : loaded->pairs()) {
        const std::string name = key.as_string();
        if (name != "recorded_time" && name != "shop" && name != "new_cosmetics" && name != "version")
            player_.set(name, value);
    }
    // _version_key_check
    auto fill = [&](const char* key, V value) {
        if (!loaded->find(key)) player_.set(key, std::move(value));
    };
    fill("rod_luck", 0);
    fill("guitar_shapes", guitar_shapes());
    fill("fish_caught", 0);
    fill("cash_total", 25);
    fill("voice_speed", 5);
    fill("voice_pitch", 1.5);
    fill("locked_refs", V::array());
    fill("completed_quests", V::array());
    repair();
}

void Saves::repair() {
    // everyone wears a title: a save without one gets the Scout's
    if (V* worn = player_.find("cosmetics_equipped"); worn && worn->is_dictionary()) {
        const V* title = worn->find("title");
        if (!title || title->as_string().empty()) worn->set("title", "title_rank_1");
    }
    const V* shapes = player_.find("guitar_shapes");
    if (!shapes || !shapes->is_array() || shapes->items().size() != 6) player_.set("guitar_shapes", guitar_shapes());
    if (V* journal = player_.find("journal"); journal && journal->is_dictionary()) log_missing_creatures(*journal);
    V* quests = player_.find("quests");
    const V* completed = player_.find("completed_quests");
    if (quests && quests->is_dictionary()) {
        add_missing_quests(*quests, completed ? *completed : V::array());
        top_up_quests(player_);  // Chicago's, once a save is in play
    }
}

// three new ones each day of this computer's calendar, at the top of the board
static void daily_quests(Variant& player) {
    constexpr std::int64_t kFirst = 910001;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    const std::int64_t day = (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
    if (const Variant* had = player.find("chicago_daily_day"); had && had->as_int() == day) return;
    auto& all = player.find("quests")->pairs();
    std::erase_if(all, [&](const auto& p) { return p.first.as_int() >= kFirst && p.first.as_int() < kFirst + 3; });
    std::mt19937 draw{std::uint32_t(day)};
    auto one = [&](const auto& pool) -> const QuestSpec& { return pool[draw() % std::size(pool)]; };
    const QuestSpec* three[]{&one(kDailyEasy), &one(kDailyMedium), &one(kDailyHard)};
    for (int i = 2; i >= 0; --i) all.emplace(all.begin(), Variant(kFirst + i), quest(*three[i]));
    player.set("chicago_daily_day", Variant(day));
}

void top_up_quests(Variant& player) {
    Variant* quests = player.find("quests");
    if (!quests || !quests->is_dictionary()) return;
    constexpr std::int64_t kFirst = 900001, kCount = std::size(kChicagoQuests), kOpen = 8;
    auto& all = quests->pairs();
    // the eight repeating ones the hundred replaced
    std::erase_if(all, [](const auto& p) {
        const Variant* t = p.second.find("title");
        const std::string s = t ? t->as_string() : std::string();
        for (const char* old : {"Catch Any Creatures", "Catch Creatures at Night", "Catch Creatures by Lamplight",
                                "Catch Shining or Better Creatures", "Catch Deep Sea Creatures", "Dig Up Buried Finds",
                                "Win Scratch Offs", "Collect from your Fishing Buddies"})
            if (s == old) return true;
        return false;
    });
    std::set<std::int64_t> used;
    std::int64_t open = 0;
    if (const Variant* done = player.find("chicago_quests_done"))
        for (const Variant& v : done->items()) used.insert(v.as_int());
    for (const auto& [id, q] : all)
        if (id.as_int() >= kFirst && id.as_int() < kFirst + kCount) used.insert(id.as_int()), ++open;
    for (std::int64_t i = 0; i < kCount && open < kOpen; ++i)
        if (!used.count(kFirst + i)) all.emplace_back(Variant(kFirst + i), quest(kChicagoQuests[i])), ++open;
    daily_quests(player);
}

// _journal_check
void Saves::log_missing_creatures(V& journal) const {
    for (const char* table : {"lake", "ocean", "rain", "water_trash", "alien", "void"})
        if (!journal.find(table)) journal.set(table, V::dictionary());
    for (const auto& [id, info] : game_.items) {
        if (info.category == "tool") continue;
        V* table = journal.find(info.loot_table);
        if (!table || !table->is_dictionary() || table->find(id)) continue;
        table->set(id, V::dictionary({{"count", 0}, {"record", 0.0}, {"quality", V::array()}}));
    }
}

// _missing_quest_check
void Saves::add_missing_quests(V& quests, const V& completed) {
    static constexpr QuestSpec kVoid{"Catch CREATURE", "catch", "fish_void_voidfish", 0, 25,
                                     {"title_freaky", "eye_wobble"},
                                     "res://Assets/Textures/Creatures/VoidFish/void_fish_animated.tres", 2, true};
    auto title = [](const V& q) {
        const V* t = q.find("title");
        return t ? t->as_string() : std::string();
    };
    const bool present = std::any_of(quests.pairs().begin(), quests.pairs().end(),
                                     [&](const auto& p) { return title(p.second) == kVoid.title; });
    if (!present && !completed.contains(kVoid.title))
        quests.pairs().emplace_back(V(std::int64_t(random_())), quest(kVoid));
    std::erase_if(quests.pairs(), [&](const auto& p) {
        const std::string name = title(p.second);
        return name.starts_with("Fill all Journal Entries in ") && name.ends_with(" Quality");
    });
}

// PlayerData._reset_save
Variant Saves::starting_save() {
    V unlocked = V::array();
    for (const char* id : kStartingCosmetics) unlocked.items().emplace_back(id);
    V equipped = V::dictionary(
        {{"species", "species_cat"}, {"pattern", "pattern_none"}, {"primary_color", "pcolor_white"},
         {"secondary_color", "scolor_tan"}, {"hat", "hat_none"}, {"undershirt", "shirt_none"},
         {"overshirt", "overshirt_none"}, {"title", "title_rank_1"}, {"bobber", "bobber_default"},
         {"eye", "eye_halfclosed"}, {"nose", "nose_cat"}, {"mouth", "mouth_default"},
         {"accessory", V::array()}, {"tail", "tail_cat"}, {"legs", "legs_none"}});

    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    V journal = V::dictionary();
    log_missing_creatures(journal);
    V quests = V::dictionary();
    for (const QuestSpec& q : kStartingQuests) quests.pairs().emplace_back(V(std::int64_t(random_())), quest(q));
    add_missing_quests(quests, V::array());

    V out = V::dictionary();
    out.set("inventory", V::array({item("empty_hand", 0), item("fishing_rod_simple", 1)}));
    out.set("hotbar", V::dictionary({{0, 1}, {1, 0}, {2, 0}, {3, 0}, {4, 0}}));
    out.set("cosmetics_unlocked", std::move(unlocked));
    out.set("cosmetics_equipped", std::move(equipped));
    out.set("muted_players", player_.find("muted_players") ? *player_.find("muted_players") : V::array());
    out.set("hidden_players", player_.find("hidden_players") ? *player_.find("hidden_players") : V::array());
    out.set("recorded_time", V::dictionary({{"hour", utc.tm_hour},
                                            {"minute", std::floor(utc.tm_min / 5.0) * 5},
                                            {"second", 0}}));
    out.set("shop", *player_.find("shop"));
    out.set("money", 25);
    out.set("bait_inv", V::dictionary({{"", 0}, {"worms", 5}, {"cricket", 0}, {"leech", 0}, {"minnow", 0},
                                       {"squid", 0}, {"nautilus", 0}}));
    out.set("bait_selected", "worms");
    out.set("bait_unlocked", strings_of({"", "worms"}));
    out.set("journal", std::move(journal));
    out.set("quests", std::move(quests));
    out.set("completed_quests", V::array());
    out.set("level", 1);
    out.set("xp", 0);
    out.set("max_bait", 5);
    out.set("lure_unlocked", strings_of({""}));
    out.set("lure_selected", "");
    out.set("saved_aqua_fish", V::dictionary({{"id", "empty"}, {"size", 1.0}, {"ref", 0}, {"quality", 0}}));
    out.set("inbound_mail", V::array());
    out.set("rod_power", 0);
    out.set("rod_speed", 0);
    out.set("rod_chance", 0);
    out.set("rod_luck", 0);
    out.set("saved_tags", V::array());
    out.set("loan_level", 0);
    out.set("loan_left", 250);
    out.set("buddy_level", 0);
    out.set("buddy_speed", 0);
    out.set("guitar_shapes", guitar_shapes());
    out.set("fish_caught", 0);
    out.set("cash_total", 25);
    out.set("voice_pitch", 1.5);
    out.set("voice_speed", 5);
    out.set("locked_refs", V::array());
    return out;
}

void Saves::reset_slot(int slot) {
    last_ = current_ = slot;
    player_ = starting_save();
    write_slot(slot);
}

// _save_slot: the save and its backup
void Saves::write_slot(int slot) {
    if (read_only_) return;
    V out = V::dictionary();
    for (const char* key : kSlotKeys) {
        const std::string name = key;
        if (name == "new_cosmetics") out.set(name, V::array());
        else if (name == "version") out.set(name, kGameVersion);
        else if (const V* value = player_.find(name)) out.set(name, *value);
    }
    write_var_file(slot_path(slot), out);
    write_var_file(backup_path(slot), out);
}

bool Saves::quick_save() {
    if (current_ == -1) return false;
    write_slot(current_);
    return true;
}

Options options_from(const Variant& d) {
    Options o;
    auto number = [&](const char* key, double fallback) {
        const V* v = d.find(key);
        return v ? v->as_real(fallback) : fallback;
    };
    if (const V* res = d.find("res"); res && res->type() == V::kVector2)
        for (int i = 0; i < int(kResolutions.size()); ++i)
            if (kResolutions[i].w == int(res->x()) && kResolutions[i].h == int(res->y())) o.choice[kResolution] = i;
    for (const auto& [choice, key] : kPlainChoices) {
        const int limit = choice == kFullscreen ? 3
                          : choice == kViewDistance || choice == kPixel || choice == kInvert ? 4 : 2;
        const double value = number(key, o.choice[choice]);
        if (value >= 0 && value < limit) o.choice[choice] = int(value);
    }
    const double fps = number("fps_limit", 0);
    for (int i = 0; i < 4; ++i)
        if (fps == kFpsLimits[i]) o.choice[kFpsLimit] = i;
    for (const auto& [slider, key] : kVolumes)
        o.slider[slider] = int(std::lround(std::clamp(number(key, o.slider[slider] / 100.0), 0.0, 2.0) * 100));
    o.slider[kSensitivity] = int(std::lround(std::clamp(number("mouse_sens", 0.05), 0.001, 0.1) * 1000));
    if (const V* binds = d.find("key_rebindings"); binds && binds->is_array())
        for (const V& bind : binds->items()) {
            if (!bind.is_array() || bind.items().size() < 2) continue;
            for (int i = 0; i < kKeyCount; ++i)
                if (bind.items()[0].as_string() == bindings()[i].action && bind.items()[1].as_int() > 0)
                    o.keys[i] = int(bind.items()[1].as_int());
        }
    return o;
}

void options_into(const Options& o, Variant& d) {
    // in the order _reset_general_save creates them
    d.set("res", V::vector2(float(kResolutions[o.choice[kResolution]].w), float(kResolutions[o.choice[kResolution]].h)));
    d.set("fullscreen", o.choice[kFullscreen]);
    d.set("vsync", o.choice[kVsync]);
    d.set("fps_limit", kFpsLimits[o.choice[kFpsLimit]]);
    d.set("water", o.choice[kWater]);
    d.set("view_distance", o.choice[kViewDistance]);
    d.set("pixel", o.choice[kPixel]);
    for (const auto& [slider, key] : kVolumes) d.set(key, o.slider[slider] * 0.01);
    d.set("mouse_sens", o.slider[kSensitivity] / 1000.0);
    d.set("mouse_invert", o.choice[kInvert]);
    V binds = V::array();
    for (int i = 0; i < kKeyCount; ++i)
        if (o.keys[i] != bindings()[i].key) binds.items().push_back(V::array({bindings()[i].action, o.keys[i]}));
    d.set("key_rebindings", std::move(binds));
    for (const auto& [choice, key] : kPlainChoices) d.set(key, o.choice[choice]);
}

}  // namespace chicago
