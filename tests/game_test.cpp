// plays the tutorial from a new save with made-up input: walks, casts, reels
#include <set>
#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>

#include "hud/shop_data.hpp"
#include <algorithm>
#include "fishing/fishing.hpp"
#include "menus/lobby_menu.hpp"
#include "game/game.hpp"

using namespace chicago;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) std::printf("FAILED: %s\n", what), ++failures;
}

struct Driver {
    Game& game;
    void key(SDL_Scancode code, bool down) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = code;
        e.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
        game.event(e);
    }
    void tap(SDL_Scancode code) { key(code, true), key(code, false); }
    void button(bool down) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.button = SDL_BUTTON_LEFT;
        game.event(e);
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i) game.update(1.0f / 60.0f + 1e-6f, -1, -1, false);
    }
};

// somewhere dry to stand and a heading whose full cast lands in watter
bool fishing_spot(const Level& level, Vec3& at, float& yaw) {
    for (const Box& w : level.water)
        for (float x = w.lo.x; x < w.hi.x; x += 1)
            for (float z = w.lo.z; z < w.hi.z; z += 1) {
                float ground = 0;
                if (!level.floor_below(x, z, w.hi.y + 5, ground) || ground < w.hi.y) continue;
                for (int i = 0; i < 16; ++i) {
                    const float a = float(i) * 0.3926991f;
                    const float tx = x - std::sin(a) * 5.4f, tz = z - std::cos(a) * 5.4f;
                    float under = 0, surface = 0;
                    if (!level.water_surface(tx, tz, ground + 10, surface)) continue;
                    if (level.floor_below(tx, tz, ground + 10, under) && under > surface) continue;
                    if (ground < surface + 0.1f) continue;  // stand on dry land
                    at = {x, ground + kFeet, z};
                    yaw = a;
                    return true;
                }
            }
    return false;
}

}  // namespace

