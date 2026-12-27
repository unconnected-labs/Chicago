// the in-game screens of the original: the pause menu
#pragma once
#include "hud/shop_data.hpp"
#include "hud/bag_art.hpp"
#include <array>
#include <map>
#include <utility>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "audio/audio.hpp"
#include "fishing/fishing.hpp"
#include "hud/ui.hpp"

namespace chicago {

class PauseMenu {
public:
    enum class Action { None, Resume, Invite, Spawn, Settings, Save, Quit, QuitDesktop };
    PauseMenu(Renderer& renderer, Audio& audio, const std::string& game_dir);
    void open(bool online, const std::string& code, unsigned port = 0);
    void set_scale(float scale);
    void motion(float x, float y, float width, float height);  // virtual units
    void press(bool down);
    Action release();
    void step();  // 60 Hz
    void draw(std::vector<Quad>& out, float width, float height, float scale) const;
    // the centre of a button, for tests
    bool button_center(Action action, float width, float height, float& x, float& y) const;

private:
    enum Item { kResume, kShowCode, kInvite, kSpawn, kSettings, kSeparator, kSave, kQuit, kDesktop, kCode, kCopy };
    struct Placed { int item; Rect rect; };
    std::vector<Placed> layout(float width, float height) const;

    Renderer& renderer_;
    Audio& audio_;
    std::string game_, code_;
    TextureId tree_;
    std::unique_ptr<Font> button_font_, label_font_;
    float scale_ = 0, fade_ = 0;
    std::array<float, 11> ratio_{};
    int hovered_ = -1, pressed_ = -1;
    bool online_ = false, code_shown_ = false;
    unsigned port_ = 0;  // shown beside the code, to whoever hosts
    std::array<int, 3> sounds_{};
};

class ReelScreen {
public:
    ReelScreen(Renderer& renderer, Audio& audio, const std::string& game_dir);
    void set_scale(float scale);
    void start(int quality, int star_worth = 0);
    // which challenge star is under that spot (1080p units), -1 none. popped() throws its sparkles
    int star_at(float x, float y, float zoom) const;
    int popped(int id);  // gives what it was worth
    // follows the fight each 60 hz frame
    void step(const Reel* reel, bool held, bool clicked);
    bool visible() const { return frame_ >= 0; }
    void hide() { frame_ = -1; }
    // `zoom`: the panel grown about its middle, for a phone
    void draw(std::vector<Quad>& out, float scale, float zoom = 1) const;
    void set_smooth(bool on) { smooth_ = on; }  // the bars, stepped as the original

private:
    bool smooth_ = false;
    std::vector<Reel::Star> challenge_;
    int star_worth_ = 0;
    TextureId challenge_star_ = 0, gold_stars_ = 0;
    std::array<int, 2> cash_{};
    struct Yank { float position; int health, max_health; };

    Renderer* renderer_ = nullptr;
    std::string game_;
    Audio& audio_;
    std::mt19937 random_{std::random_device{}()};
    TextureId back_, front_, disk_, knob_, bar_, hp_, fade_, star_, progress_, chasing_, thrash_, hold_, yank_warning_, patient_;
    bool waiting_ = false;
    std::array<TextureId, 3> countdown_{};
    std::unique_ptr<Font> font_;
    float scale_ = 0;

    int frame_ = -1, ending_ = -1, quality_ = 0;
    std::vector<Yank> yanks_;
    float main_progress_ = 0, bad_progress_ = -20;
    bool active_ = false, thrashing_ = false, at_yank_ = false, won_ = false;
    int recent_reel_ = 0, recent_yank_ = 0;
    float slide_ = -1000, shake_x_ = 0, turn_ = 0, pivot_turn_ = 0, vibrate_ = 0, bars_ = 0, clock_ = 0;
    // the panel after the fish wins (the original's RigidBody2D)
    float flop_x_ = 0, flop_y_ = 0, flop_vx_ = 0, flop_vy_ = 0, torque_ = 0;
    float warn_x_ = 606, warn_y_ = 637;
    // shatter_particle(_solo).tscn on a hit, "stars" on a win
    struct Bit { float x, y, vx, vy, angle, spin, age; bool star; bool gold = false; };
    std::vector<Bit> bits_;
    void burst(float x, float y, int count, bool star);
    TextureId shatter_, starburst_;
    std::array<int, 5> sounds_{};
};

// the sell shop (HUD/Shop with ShopSetups/sell_shop.tscn)
class ShopScreen {
public:
    ShopScreen(Renderer& renderer, Audio& audio, const std::string& game_dir);
    void for_thumbs() { thumbs_ = true; }  // a larger close button
    // false if there is no such shop
    bool open(const std::string& id, const Variant& player);
    void scroll(int rows);
    void close() { shown_ = false; }
    bool is_open() const { return shown_; }
    void set_scale(float scale);
    void motion(float x, float y) { mouse_x_ = x, mouse_y_ = y; }  // virtual units
    float cut() const { return thumbs_ ? 200.0f : 0.0f; }          // off the panel's heigth
    void press() { pressed_ = true; }
    // what to tell the player after a sale or restock
    std::string take_notice() { return std::exchange(notice_, {}); }
    // buys or sells, true if the save changed
    bool release(Variant& player, const GameData& game);
    void step();  // 60 Hz
    void draw(std::vector<Quad>& out, const Variant& player, const GameData& game, float width, float height);
    // for tests: the centre of the sell-all buton
    static void sell_all_center(float& x, float& y) { x = 1024, y = 516; }

private:
    bool thumbs_ = false;
    enum class What { Close, SellAll, Bait, Item, Buy, Camp, Quest };
    struct Button {
        What what;
        Rect rect;
        int cost = 0;
        std::int64_t ref = 0;
        std::string bait, icon, name, body;
        bool disabled = false;
        const ShopSetup::Entry* entry = nullptr;
        std::string price;
        Color tint{1, 1, 1, 1};
        int quality = 0;  // for its tooltip's stars and grade
    };
    struct Heading { std::string text; float knot, label; };
    ShopSetup setup_;
    float scroll_ = 0, tall_ = 0;
    std::vector<Heading> headings(const Variant& player, const GameData& game, std::vector<Button>* out) const;
    std::vector<Button> buttons(const Variant& player, const GameData& game) const;
    TextureId texture(const std::string& path);

