// Scenes/Singletons/UserSave: the general save and the four save slots
#pragma once
#include <array>
#include <filesystem>
#include <optional>
#include <random>
#include <span>

#include "save/game_data.hpp"
#include "menus/options.hpp"
#include "core/variant.hpp"

namespace chicago {

inline constexpr int kSlots = 4;

// keeps eight of Chicago's hundred quests on the board
void top_up_quests(Variant& player);

class Saves {
public:
    // a read-only instance never touches the folder, for captures
    Saves(std::filesystem::path folder, const GameData& game, bool read_only = false);

    // copies the original game's saves from the first folder that has any, if ours has none
    std::filesystem::path import_from(std::span<const std::filesystem::path> folders);

    // what UserSave does when the game starts: reads the general save
    void start(Options& options);
    void save_general(const Options& options);
    // ours: a muted microphone stays muted until it is unmuted
    bool voice_muted() const;
    void set_voice_muted(bool muted);

    int current_slot() const { return current_; }
    int last_slot() const { return last_; }
    // true if a slot was written, so the "autosaving" icon should show
    bool quick_save();
    void load_slot(int slot);
    void reset_slot(int slot);
    // the slot's file, for the selection scren
    std::optional<Variant> quick_open(int slot) const;
    // PlayerData, under the names a save file uses
    const Variant& player() const { return player_; }
    Variant& player() { return player_; }  // the game changes it, then quick_save
    const GameData& game() const { return game_; }

    std::filesystem::path slot_path(int slot) const;
    std::filesystem::path backup_path(int slot) const;
    std::filesystem::path general_path() const { return folder_ / "webfishing_general_data.sav"; }

private:
    void write_slot(int slot);
    Variant starting_save();
    void repair();  // the checks _load_save runs on what it read
    void add_missing_quests(Variant& quests, const Variant& completed);
    void log_missing_creatures(Variant& journal) const;
    void set_aside(const std::filesystem::path& file) const;

    std::filesystem::path folder_;
    const GameData& game_;
    bool read_only_;
    int current_ = -1, last_ = -1;
    Variant player_, general_;
    std::mt19937 random_{std::random_device{}()};
};

// PlayerData.player_options to and from the settings menu's form
Options options_from(const Variant& player_options);
void options_into(const Options& options, Variant& player_options);

}  // namespace chicago