int main() {
    SDL_setenv_unsafe("CHICAGO_MUTE", "1", 1);  // the tests make no noise
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    const std::string game_dir = CHICAGO_GAME_DIR "/", base = SDL_GetBasePath();
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "chicago_game_test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    {
        std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
            SDL_CreateWindow("game test", 640, 360, Renderer::window_flags(SDL_getenv("CHICAGO_OPENGL")) | SDL_WINDOW_HIDDEN), &SDL_DestroyWindow);
        Renderer renderer(window.get(), base + "shaders/");
        Audio audio;
        const GameData data = load_game_data(game_dir);
        Saves saves(folder, data);
        Options options;
        saves.start(options);
        Session session;
        Game game(renderer, audio, game_dir, base + "shaders/", options, saves, session);
        game.set_hour(6000);
        game.resize(1.0f / 3, 640, 360, false, {640, 360});
        game.enter("Tester", {640, 360});
        Driver d{game};
        // CHICAGO_SHOTS=folder saves pics along the way
        auto shot = [&](const char* name) {
            const char* folder_name = SDL_getenv("CHICAGO_SHOTS");
            if (!folder_name) return;
            std::vector<Quad> quads;
            game.draw(quads);
            const std::string file = std::string(folder_name) + "/" + name + ".png";
            renderer.draw({0, 0, 0, 1}, quads, file.c_str());
        };
        auto money = [&] { return saves.player().find("money")->as_int(); };

        check(game.zone() == "tutorial_zone", "a new save starts in the tutorial");
        d.frames(120);
        check(game.body().on_floor, "the player stands on the ground");
        const Vec3 start = game.body().position;
        d.key(SDL_SCANCODE_W, true);
        d.frames(60);
        d.key(SDL_SCANCODE_W, false);
        check(length(game.body().position - start) > 1.5f, "walking moves the player");
        d.frames(30);
        d.tap(SDL_SCANCODE_SPACE);
        d.frames(10);
        check(!game.body().on_floor, "jumping leaves the ground");
        d.frames(90);
        check(game.body().on_floor, "and comes back down");

        // the exit is shut to the poor
        const Exit exit = game.level().exits.at(0);
        const Vec3 door = (exit.box.lo + exit.box.hi) * 0.5f;
        game.place(door, 0);
        d.tap(SDL_SCANCODE_E);
        check(game.zone() == "tutorial_zone" && money() == 25, "$25 is not enough to leave");

        Vec3 spot;
        float yaw = 0;
        check(fishing_spot(game.level(), spot, yaw), "the tutorial has somewhere to fish");
        game.place(spot, yaw);
        d.frames(30);
        d.tap(SDL_SCANCODE_1);
        d.frames(60);
        shot("rod");
        for (const auto& [ticks, name] : {std::pair{12500.0f, "dusk"}, std::pair{18000.0f, "night"}}) {
            game.set_hour(ticks), d.frames(3), shot(name);
        }
        game.set_hour(6000);
        {
            const float x = 796, y = 998;  // the first hotbar slot
            SDL_Event e{};
            e.button.button = SDL_BUTTON_RIGHT, e.button.x = x / 3, e.button.y = y / 3;
            auto press = [&] {
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
                d.frames(5);
            };
            auto starred = [&] { const Variant* v = saves.player().find("locked_refs"); return v ? v->items().size() : 0; };
            const std::size_t before = starred();
            press(), shot("hotbar_favourite");
            check(starred() == before + 1, "right click stars the hotbar slot");
            press();
            check(starred() == before, "and a second takes it away");
        }
        int caught = 0;
        // bites are random: 6% or so every couple of seconds
        for (int attempt = 0; attempt < 20 && caught == 0; ++attempt) {
            const std::size_t had = saves.player().find("inventory")->items().size();
            d.button(true);
            d.frames(90);
            d.button(false);
            if (attempt == 0) d.frames(45), shot("cast"), d.frames(100), shot("waiting");
            for (int f = 0; f < 60 * 600 && !game.reel() && !game.idle(); ++f) d.frames(1);
            if (!game.reel()) {
                d.frames(60);
                continue;
            }
            bool held = false;
            int reeled = 0;
            while (const Reel* reel = game.reel()) {
                if (reel->at_yank()) {
                    d.button(false), d.button(true), held = true;
                } else if (!held) {
                    d.button(true), held = true;
                }
                d.frames(1);
                if (++reeled == 260) shot("reel");
            }
            d.button(false);
            d.frames(60);
            if (saves.player().find("inventory")->items().size() > had) ++caught;
        }
        check(caught == 1, "a fish can be caught");
        for (int f = 0; f < 300 && !game.showing_catch(); ++f) d.frames(1);
        check(game.showing_catch(), "the catch is held up");
        d.frames(240);
        shot("catch");
        // one click finishes the typing, another closes
        d.button(true), d.button(false), d.frames(30);
        if (game.showing_catch()) d.button(true), d.button(false);
        d.frames(120);
        check(game.idle(), "and put away");

        d.tap(SDL_SCANCODE_B);
        d.frames(60);
        check(game.choosing_bait(), "B opens the tacklebox");
        {
            const auto [x, y] = BaitMenu::bait_center(1, 1920, 1080);  // worms, selected: take none
            const auto [nx, ny] = BaitMenu::bait_center(0, 1920, 1080);
            auto click = [&](float cx, float cy) {
                SDL_Event e{};
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = cx / 3, e.button.y = cy / 3;
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
            };
            click(nx, ny);
            check(saves.player().find("bait_selected")->as_string().empty(), "no bait can be chosen");
            click(x, y);
            check(saves.player().find("bait_selected")->as_string() == "worms", "and worms put back");
        }
        shot("bait");
        d.tap(SDL_SCANCODE_B);
        check(!game.choosing_bait(), "B closes it");

        d.tap(SDL_SCANCODE_TAB);
        d.frames(60);
        check(game.backpack().is_open(), "Tab opens the backpack");
        {
            float x = 0, y = 0;
            auto find = [&](const char* kind, int n) {
                return game.backpack().center(kind, n, saves.player(), saves.game(), 1920, 1080, x, y);
            };
            auto click = [&] {
                SDL_Event e{};
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = x / 3, e.button.y = y / 3;
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
            };
            auto hover = [&] { game.update(0, x / 3, y / 3, false); };
            check(find("item", 0), "the tools are in it");
            hover(), d.frames(2), game.update(0, x / 3, y / 3, false), shot("backpack");
            {
                SDL_Event e{};
                e.button.button = SDL_BUTTON_RIGHT, e.button.x = x / 3, e.button.y = y / 3;
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
                d.frames(5), game.update(0, x / 3, y / 3, false), shot("favourite");
                const Variant* locked = saves.player().find("locked_refs");
                check(locked && !locked->items().empty(), "right click favourites an item");
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
                locked = saves.player().find("locked_refs");
                check(locked && locked->items().empty(), "and again takes it off");
            }
            check(find("tab", 1), "there is a journal");
            click(), d.frames(10);
            check(find("creature", 0), "with creatures in it");
            for (const auto& [id, item] : saves.game().items)
                check(item.icon.empty() || (item.icon.ends_with(".png") && std::filesystem::exists(game_dir + item.icon)),
                      (id + " has a picture that can be drawn").c_str());
            game.update(0, x / 3, y / 3, false), shot("journal");
            check(find("tab", 2), "and a wardrobe");
            click(), d.frames(60);
            check(find("wear", 1), "with things to wear");
            const std::string before = saves.player().find("cosmetics_equipped")->find("species")->as_string();
            click();
            check(saves.player().find("cosmetics_equipped")->find("species")->as_string() != before,
                  "another species can be chosen");
            d.frames(30), shot("wardrobe");
            find("wear", 0), click();
            check(find("wardrobe", 3), "the wardrobe has a misc page");
            click(), d.frames(30);
            find("voice", 0);  // lays the page out, so it knows how far it scrolls
            for (int i = 0; i < 30; ++i) game.backpack().scroll(1);
            d.frames(2);
            find("voice", 0), x += 100, click(), d.frames(10);
            check(saves.player().find("voice_pitch")->as_real() > 1.6, "the voice pitch can be raised");
            shot("voice");
            x -= 100, click();
        }
        d.tap(SDL_SCANCODE_TAB);
        d.frames(60);
        check(!game.backpack().is_open(), "Tab closes it");

        game.place(game.level().npcs.at(0).at + Vec3{1, 0, 0}, 0);
        d.frames(2);
        d.tap(SDL_SCANCODE_E);
        check(game.shopping(), "the seller opens the shop");
        d.frames(60);
        shot("shop");
        {
            float x = 0, y = 0;
            ShopScreen::sell_all_center(x, y);
            SDL_Event e{};
            e.button.button = SDL_BUTTON_LEFT;
            e.button.x = x / 3, e.button.y = y / 3;
            e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
            e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
        }
        d.tap(SDL_SCANCODE_ESCAPE);
        check(!game.shopping(), "escape closes the shop");
        check(money() > 25, "selling pays");
        check(saves.player().find("inventory")->items().size() == 2, "only the tools are left");

        {
            // every shop opens, the fishing store sells a lure
            const std::int64_t had = money();
            saves.player().set("money", std::int64_t{1000});
            const struct { const char *zone, *spawn, *shop; } shops[]{
                {"hub_building_zone", "hub_entrance", "general_shop"},
                {"hub_building_zone", "hub_entrance", "progression_shop"},
                {"main_zone", "start", "vending"},
                {"main_zone", "start", "boat"},
                {"main_zone", "start", "quest_board"}};
            for (const auto& shop : shops) {
                game.warp(shop.zone, shop.spawn);
                d.frames(2);
                const Level::Npc* npc = nullptr;
                for (const auto& n : game.level().npcs)
                    if (n.shop == shop.shop) npc = &n;
                if (!npc) continue;
                game.place(npc->at + Vec3{0.6f, 0.5f, 0}, 0);
                d.frames(1);
                d.tap(SDL_SCANCODE_E);
                check(game.shopping(), shop.shop);
                d.frames(90);
                shot(shop.shop);
                d.tap(SDL_SCANCODE_ESCAPE);
                d.frames(30);
            }
            saves.player().set("money", had);
            game.warp("tutorial_zone", "start");
            d.frames(30);
        }

        {
            check(LobbyMenu::warnings_for(0, 12).empty(), "a plain lobby has no warning");
            check(LobbyMenu::warnings_for(1u << 6, 12).size() == 1, "mature warns");
            check(LobbyMenu::warnings_for(1u << 6, 16).size() == 2, "mature and large warns twice");
            // sitting and a wave
            game.emote(1);
            d.frames(30);
            shot("sit");
            game.emote(1);
            game.emote(0);
            d.frames(20);
            shot("wave");
            SDL_Event c{};
            c.type = SDL_EVENT_KEY_DOWN;
            c.key.key = SDLK_C;
            c.key.scancode = SDL_SCANCODE_C;
            game.event(c);
            d.frames(20);
            shot("wheel");
            c.type = SDL_EVENT_KEY_UP;
            game.event(c);
            d.frames(20);
        }

        {
            // Props: put a table and an island raft down, travel and come back
            game.warp("main_zone", "start");
            {
                if (!game.level().bouncers.empty()) {
                    const Box pad = game.level().bouncers.front();
                    game.place({(pad.lo.x + pad.hi.x) / 2, pad.hi.y + 1.5f, (pad.lo.z + pad.hi.z) / 2}, 0);
                    float top = 0;
                    for (int i = 0; i < 90; ++i) d.frames(1), top = std::max(top, game.body().position.y);
                    check(top > pad.hi.y + 5, "a blue mushroom throws you up");
                    // with a key held, the push carries all the way to the landing
                    game.warp("main_zone", "start");
                    d.frames(5);
                    const Vec3 middle{(pad.lo.x + pad.hi.x) / 2, pad.hi.y + 1.2f, (pad.lo.z + pad.hi.z) / 2};
                    game.place(middle + Vec3{0, 0, 7}, 0);
                    game.look(0, -15, 9);
                    d.frames(20);
                    shot("mushroom");
                    game.place(middle, 0);
                    d.key(SDL_SCANCODE_W, true);
                    int flown = 0;
                    float furthest = 0;
                    for (; flown < 200; ++flown) {
                        d.frames(1);
                        if (flown == 3) shot("squash");
                        if (flown == 30) shot("launch");
                        const Vec3 off = game.body().position - middle;
                        furthest = std::max(furthest, std::hypot(off.x, off.z));
                        if (flown > 20 && game.body().on_floor) break;
                    }
                    d.key(SDL_SCANCODE_W, false);
                    std::printf("mushroom: %g along in %d frames\n", double(furthest), flown);
                    check(furthest > 20, "and throws you a long way forward");
                } else {
                    check(false, "the main zone has mushrooms");
                }
                {
                    Variant& me = saves.player();
                    game.warp("main_zone", "start");  // off the mushroom
                    d.frames(120);
                    me.find("inventory")->items().push_back(Variant::dictionary(
                        {{"id", "potion_bounce"}, {"ref", std::int64_t(990001)}, {"size", 1.0}, {"quality", 0},
                         {"tags", Variant::array()}}));
                    const std::size_t had = me.find("inventory")->items().size();
                    for (auto& [slot, ref] : me.find("hotbar")->pairs())
                        if (slot.as_int() == 4) ref = Variant(std::int64_t(990001));
                    if (std::none_of(me.find("hotbar")->pairs().begin(), me.find("hotbar")->pairs().end(),
                                     [](const auto& p) { return p.first.as_int() == 4; }))
                        me.find("hotbar")->pairs().emplace_back(4, std::int64_t(990001));
                    d.tap(SDL_SCANCODE_5), d.frames(60);
                    d.button(true), d.button(false), d.frames(40);
                    shot("drinking");
                    d.frames(120);
                    check(me.find("inventory")->items().size() == had - 1, "a drunk brew is used up");
                    const float floor = game.body().position.y;
                    float top = floor;
                    d.tap(SDL_SCANCODE_SPACE);
                    for (int i = 0; i < 90; ++i) d.frames(1), top = std::max(top, game.body().position.y);
check(top - floor > 1.5f, "the bounce brew jumps higher");
                }
                Vec3 shore{};
                float heading = 0, level = 0;
                check(fishing_spot(game.level(), shore, heading), "the main zone has somewhere to fish");
                game.place(shore, heading);
                const Vec3 ahead{-std::sin(heading), 0, -std::cos(heading)}, side{-ahead.z, 0, ahead.x};
                Vec3 water = shore + ahead * 6;
                if (game.level().water_surface(water.x, water.z, shore.y + 10, level)) water.y = level - 0.25f;
                game.summon(Game::SpotKind::Fish, water);
                game.summon(Game::SpotKind::Meteor, water + side * 6 + ahead * 3);
                game.summon(Game::SpotKind::Portal, shore - Vec3{0, kFeet, 0} - side * 2);
                game.summon(Game::SpotKind::Cloud, water + Vec3{0, 14, 0} + ahead * 20);
                game.look(heading * 57.29578f, -28, 9);
                d.frames(900);
                shot("events");
                for (const char* table : {"rain", "alien", "void", "deep", "ocean", "lake", "water_trash"}) {
                    std::mt19937 random(1);
                    Cast cast;
                    cast.table = table, cast.bait = "gildedworm", cast.locked = true;
                    Catch fish;
                    check(roll_catch(saves.game(), cast, random, fish), table);
                }
            }
            // props need ground under them: face inland from the shore
            {
                Vec3 bank{};
                float toward = 0;
                if (fishing_spot(game.level(), bank, toward))
                    game.place(bank, toward + 3.14159265f), game.look((toward + 3.14159265f) * 57.29578f, -20, 7);
            }
            d.frames(60);
            const Variant before = saves.player();
            add_item(saves.player(), data, "prop_picnic");
            add_item(saves.player(), data, "prop_island_tiny");
            const auto& items = saves.player().find("inventory")->items();
            const std::int64_t picnic = items[items.size() - 2].find("ref")->as_int();
            const std::int64_t raft = items.back().find("ref")->as_int();
            game.place_prop(picnic);
            check(game.props_placed() == 1, "a prop is placed");
            d.frames(20);
            shot("props");
            d.tap(SDL_SCANCODE_V), d.frames(60), shot("prop_menu"), d.tap(SDL_SCANCODE_V), d.frames(60);
            d.tap(SDL_SCANCODE_N), d.frames(30), shot("freecam"), d.tap(SDL_SCANCODE_N), d.frames(5);
            game.place_prop(picnic);
            check(game.props_placed() == 0, "placing it again clears it");
            game.place_prop(raft);
            d.frames(20);
            shot("raft");
            d.key(SDL_SCANCODE_W, true);
            d.frames(25);
            d.key(SDL_SCANCODE_W, false);
            d.tap(SDL_SCANCODE_E);
            d.frames(90);
            shot("island");
            check(game.zone() == "island_tiny_zone", "the raft goes to the island");
            game.warp("main_zone", "start");
            game.place_prop(raft);
            saves.player() = before;
            game.warp("tutorial_zone", "start");
            d.frames(30);
        }

        {
            // Quests: catching counts, a finished one can be claimed, ranks and rods are saved
            const Variant before = saves.player();
            std::mt19937 random(1);
            saves.player().set("level", std::int64_t{1});
            saves.player().set("xp", std::int64_t{0});
            std::vector<std::string> done;
            for (int i = 0; i < 5; ++i)
                for (const std::string& t : keep_catch(saves.player(), data, {"fish_lake_salmon", 60, 0, 1, 10}, random))
                    done.push_back(t);
            check(std::find(done.begin(), done.end(), "Catch Lake Fish") != done.end(), "five lake fish finish the quest");
            std::int64_t id = 0;
            for (const auto& [key, q] : saves.player().find("quests")->pairs())
                if (q.find("title")->as_string() == "Catch Lake Fish") id = key.as_int();
            const std::int64_t had = money();
            check(claim_quest(saves.player(), data, id) == "quest claimed!", "the quest is claimed");
            check(money() == had + 25, "the quest pays $25");
            check(claim_quest(saves.player(), data, id).empty(), "it cannot be claimed again");
            add_xp(saves.player(), 100000);
            check(saves.player().find("cosmetics_unlocked")->contains("title_rank_5"), "rank 5 gives its title");
            saves.player() = before;
        }

        // every exported place loads and holds the player up
        for (const auto& [zone, spawn] : {std::pair{"aquarium_zone", "aqua_entrance"},
                                          std::pair{"hub_building_zone", "hub_entrance"},
                                          std::pair{"island_med_zone", "island_med_entrance"},
                                          std::pair{"island_big_zone", "island_big_entrance"}}) {
            game.warp(zone, spawn);
            d.frames(90);
            check(game.body().on_floor, zone);
            shot(zone);
            if (std::string(zone) == "aquarium_zone" && !game.level().tank_points.empty()) {
                const Variant before = saves.player();
                add_item(saves.player(), data, "fish_lake_salmon");
                saves.player().find("inventory")->items().back().set("size", Variant(60.0));
                const Vec3 tank = game.level().tank_points.front();
                game.place({tank.x, tank.y + 1.0f, tank.z + 0.5f}, 0);
                d.frames(30);
                saves.player().set("saved_aqua_fish", saves.player().find("inventory")->items().back());
                game.look(180, 0, 6);
                d.frames(200);
                shot("tank");
                d.tap(SDL_SCANCODE_E);
                d.frames(5);
                check(saves.player().find("saved_aqua_fish")->find("id")->as_string() == "empty", "the tank gives the fish back");
                saves.player() = before;
            }
        }
        game.warp("main_zone", "start");
        d.frames(10);
        if (!game.level().falls.empty()) {
            const Vec3 fall = game.level().falls.front().at;
            game.place(fall + Vec3{-14, 4, 0}, -1.5708f);
            game.look(-90, -12, 6);
            d.frames(5);
            shot("waterfall");
        }
        for (const auto& npc : game.level().npcs) {
            if (npc.shop != "sell" && npc.shop != "sell_alt") continue;
            game.place(npc.at + Vec3{0, 0.5f, 0}, 0);
            d.frames(30);
            d.tap(SDL_SCANCODE_E);
            d.frames(120);
            shot((std::string("depot_") + npc.shop).c_str());
            d.tap(SDL_SCANCODE_ESCAPE);
            d.frames(90);
        }
        {
            std::set<std::string> seen;
            for (const char* zone : {"main_zone", "hub_building_zone"}) {
            game.warp(zone, std::string(zone) == "main_zone" ? "start" : "hub_entrance");
            d.frames(60);
            for (const auto& npc : game.level().npcs) {
                if (std::string(zone) == "main_zone" ? npc.shop != "boat"
                                                    : npc.shop != "general_shop" && npc.shop != "progression_shop")
                    continue;
                if (!seen.insert(npc.shop).second) continue;
                game.place(npc.at + Vec3{0, 0.5f, 0.5f}, 0);
                d.frames(30);
                d.tap(SDL_SCANCODE_E);
                d.frames(120);
                shot((std::string("keeper_") + npc.shop).c_str());
                d.tap(SDL_SCANCODE_ESCAPE);
                d.frames(90);
            }
            }
            check(seen.size() == 3, "the three keepers that move are there");
            game.warp("main_zone", "start");
            d.frames(60);
        }
        check(!game.level().canvases.empty(), "there are canvases to doodle on");
        if (!game.level().canvases.empty()) {
            const Vec3 canvas = game.level().canvases.front().at;
            add_item(saves.player(), data, "chalk_red");
            const std::int64_t stick = saves.player().find("inventory")->items().back().find("ref")->as_int();
            game.place(canvas + Vec3{0, 1.5f, 4}, 0);
            d.frames(30);
            d.tap(SDL_SCANCODE_TAB), d.frames(5), d.tap(SDL_SCANCODE_TAB);
            for (auto& [slot, ref] : saves.player().find("hotbar")->pairs())
                if (slot.as_int() == 4) ref = Variant(stick);
            if (std::none_of(saves.player().find("hotbar")->pairs().begin(), saves.player().find("hotbar")->pairs().end(),
                             [](const auto& pair) { return pair.first.as_int() == 4; }))
                saves.player().find("hotbar")->pairs().emplace_back(4, stick);
            d.tap(SDL_SCANCODE_5);
            d.frames(90);
            game.look(0, -40, 7);
            d.frames(10);
            d.button(true);
            for (int i = 0; i < 60; ++i) game.update(1.0f / 60, 230.0f + float(i) * 3, 200.0f + float(i % 30), false);
            d.button(false);
            d.frames(5);
            shot("chalk");
        }
        check(game.level().falls.size() >= 10 && game.level().roars.size() == 2, "the waterfalls spray and roar");
        d.tap(SDL_SCANCODE_TAB);
        d.frames(30);
        {
            float px = 0, py = 0;
            if (game.backpack().center("tab", 4, saves.player(), data, 1920, 1080, px, py)) {
                SDL_Event e{};
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = px / 3, e.button.y = py / 3;
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
                d.frames(60);
                shot("players");
            }
        }
        d.tap(SDL_SCANCODE_TAB);
        d.frames(30);
        {
            // nobody to write to alone, and no writing to yourself. then one from someone else
            const Variant before = saves.player();
            saves.player().find("inventory")->items().push_back(Variant::dictionary(
                {{"id", std::string("fish_lake_salmon")}, {"size", 60.0}, {"ref", std::int64_t(424242)},
                 {"quality", std::int64_t(0)}}));
            d.tap(SDL_SCANCODE_TAB);
            d.frames(30);
            auto at = [&](float x, float y) {  // virtual units
                SDL_Event e{};
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = x / 3, e.button.y = y / 3;
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
                d.frames(3);
            };
            float px = 0, py = 0;
            if (game.backpack().center("tab", 3, saves.player(), data, 1920, 1080, px, py)) at(px, py);
            const auto mail = [&] { return saves.player().find("inbound_mail"); };
            const std::size_t had = mail() ? mail()->items().size() : 0;
            const std::size_t bag = saves.player().find("inventory")->items().size();
            auto press = [&](const char* kind, int nth = 0) {
                float x = 0, y = 0;
                const bool there = game.letters().center(kind, saves.player(), data, 1920, 1080, x, y, nth);
                check(there, kind);
                if (there) at(x, y);
            };
            press("create");
            check(game.wants_text(), "a letter turns typing on");  // or no key ever arrives
            press("subject");
            SDL_Event typed{};
            typed.type = SDL_EVENT_TEXT_INPUT, typed.text.text = "Hello";
            game.event(typed);
            press("body");
            typed.text.text = "A letter long enough to be read back.";
            game.event(typed);
            press("gifts");
            press("item");
            shot("gifts");
            press("done");
            shot("writing");
            press("send");
            check((mail() ? mail()->items().size() : 0) == had, "no letter to oneself");
            check(saves.player().find("inventory")->items().size() == bag, "and the gift stays in the bag");
            press("cancel");
            const_cast<Letters&>(game.letters()).receive(
                Variant::dictionary({{"header", std::string("Hello")}, {"body", std::string("from a friend")},
                                     {"closing", std::string("From, ")},
                                     {"items", Variant::array({Variant::dictionary(
                                                   {{"id", std::string("fish_lake_salmon")}, {"size", 60.0},
                                                    {"ref", std::int64_t(515151)}, {"quality", std::int64_t(0)}})})}}),
                77, "Friend", saves.player(), data, false);
            d.frames(3);
            shot("inbox");
            press("view", int(had));
            shot("letter");
            press("accept");
            check(mail()->items().size() == had, "accepting clears the letter");
            check(saves.player().find("inventory")->items().size() == bag + 1, "and hands over the gift");
            d.tap(SDL_SCANCODE_TAB);
            d.frames(30);
            saves.player() = before;
        }
        {
            // a new hat is marked until the mouse has been over it
            const Variant before = saves.player();
            const std::string first = saves.player().find("cosmetics_unlocked")->items().front().as_string();
            saves.player().set("new_cosmetics", Variant::array());
            saves.player().find("new_cosmetics")->items().push_back(Variant(first));
            d.tap(SDL_SCANCODE_TAB);
            d.frames(30);
            float px = 0, py = 0;
            if (game.backpack().center("tab", 2, saves.player(), data, 1920, 1080, px, py)) {
                SDL_Event e{};
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.button = SDL_BUTTON_LEFT;
                e.button.x = px / 3, e.button.y = py / 3;
                game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
            }
            d.frames(30);
            shot("outfit");
            d.tap(SDL_SCANCODE_TAB);
            d.frames(30);
            saves.player() = before;
        }
        game.warp("tutorial_zone", "start");
        d.frames(30);

        {
            // every item in the bag: both kinds, every page, then every journal book
            const Variant before = saves.player();
            for (const auto& [id, item] : data.items) add_item(saves.player(), data, id);
            d.tap(SDL_SCANCODE_TAB);
            d.frames(20);
            auto press = [&](const char* kind, int n) {
                float x = 0, y = 0;
                if (!game.backpack().center(kind, n, saves.player(), data, 1920, 1080, x, y)) return false;
                SDL_Event e{};
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = x / 3, e.button.y = y / 3;
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
                game.update(0, x / 3, y / 3, false);
                d.frames(2);
                return true;
            };
            for (const int which : {1, 0}) {
                press("kind", which);
                for (int page = 0; page < 40; ++page) press("page", 1);
            }
            press("kind", 1);
            d.frames(20);
            shot("creatures");
            press("tab", 1);
            for (int book = 0; book < 3; ++book) {
                press("book", book);
                for (int i = 0; i < 40; ++i) game.backpack().scroll(1), d.frames(1);
            }
            d.tap(SDL_SCANCODE_TAB);
            d.frames(20);
            saves.player() = before;
        }

        game.look(0, -25, 4);
        d.tap(SDL_SCANCODE_SPACE);
        d.frames(48);
        shot("landing");
        d.frames(60);
        game.look(0, -35, 9);
        {
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.key = SDLK_RETURN, e.key.scancode = SDL_SCANCODE_RETURN;
            game.event(e);
        }
        for (const char* c = "hello there, this is a chat message that wraps :)"; *c; ++c) {
            SDL_Event e{};
            e.type = SDL_EVENT_TEXT_INPUT;
            const char one[2]{*c, 0};
            e.text.text = one;
            game.event(e);
        }
        {
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.key = SDLK_RETURN, e.key.scancode = SDL_SCANCODE_RETURN;
            game.event(e);
        }
        {
            // the expand arrow, then a shot with the box open
            SDL_Event e{};
            e.button.button = SDL_BUTTON_LEFT;
            e.button.x = (12 + 0.02f * 1896 + 210) / 3, e.button.y = (12 + 0.66f * 1056 - 12) / 3;
            e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
            e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
            for (int n = 0; n < 24; ++n) {
                SDL_Event k{};
                k.type = SDL_EVENT_KEY_DOWN, k.key.key = SDLK_RETURN, k.key.scancode = SDL_SCANCODE_RETURN;
                game.event(k);
                SDL_Event t{};
                t.type = SDL_EVENT_TEXT_INPUT, t.text.text = "line";
                game.event(t), game.event(k);
            }
            d.frames(60), shot("chat_open");
        }
        d.frames(90);
        shot("talking");
        game.place(game.body().position, 0);
        d.frames(5);
        game.look(180, -8, 2.6f);
        for (int i = 0; i < 200; ++i) {
            d.frames(1);
            if (i == 4) shot("face");
        }
        d.frames(400);
        d.tap(SDL_SCANCODE_K), d.frames(5);
        d.tap(SDL_SCANCODE_G), d.frames(5);
        d.tap(SDL_SCANCODE_N), d.frames(5);
        {
            const Vec3 stood = game.body().position;
            d.key(SDL_SCANCODE_W, true), d.frames(60), d.key(SDL_SCANCODE_W, false);
            check(length(game.body().position - stood) < 0.2f, "freecam flies without the player");
        }
        shot("freecam");
        d.tap(SDL_SCANCODE_N), d.frames(5);
        d.frames(400);
        for (const char* tool : {"guitar", "boxing_glove", "fishing_rod_skeleton"}) {
            add_item(saves.player(), data, tool);
            auto& items = saves.player().find("inventory")->items();
            const std::int64_t ref = items.back().find("ref")->as_int();
            saves.player().find("hotbar")->pairs().emplace_back(Variant(2), Variant(ref));
            d.tap(SDL_SCANCODE_3);
            game.look(3.14f, -10, 4);
            d.frames(60);
            shot((std::string("held_") + tool).c_str());
            if (std::string(tool) == "guitar") {
                d.button(true), d.frames(2), d.button(false), d.frames(60);
                for (const SDL_Scancode k : {SDL_SCANCODE_Q, SDL_SCANCODE_W}) d.tap(k);
                d.frames(4);
                shot("guitar_screen");
                SDL_Event e{};
                e.type = SDL_EVENT_KEY_DOWN, e.key.key = SDLK_ESCAPE, e.key.scancode = SDL_SCANCODE_ESCAPE;
                game.event(e);
                d.frames(5);
            }
            // empty hands: an empty slot value, as in the original
            saves.player().find("hotbar")->pairs().back().second = Variant(std::int64_t(0));
            d.tap(SDL_SCANCODE_3);
            d.frames(60);
            saves.player().find("hotbar")->pairs().pop_back();
            saves.player().find("inventory")->items().pop_back();
        }
        {
            add_item(saves.player(), data, "portable_bait");
            auto& items = saves.player().find("inventory")->items();
            items.back().set("count", Variant(3));
            const std::int64_t ref = items.back().find("ref")->as_int();
            const std::size_t had = items.size();
            saves.player().find("hotbar")->pairs().emplace_back(Variant(2), Variant(ref));
            d.tap(SDL_SCANCODE_3);
            game.look(3.14f, -20, 5);
            d.frames(100);
            d.button(true), d.frames(2), d.button(false), d.frames(60);
            shot("bait_station");
            check(items.size() == had && items.back().find("count")->as_int() == 2, "a bait station is used up");
            d.tap(SDL_SCANCODE_TAB);
            d.frames(60);
            {
                float x = 0, y = 0;
                auto click = [&] {
                    SDL_Event e{};
                    e.button.button = SDL_BUTTON_LEFT;
                    e.button.x = x / 3, e.button.y = y / 3;
                    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
                    e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
                };
                if (game.backpack().center("kind", 0, saves.player(), saves.game(), 1920, 1080, x, y)) click();
                d.frames(10);
                check(game.backpack().center("item", 1, saves.player(), saves.game(), 1920, 1080, x, y), "tools are listed");
                game.update(1.0f / 60.0f + 1e-6f, x / 3, y / 3, false);
                shot("tooltip");
            }
            shot("counts");
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN, e.key.key = SDLK_ESCAPE, e.key.scancode = SDL_SCANCODE_ESCAPE;
            d.tap(SDL_SCANCODE_TAB);
            // empty hands: an empty slot value, as in the original
            saves.player().find("hotbar")->pairs().back().second = Variant(std::int64_t(0));
            d.tap(SDL_SCANCODE_3);
            d.frames(60);
            saves.player().find("hotbar")->pairs().pop_back();
            items.pop_back();
        }
        const Sign sign = game.level().signs.at(3);
        game.place(sign.position + Vec3{0, 0.6f, 2.5f}, 0);
        d.frames(30);
        shot("sign");
        d.tap(SDL_SCANCODE_ESCAPE);
        d.frames(2);
        shot("pause");
        check(game.paused(), "escape pauses");
        {
            float x = 0, y = 0;
            check(game.pause_menu().button_center(PauseMenu::Action::Resume, 1920, 1080, x, y), "there is a Resume");
            SDL_Event e{};
            e.button.button = SDL_BUTTON_LEFT;
            e.button.x = x / 3, e.button.y = y / 3;
            e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, game.event(e);
            e.type = SDL_EVENT_MOUSE_BUTTON_UP, game.event(e);
        }
        check(!game.paused(), "Resume resumes");
        game.place(door, 0);
        d.tap(SDL_SCANCODE_E);
        d.frames(90);
        check(money() < 26 || game.zone() == "main_zone", "with $26 the tutorial can be left");
        d.frames(60);
        check(game.zone() != "main_zone" || game.body().on_floor, "arriving on solid ground");
        // a second player over the loopback: each sees the other
        {
            Session host, guest;
            Game online(renderer, audio, game_dir, base + "shaders/", options, saves, host);
            game.leave();
            online.resize(1.0f / 3, 640, 360, false, {640, 360});
            LobbyConfig config;
            config.type = LobbyType::Public;
            check(host.host(config, "Host", Variant::dictionary()), "hosting");
            online.enter("Host", {640, 360});
            guest.set_zones(game_dir + ".chicago_export/zones");
            guest.join("127.0.0.1:" + std::to_string(host.port()), "", "Guest",
                       Variant::dictionary({{"primary_color", "pcolor_blue"}}));
            bool joined = false, seen = false;
            const Vec3 beside = online.body().position + Vec3{1.2f, 0, -0.5f};
            for (int i = 0; i < 300 && !seen; ++i) {
                SDL_Delay(5);
                for (const NetEvent& e : host.update(1.0f / 60)) online.net(e);
                for (const NetEvent& e : guest.update(1.0f / 60)) {
                    if (e.type == NetEvent::Joined) joined = true;
                    if (e.type == NetEvent::State) seen = true;
                }
                online.update(1.0f / 60, -1, -1, false);
                if (joined)
                    guest.send_state(Variant::dictionary({{"p", Variant::vector3(beside.x, beside.y, beside.z)},
                                                          {"y", 3.14}, {"z", online.zone()}, {"r", true}}));
            }
            check(joined, "the guest gets in");
            check(seen, "the guest receives the host's position");
            for (int i = 0; i < 30; ++i) {
                SDL_Delay(5);
                for (const NetEvent& e : host.update(1.0f / 60)) online.net(e);
                online.update(1.0f / 60, -1, -1, false);
            }
            if (SDL_getenv("CHICAGO_SHOTS")) {
                std::vector<Quad> quads;
                online.draw(quads);
                const std::string file = std::string(SDL_getenv("CHICAGO_SHOTS")) + "/online.png";
                renderer.draw({0, 0, 0, 1}, quads, file.c_str());
            }
            guest.leave();
            online.leave();
        }
        const auto slot = saves.quick_open(0);
        check(slot && slot->find("money")->as_int() == money(), "the save holds the money");
        check(slot && slot->find("saved_tags")->contains("first_join"), "the tutorial runs once");
    }
    std::filesystem::remove_all(folder);
    SDL_Quit();
    if (!failures) std::printf("game ok\n");
    return failures != 0;
}