    Renderer& renderer_;
    Audio& audio_;
    std::string game_;
    std::map<std::string, TextureId> textures_;
    std::unique_ptr<Font> font_, small_;  // small_: the quest cards' titles
    std::mt19937 random_{std::random_device{}()};
    float scale_ = 0, alpha_ = 0, cash_ = 0, mouse_x_ = 0, mouse_y_ = 0;
    bool shown_ = false, pressed_ = false;
    std::string line_;
    int typed_ = 0, type_timer_ = 0;
    int bell_ = -1, voice_ = -1, cash_sound_[2]{-1, -1};
    // float_number.tscn: rises from the click for 70 frames
    struct Float { std::string text; float x, y; int age; };
    std::vector<Float> floats_;
    std::string notice_;
    void used(const std::string& floating);
};

// the HUD shown while playing (HUD/playerhud.tscn, main/in_game): the menu buttons
struct ChatLine {
    std::string name, text;
    Color color{1, 1, 1, 1};
    bool me = false, local = false;
    bool tinted = false;  // the whole line in `color`, not just the name
};

struct HudState {
    float mouse_x = -1, mouse_y = -1;  // virtual units, for the hotbar's tooltips
    std::string prompt;  // what e would do, empty: nothing
    bool touch = false;  // no keys to name
    int equipped = 1;    // hotbar slot in the hand
    struct Note { std::string text; float life; bool bad = false; };
    bool notes_lower = false;  // smth has the top middle
    std::vector<Note> notes;  // text, seconds it has left, red or green
    const std::vector<ChatLine>* chat = nullptr;
    float chat_alpha = 1, panel_alpha = 1;
    bool typing = false, hidden = false;
    std::string help;  // item_help: what a click does now
    std::string typed;
    // HUD/StatusEffectbox: what the brews are doing
    struct Effect {
        int icon;  // effect_iconsN
        const char* name;
        const char* what;
        int minutes;
        bool fading;  // under a minute, or a short one
    };
    std::vector<Effect> effects;
};

class Hud {
public:
    enum class Click { None, Menu, Slot };
    enum class Press { None, Button, Bar, Line, Link };  // on the chat
    bool local_chat() const { return chat_local_; }
    bool chat_out() const { return !chat_hidden_ && !chat_away_; }
    // out of the way for now, while a window is up
    void chat_away(bool away) { chat_away_ = away; }
    Hud(Renderer& renderer, const std::string& game_dir);
    void set_scale(float scale);
    void step(bool prompting);  // 60 Hz
    // what is under a click, in virtual units
    Click click(float x, float y, float width, float height, int& slot);
    int slot_at(float x, float y, float width, float height) const;  // the hotbar's, or -1
    bool over_chat(float x, float y, float width, float height) const;
    int chat_mouse(float x, float y, float width, float height);  // 1: the pointer came onto a buton
    Press chat_press(float x, float y, float width, float height, bool typing);
    // what Press::Link was on
    const std::string& chat_link() const { return pressed_link_; }
    // the whole message under the pointer (its link, if on one), or nothing
    std::string chat_text_at(float x, float y) const;
    bool chat_release(float x, float y, float width, float height);  // true: a buton had been pressed
    // a touch screen: the chat starts put away, and the small things grow
    void for_thumbs() { chat_hidden_ = true, corner_ = 2.0f, hotbar_scale_ = 1.45f; }
    void scroll_chat(int rows) { chat_back_ += rows; }  // up is positive
    void draw(std::vector<Quad>& out, const HudState& state, const Variant& player, const GameData& game,
              float width, float height);
    static constexpr float kNoteTime = 3.3f;
    // HUD/dialogue.gd: the box under a catch, typed out
    void dialogue(std::vector<Quad>& out, const std::vector<std::pair<std::string, Color>>& runs, int shown,
                  float width, float height);

private:
    TextureId texture(const std::string& path);
    // ui_chat.cpp
    Rect chat_rect(float width, float height) const;
    Rect chat_line(const Rect& chat) const;  // where typing goes
    void into_chat(float& x, float& y) const;  // the pointer, before the chat was enlarged
    void grow_chat(std::vector<Quad>& out, std::size_t from) const;
    float corner_ = 1, hotbar_scale_ = 1;  // how much larger than the original's
    int chat_button_at(float x, float y, float width, float height) const;
    void draw_chat(std::vector<Quad>& out, const HudState& state, float width, float height);

