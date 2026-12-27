// the backpack (HUD/playerhud.tscn, main/menu): inventory, journal, the wardrobe
#pragma once
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "hud/bag_art.hpp"
#include "save/game_data.hpp"
#include "render/renderer.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"
#include "core/variant.hpp"

namespace chicago {

class Backpack {
public:
    enum Tab { Inventory, Journal, Customize, Letters, Players };
    void for_thumbs() { thumbs_ = true; }  // a larger close button
    // whether an item is under the point: what a right click would star
    bool item_at(float x, float y, const Variant& player, const GameData& game, float width, float height);
    // what the players tab lists (playerlist.gd)
    struct Person {
        std::uint64_t id = 0;
        std::string name;
        int ping = 0;
        bool muted = false, blocked = false, self = false;
    };
    struct Roster {
        std::string server = "Solo World";
        int cap = 12;
        bool host = false, requesting = false;  // requesting: joins need an answer
        bool online = false;
        std::vector<Person> members, requests, banned, hidden;
    };
    void set_roster(Roster roster) { roster_ = std::move(roster); }
    struct Result {
        bool changed = false;    // the save
        bool dressed = false;    // what the player wears
        std::int64_t equip = -1; // an item to take in hand
        std::string notice, sound;
        std::string menu;  // a buton of the pause menu's, under thumbs
        std::string act;          // on a palyer: mute block kick ban accept deny unban unblock
        std::uint64_t who = 0;    // their id (unban: the place in the list)
    };
    Backpack(Renderer& renderer, const std::string& game_dir);
    void set_scale(float scale);
    bool is_open() const { return open_; }
    // true when the mouse has just come over a cosmetic
    bool hover(float x, float y, Variant& player, const GameData& game, float width, float height);
    void open(Tab tab = Inventory);
    void close() {
        if (open_) art_.reverse();
        open_ = false;
    }
    void step() { ++spin_, fade_ += ((open_ ? 1.0f : 0.0f) - fade_) * 0.16f, art_.step(open_); }
    void set_ahead(float seconds) { art_.set_ahead(seconds); }
    Tab tab() const { return tab_; }

    // mouse in virtual units, `right` is the right button
    static std::string toggle_favourite(Variant& player, std::int64_t ref);
    Result click(float x, float y, bool right, Variant& player, const GameData& game, float width, float height);
    // 1 to 5 over an item puts it on the hotbar
    Result bind(int slot, float x, float y, Variant& player, const GameData& game, float width, float height);
    void scroll(int rows);  // wheel notches
    // the wheel over the wardrobe's view zooms it instead
    bool zoom_at(float x, float y, int steps, float width, float height);
    float zoom() const { return zoom_; }
    float focus() const { return focus_; }  // the height zoomed in on
    void draw(std::vector<Quad>& out, const Variant& player, const GameData& game,
              float mouse_x, float mouse_y, float width, float height);
    // the wardrobe's view of the player, turned by its slider
    void set_preview(TextureId texture) { preview_ = texture; }
    // the inventory's hovered item (0: none), and the shape of its view
    std::int64_t shown_ref() const { return shown_ref_; }
    float show_aspect() const { return show_aspect_; }
    float turn() const { return turn_; }  // degrees
    void drag(float x, float y, float width, float height);
    // the voice sliders: true if (x, y) set one
    bool slide(float x, float y, Variant& player, const GameData& game, float width, float height) const;
    // where that view is
    static Rect window(float width, float height);
    // for tests: the middle of the nth thing that can be clicked, of a kind
    bool center(const std::string& kind, int n, const Variant& player, const GameData& game, float width,
                float height, float& x, float& y) const;

private:
    bool thumbs_ = false;
    int spin_ = 0;  // physics ticks, for the turning badge
    struct Button {
        std::string kind, id, text;
        Rect rect;
        std::int64_t ref = 0;
        int index = 0;
        bool disabled = false, selected = false;
        Rect clip{0, 0, 0, 0};  // the scrolled box it is in
    };
    struct Label { std::string text; float x, y; bool heading = false; };
    struct Icon { std::string act; Rect rect; int picture; bool disabled; };
    struct Row { Rect rect; std::string name, ping; std::uint64_t who; std::vector<Icon> icons; };
    struct Listing { std::vector<Row> rows; std::vector<Label> labels; float content = 0; };
    Listing players_list(Rect main) const;
    Rect page_tab(Rect main, int i) const;
    struct Page {
        std::vector<Button> buttons;
        std::vector<Label> labels;
        std::vector<Rect> knots;
        Listing roster;
        Rect view{0, 0, 0, 0};  // what scrolls, and by how far it can
        float content = 0;
    };
    Page layout(const Variant& player, const GameData& game, float width, float height) const;
    TextureId texture(const std::string& path);

    Renderer& renderer_;
    BagArt art_;
    Roster roster_;
    int roster_page_ = 0;
    std::string game_;
    std::map<std::string, TextureId> textures_;
    std::unique_ptr<Font> font_;
    float scale_ = 0, fade_ = 0, turn_ = 0, zoom_ = 1, focus_ = 0.4f;
    TextureId preview_ = 0;
    float show_aspect_ = 1.3f;
    bool open_ = false;
    Tab tab_ = Inventory;
    std::string hovered_;
    std::string inventory_tab_ = "tool", wardrobe_ = "body", journal_ = "lake", shown_;  // shown_: hovered entry
    std::int64_t shown_ref_ = 0;
    int page_ = 0, scroll_ = 0, max_scroll_ = 0;  // scroll: pixels
    Rect view_{0, 0, 0, 0};  // what scrolls, as last laid out
};

}  // namespace chicago