    Renderer& renderer_;
    std::string game_;
    std::map<std::string, TextureId> textures_;
    std::unique_ptr<Font> font_;
    float scale_ = 0, clock_ = 0;
    int cloud_ = 0;
    std::string bait_shown_;  // the badge bounces when this changes
    float bounce_ = 1;        // seconds since it did
    bool chat_away_ = false, chat_hidden_ = false, chat_local_ = false, chat_expand_ = false;
    float chat_top_ = 0.66f;   // anchor_top, eased to 0.2 when expanded
    float chat_left_ = 0.02f;  // anchor_left, eased off the scren when hidden
    int chat_hover_ = -1, chat_down_ = -1;
    bool chat_drag_ = false;  // the scrollbar held
    Rect bar_{};
    float bar_tall_ = 0, bar_grip_ = 0;
    int bar_over_ = 0;
    int chat_back_ = 0;       // lines scrolled up from the newest
    std::vector<std::pair<Rect, std::string>> links_, said_;  // as last drawn
    std::string pressed_link_;
};

std::string rank_title(int level);
std::string rank_badge(int level);
int xp_goal(int level);
// the card that turns: a rank badge
void turning_card(std::vector<Quad>& out, TextureId picture, Rect r, float degrees, float scale);

// badge_popup.tscn: the bar that comes down as experience is earned
class RankPopup {
public:
    RankPopup(Renderer& renderer, const std::string& game_dir);
    void add(int amount, int level, int xp);  // as they stood before it
    bool showing() const { return lowered_ || time_ > 0; }
    void step();                              // a physics tick
    void clear() { lowered_ = false, time_ = 0, left_ = wait_ = 0, shake_ = 0; }
    void draw(std::vector<Quad>& out, float width, float height, float scale);

private:
    void set_level(int level);

    Renderer& renderer_;
    std::string game_;
    std::map<std::string, TextureId> badges_;
    std::unique_ptr<Font> font_;
    bool lowered_ = false;
    int level_ = 1, goal_ = 100, xp_ = 0, old_ = 0, left_ = 0, wait_ = 0;
    float time_ = 0, shake_ = 0, wave_ = 0, phase_ = 0, spin_ = 0, scale_ = 0;
};

class BaitMenu {
public:
    BaitMenu(Renderer& renderer, const std::string& game_dir);
    void for_thumbs() { thumbs_ = true; }  // a larger close button
    void set_scale(float scale);
    bool is_open() const { return open_; }
    void open() { open_ = true, fade_ = 0, hover_.clear(), art_.play("open", BagArt::kOpenFrames, 1.375f / 2); }
    void set_ahead(float seconds) { art_.set_ahead(seconds); }
    void close() {
        if (open_) art_.reverse();
        open_ = false;
    }
    // 1 as the lid clacks open, -1 as it shuts, otherwise 0: the animation's own cue
    int step() {
        fade_ += ((open_ ? 1.0f : 0.0f) - fade_) * 0.16f;
        const float before = art_.time();
        art_.step(open_);
        const float now = art_.time(), cue = 0.55f;
        return before < cue && now >= cue ? 1 : before > cue && now <= cue ? -1 : 0;
    }
    // a left click in virtual units
    bool click(float x, float y, float width, float height, Variant& player);
    // the wheel over a list longer than its panel
    void scroll(float x, float y, int by, float width, float height, const Variant& player);
    void draw(std::vector<Quad>& out, const Variant& player, float mouse_x, float mouse_y, float width,
              float height);
    // for tests: the middle of the nth bait buton
    static std::pair<float, float> bait_center(int row, float width, float height);

private:
    bool thumbs_ = false;
    struct Entry {
        std::string id, label, icon, title, description;
        bool lure, selected, disabled;
        Rect rect;
    };
    std::vector<Entry> entries(const Variant& player, float width, float height) const;
    TextureId texture(const std::string& path);
    // of one list: how many rows it has, and how many fit
    std::pair<int, int> rows(bool lure, float width, float height, const Variant& player) const;

    int first_[2]{};  // the top row shown: baits, lures
    Renderer& renderer_;
    std::string game_, hover_;
    std::map<std::string, TextureId> textures_;
    std::unique_ptr<Font> font_;
    float scale_ = 0, fade_ = 0;
    bool open_ = false;
    BagArt art_;
};

}  // namespace chicago
