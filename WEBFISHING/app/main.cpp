#include <optional>
#include <random>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdio>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#ifndef __ANDROID__
#include <execinfo.h>
#endif
#endif
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/install.hpp"
#include "app/loading.hpp"
#include "app/transition.hpp"
#include "audio/audio.hpp"
#include "game/game.hpp"
#include "game/pad.hpp"
#include "app/keys.hpp"
#include "menus/lobby_menu.hpp"
#include "menus/menu.hpp"
#include "core/packs.hpp"
#include "menus/options_menu.hpp"
#include "platform/discord.hpp"
#include "render/renderer.hpp"
#include "menus/save_menu.hpp"
#include "save/saves.hpp"
#include "app/splash.hpp"
#include "render/world.hpp"

namespace {

using namespace chicago;

constexpr Color kNavy{0.0627451f, 0.109804f, 0.192157f, 1.0f};
constexpr float kVolumeDb = -8.0f;  // guitar_out in global_audio.tscn

// TextureRect, "keep aspect centered"
Quad card_quad(TextureId texture, VkExtent2D screen, float alpha, float larger) {
    const float scale = larger * std::min(screen.width / 960.0f, screen.height / 540.0f);
    const float w = 960.0f * scale, h = 540.0f * scale;
    return {texture, (screen.width - w) / 2, (screen.height - h) / 2, w, h, {1, 1, 1, alpha}};
}

// the TextureProgress node, in the orignal's 1920x1080 "2d, expand" stretch
Quad progress_bar(TextureId texture, VkExtent2D screen, float progress, float larger) {
    const float scale = larger * std::min(screen.width / 1920.0f, screen.height / 1080.0f);
    const float x = 0.996875f * (screen.width / scale) - 200.0f;
    const float y = 0.994444f * (screen.height / scale) - 100.0f;
    return {texture, x * scale, y * scale, 200.0f * progress * scale, 100.0f * scale, {}, progress};
}

// put away, a phone stops the game's thread and may end the app without a word
struct Away { Game& play; Saves& saves; Audio& audio; };

bool SDLCALL put_away(void* with, SDL_Event* event) {
    Away& away = *static_cast<Away*>(with);
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
        if (away.play.active()) away.saves.quick_save();
        away.audio.suspend(true);
        SDL_Log("put away: saved, sound stopped");
    } else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        away.audio.suspend(false);
    }
    return true;
}

struct SdlSession {
    SdlSession() {
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");  // fingers are read here
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  // back is escape
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        // no controllers is no reason not to start
        if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) SDL_Log("controllers: %s", SDL_GetError());
    }
    ~SdlSession() { SDL_Quit(); }
};

// the window and what draws into it
struct Screen {
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window{nullptr, &SDL_DestroyWindow};
    std::unique_ptr<Renderer> renderer;
};

Screen open_screen(int argc, char** argv, Resolution size, const std::string& shaders) {
    bool opengl = SDL_getenv("CHICAGO_OPENGL") != nullptr, software = false;
    for (int i = 1; i < argc; ++i) {
        opengl = opengl || std::strcmp(argv[i], "--opengl") == 0;
        software = software || std::strcmp(argv[i], "--software") == 0;
    }
    Screen screen;
    std::string failures;
    auto attempt = [&](bool gl, bool cpu) {
        screen.renderer.reset();
        screen.window.reset();
        try {
            Uint64 flags = Renderer::window_flags(gl);
#ifdef __ANDROID__
            flags |= SDL_WINDOW_FULLSCREEN;  // no bars over the game
#endif
            screen.window.reset(SDL_CreateWindow("WEBFISHING", size.w, size.h, flags));
            if (!screen.window) throw std::runtime_error(std::string(gl ? "OpenGL: " : "Vulkan: ") + SDL_GetError());
            screen.renderer = std::make_unique<Renderer>(screen.window.get(), shaders, cpu);
            return true;
        } catch (const std::exception& error) {
            SDL_Log("%s", error.what());
            failures += std::string(error.what()) + "\n";
            return false;
        }
    };
    if (!software && !opengl && attempt(false, false)) return screen;
    if (!software && attempt(true, false)) return screen;
#ifdef _WIN32
    const std::string driver = std::string(SDL_GetBasePath()) + "software\\lvp_icd.x86_64.json";
    if (std::filesystem::exists(driver)) {
        SDL_setenv_unsafe("VK_DRIVER_FILES", driver.c_str(), 1);
        SDL_setenv_unsafe("VK_ICD_FILENAMES", driver.c_str(), 1);  // what older loaders read
    }
#endif
    if (!opengl && attempt(false, true)) return screen;
    throw std::runtime_error(failures);
}

// the window half of options_menu.gd's _update_options
void apply_window(SDL_Window* window, const Options& options) {
#ifdef __ANDROID__
    return (void)window, (void)options;  // always the whole screen
#endif
    const Resolution size = kResolutions[options.choice[kResolution]];
    const int mode = options.choice[kFullscreen];  // windowed, borderless, fullscreen
    const bool was_borderless = SDL_GetWindowFlags(window) & SDL_WINDOW_BORDERLESS;
    SDL_SetWindowFullscreen(window, mode == 2);
    SDL_SetWindowBordered(window, mode != 1);
    if (mode == 0) {
        SDL_SetWindowSize(window, size.w, size.h);
        if (was_borderless) SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    } else if (mode == 1) {
        // the original maximises the borderless window
        SDL_Rect screen{};
        if (SDL_GetDisplayBounds(SDL_GetDisplayForWindow(window), &screen)) {
            SDL_SetWindowPosition(window, screen.x, screen.y);
            SDL_SetWindowSize(window, screen.w, screen.h);
        }
    }
    SDL_SetWindowResizable(window, options.choice[kResizable] == 1);
}

// where the original game keeps its saves: natively, or under Steam's Proton
std::vector<std::filesystem::path> original_save_folders() {
    const std::string saves = "Godot/app_userdata/webfishing_2_newver";
    std::vector<std::filesystem::path> out;
#ifdef _WIN32
    if (const char* data = SDL_getenv("APPDATA")) out.push_back(std::filesystem::path(data) / saves);
#else
    if (const char* home = SDL_getenv("HOME")) {
        const std::filesystem::path base = home;
        const char* proton = "steamapps/compatdata/3146520/pfx/drive_c/users/steamuser/AppData/Roaming";
        out.push_back(base / ".local/share/Steam" / proton / saves);
        out.push_back(base / ".steam/steam" / proton / saves);
        out.push_back(base / ".var/app/com.valvesoftware.Steam/.local/share/Steam" / proton / saves);
        out.push_back(base / ".local/share/godot/app_userdata/webfishing_2_newver");
    }
#endif
    return out;
}

// the soud half
void apply_volumes(Audio& audio, const Options& options) {
    auto linear = [&](Slider s) { return options.slider[s] / 100.0f; };
    audio.set_bus(Audio::kMaster, linear(kMainVolume));
    audio.set_bus(Audio::kSfx, linear(kSfxVolume));
    audio.set_bus(Audio::kFadeBypass, linear(kSfxVolume));
    audio.set_bus(Audio::kMusic, linear(kMusicVolume));
    audio.set_bus(Audio::kGuitar, linear(kInstrumentVolume));
}

// the name other players see
std::string load_name(const std::filesystem::path& folder) {
    std::string name;
    std::ifstream in(folder / "name.txt");
    std::getline(in, name);
    return name.empty() || name.size() > 32 ? "Player" : name;
}

// --capture <seconds> <file.png> [mouse_x mouse_y] [--ui <state>]: step to that time
int run(int argc, char** argv) {
    const char* capture_path = nullptr;
    std::string capture_ui;
    float capture_time = 0.0f;
    float capture_x = -1, capture_y = -1;
    if (argc >= 4 && std::strcmp(argv[1], "--capture") == 0) {
        capture_time = std::strtof(argv[2], nullptr);
        capture_path = argv[3];
        int next = 4;
        if (argc >= next + 2 && std::strcmp(argv[next], "--ui") != 0) {
            capture_x = std::strtof(argv[next], nullptr);
            capture_y = std::strtof(argv[next + 1], nullptr);
            next += 2;
        }
        if (argc >= next + 2 && std::strcmp(argv[next], "--ui") == 0) capture_ui = argv[next + 1];
    }

    SdlSession sdl;
    // a packaged copy carries its own game files beside the program (tools/package.sh)
    const std::string installed = install_folder();
    const std::string beside = installed + "content/";
    const std::string game = std::filesystem::is_directory(beside) ? beside : std::string(CHICAGO_GAME_DIR "/");
    // texturepacks/ and mods/ beside the program, folders or .zip files
    #ifdef __ANDROID__  // where a file manager or a cable can put them
    const std::filesystem::path here = SDL_GetAndroidExternalStoragePath();
#else
    const std::filesystem::path here = installed;
#endif
    std::vector<std::filesystem::path> mods, covers;
    if (!capture_path) {
        std::error_code ignored;
        std::filesystem::create_directories(here / "texturepacks", ignored);
        std::filesystem::create_directories(here / "mods", ignored);
        std::vector<std::string> problems;
        covers = packs::open(here / "texturepacks", &problems);
        mods = packs::open(here / "mods", &problems);
        for (const std::string& problem : problems) SDL_Log("%s", problem.c_str());
        std::vector<std::filesystem::path> all = covers;
        all.insert(all.end(), mods.begin(), mods.end());
        packs::overlay(game, all);
    }
    const GameData game_data = load_game_data(game);
    std::filesystem::path save_folder;
    if (!capture_path) {
        std::unique_ptr<char, decltype(&SDL_free)> pref(SDL_GetPrefPath("Chicago", "WEBFISHING"), &SDL_free);
        if (!pref) throw std::runtime_error(std::string("no folder for saves: ") + SDL_GetError());
        save_folder = pref.get();
    }
    // captures neither read nor write saves
    Saves saves(save_folder, game_data, capture_path != nullptr);
    Options options;
    if (!capture_path) {
        const auto originals = original_save_folders();
        if (const auto from = saves.import_from(originals); !from.empty())
            SDL_Log("copied the original game's saves from %s", from.string().c_str());
        saves.start(options);
    }
    std::string player_name = load_name(save_folder);
    // to capture with other settings, name a general save
    if (const char* file = SDL_getenv("CHICAGO_GENERAL_SAVE"); capture_path && file)
        if (const auto general = read_var_file(file))
            if (const Variant* stored = general->find("player_options")) options = options_from(*stored);
    if (capture_ui == "altfont") options.choice[kAltFont] = 1;
    const Resolution size = kResolutions[options.choice[kResolution]];
    const std::string& base = installed;
    Screen screen = open_screen(argc, argv, size, base + "shaders/");
    const auto& window = screen.window;
    if (!capture_path) apply_window(window.get(), options);

    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> icon(
        SDL_LoadPNG((game + "icon.png").c_str()), &SDL_DestroySurface);
    if (!icon || !SDL_SetWindowIcon(window.get(), icon.get())) SDL_Log("icon: %s", SDL_GetError());
    const std::string ui = game + "Assets/Textures/UI/";
    Renderer& renderer = *screen.renderer;
#ifdef __ANDROID__
    renderer.set_lean();
#else
    if (SDL_getenv("CHICAGO_LEAN")) renderer.set_lean();
#endif
    const TextureId lame = renderer.load_png(ui + "splash1.png");
    // Chicago's two cards: in content/ in a packaged copy, beside a build
    const std::string& cards = std::filesystem::exists(game + "splash_chicago.png") ? game : base;
    const TextureId made_with = renderer.load_png(cards + "splash_chicago.png");
    const TextureId fmod_credit = renderer.load_png(cards + "splash_fmod.png");
    const TextureId fish = renderer.load_png(ui + "splash_progress.png");
    Audio audio;
    const int guitar = audio.load(game + "Sounds/guitar_out.ogg");
    // loading_menu.gd: the lobby's answer to someone asking in
    const int let_in = audio.load(game + "Sounds/request_jingle_allowed.ogg");
    const int turned_away = audio.load(game + "Sounds/request_jingle_denied.ogg");
    audio.set_music(game + "Sounds/Music/webfishing_music1_draft2b_title_loop.ogg");

    int pixels_w = 0, pixels_h = 0;
    SDL_GetWindowSizeInPixels(window.get(), &pixels_w, &pixels_h);
    // "Pixelization": the world is drawn smaller and stretched over the window
    auto world_size = [&] {
        const float amount = options.pixel_amount();
        return VkExtent2D{std::uint32_t(std::ceil(pixels_w / amount)), std::uint32_t(std::ceil(pixels_h / amount))};
    };
    const std::string pack = game + ".chicago_export/";
    // once in a while the title scren is found at evening, or at night
    auto title_hour = [&](const WorldData& data) {
        const unsigned roll = std::random_device{}() % 100;
        if (roll < 16)
            renderer.set_weather(0, Game::hour_at(roll < 8 ? 12200.0f : 18000.0f, false), data.fog_begin, data.fog_end);
    };
    TextureId world = 0;
    {
        const WorldData data = load_world(pack + "world.bin");  // freed once it is on the GPU
        world = renderer.load_world(data, base + "shaders/", world_size());
        title_hour(data);
    }
    Menu menu(renderer, audio, game, world);
    Session session;
    // before any joining: the version a lobby is shown covers the maps
    session.set_zones(game + ".chicago_export/zones");
    session.set_keys(std::filesystem::path(save_folder) / "server-keys.txt");  // where we are an admin
    LobbyMenu lobby(renderer, audio, game, session, player_name);
    Game play(renderer, audio, game, base + "shaders/", options, saves, session);
    Discord discord("1586836580587409461");
    play.load_mods(mods);
    auto apply_settings = [&] {
        apply_volumes(audio, options);
        renderer.set_vsync(options.choice[kVsync] == 1);
        renderer.set_water_low(options.choice[kWater] == 0);
    };
    apply_settings();
    OptionsMenu settings(renderer, audio, game, options, [&] {
        apply_window(window.get(), options);
        apply_settings();
        saves.save_general(options);
    });
    SaveMenu save_menu(renderer, audio, game, saves);
    const auto save_name = [&] { std::ofstream(save_folder / "name.txt") << player_name << '\n'; };
    settings.set_name(&player_name, save_name);
    lobby.set_named(save_name);
    // a phone is held at arm's length and poked with a thumb
#ifdef __ANDROID__
    float ui_zoom = 1.2f;
#else
    float ui_zoom = 1;
#endif
    if (const char* asked = SDL_getenv("CHICAGO_UI_ZOOM")) ui_zoom = std::clamp(std::strtof(asked, nullptr), 0.5f, 3.0f);
    if (ui_zoom > 1) menu.for_thumbs(), settings.for_thumbs();
    // what the windows' screen hangs over the real one by, each side
    float over_x = 0, over_y = 0;
    const auto in_x = [&](float x) { return x < 0 ? x : x + over_x; };
    const auto in_y = [&](float y) { return y < 0 ? y : y + over_y; };
    const auto window_draw = [&](auto& shown, std::vector<Quad>& quads) {
        const std::size_t from = quads.size();
        shown.draw(quads);
        for (std::size_t i = from; i < quads.size(); ++i) {
            quads[i].x -= over_x, quads[i].y -= over_y;
            if (quads[i].clip_w > 0) quads[i].clip_x -= over_x, quads[i].clip_y -= over_y;
        }
    };
    // rebuilt whenever the window, the pixelisation or the font changes
    auto layout = [&] {
        const float scale = std::min(pixels_w / 1920.0f, pixels_h / 1080.0f);
        const float big = scale * ui_zoom, wide = pixels_w * ui_zoom, tall = pixels_h * ui_zoom;
        over_x = (wide - pixels_w) / 2, over_y = (tall - pixels_h) / 2;
        menu.resize(scale, float(pixels_w), float(pixels_h), options.choice[kAltFont] == 1);
        settings.resize(big, wide, tall);
        save_menu.resize(big, wide, tall, options.choice[kAltFont] == 1);
        lobby.resize(big, wide, tall, options.choice[kAltFont] == 1);
        play.resize(scale, float(pixels_w), float(pixels_h), options.choice[kAltFont] == 1, world_size());
        if (!play.active()) renderer.resize_world(world_size());
    };
    // the title's world makes way for the game's, and comes back afterwards
    auto enter_game = [&] {
        lobby.close();
        menu.set_world(0);
        audio.stop_music();
        play.enter(player_name, world_size());
    };
    auto leave_game = [&](const std::string& why) {
        play.leave();
        session.leave();
        const WorldData data = load_world(pack + "world.bin");
        menu.set_world(renderer.load_world(data, base + "shaders/", world_size()));
        title_hour(data);
        menu.restart_music();
        if (!why.empty()) lobby.message(why);
    };
    // between the title screen and the game
    Transition scenes(audio, game);
    Loading loading(renderer, game);
    std::vector<NetEvent> waiting;  // what arrived while the world was loading
    bool arrived = false;           // the world can be entered
    // loading_menu.gd: who we are asking, how often we have had to
    std::optional<std::pair<std::string, std::string>> joining;  // target, code
    int attempts = 0;
    float asked_at = -1, created_at = -1;
    bool to_load = false;  // the scren is still fading in
    auto load_into = [&](const std::string& what) {
        to_load = true;
        asked_at = created_at = -1;
        scenes.start([&, what] { if (to_load) loading.show(what); }, 0.3f, true, false);
    };
    auto give_up = [&](const std::string& why) {
        loading.hide();
        waiting.clear();
        arrived = to_load = false;
        joining.reset();
        if (!why.empty()) lobby.message(why);
    };
    auto cosmetics = [&] {
        // joining comes before the game loads a slot
        if (saves.current_slot() == -1) saves.load_slot(0);
        const Variant* equipped = saves.player().find("cosmetics_equipped");
        return equipped ? *equipped : Variant::dictionary();
    };
    auto ask_in = [&] {
        const auto& [target, code] = *joining;
        if (target.empty()) session.join_code(code, player_name, cosmetics());
        else session.join(target, code, player_name, cosmetics());
    };
    layout();
    // game_worldenv.gd eases the fog towards the view distance
    float fog_begin = 125, fog_end = 500;
    if (capture_ui.starts_with("saves")) {
        const std::array<SlotCard, kSlots> cards{
            {{true, true, 1290, game_data.cosmetics.at("pcolor_white").main_color},
             {true, false, 0, {0.8f, 0.3f, 0.3f, 1}}}};
        save_menu.show_cards(cards, capture_ui == "saves_clear" ? 1 : -1, 3);
    } else if (capture_ui == "create") {
        lobby.open_create();
    } else if (capture_ui == "tags") {
        lobby.open_tags();
    } else if (capture_ui == "join") {
        lobby.open_join();
    } else if (capture_ui.starts_with("game")) {
        // read-only saves hold nothing: start a fresh slot in memory
        saves.load_slot(0);
        enter_game();
        float yaw = 0;
        std::string zone = capture_ui.size() > 5 ? capture_ui.substr(5) : "";
        if (const auto colon = zone.find(':'); colon != std::string::npos) {
            yaw = std::strtof(zone.c_str() + colon + 1, nullptr);
            zone.resize(colon);
        }
        if (!zone.empty()) play.warp(zone, "start");
        play.look(yaw, -12, 5);
    } else if (!capture_ui.empty()) {
        settings.show(capture_ui == "altfont" ? "main" : capture_ui);
    } else if (!capture_path && saves.last_slot() == -1) {
        save_menu.open();  // no profile chosen yet
    }

    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> cursor_image(
        SDL_LoadPNG((ui + "cursor.png").c_str()), &SDL_DestroySurface);
    std::unique_ptr<SDL_Cursor, decltype(&SDL_DestroyCursor)> cursor(
        cursor_image ? SDL_CreateColorCursor(cursor_image.get(), 0, 0) : nullptr, &SDL_DestroyCursor);
    if (cursor) SDL_SetCursor(cursor.get());
    else SDL_Log("cursor: %s", SDL_GetError());

    if (capture_path) menu.freeze();

    Splash splash;
    bool revealing = false, running = true;
    float menu_time = 0.0f;
    Uint64 previous = SDL_GetTicksNS();
    std::vector<Quad> quads;

    float closing = -1;  // seconds until quit-to-desktop closes the window
    // a finger that the game's touch controls dont want is the mouse: the first such
    struct {
        bool used = false, down = false;
        SDL_FingerID finger = 0;
        float x = -1, y = -1, dragged = 0;
    } pointer;
    const bool try_touch = SDL_getenv("CHICAGO_TOUCH") != nullptr;  // the mouse as one finger
#ifdef __ANDROID__
    play.use_touch();
#else
    if (try_touch) play.use_touch();
#endif
    Away away{play, saves, audio};
#ifdef __ANDROID__
    // SDL keeps a game's scren lit for as long as it is open
    Uint64 touched = SDL_GetTicks();
    bool awake = true;
#endif
    SDL_AddEventWatch(put_away, &away);
    Gamepad pad(play, options);
    // a controllers pointer is drawn here: the systems own cant be moved by it everywhere
    const TextureId pad_cursor = cursor_image ? renderer.load_png(ui + "cursor.png") : Renderer::kWhite;
    bool cursor_hidden = false, pad_pointing = false;
    while (running) {
        const Uint64 frame_start = SDL_GetTicksNS();
        for (SDL_Event event; SDL_PollEvent(&event);) {
            if (event.type == SDL_EVENT_QUIT) running = false;
#ifdef __ANDROID__
            if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_MOTION ||
                event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_DID_ENTER_FOREGROUND ||
                event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || pad.clicking())
                touched = SDL_GetTicks();
#endif
            pad.event(event);
            int wide = 0, tall = 0, pw = 0, ph = 0;
            SDL_GetWindowSize(window.get(), &wide, &tall);
            SDL_GetWindowSizeInPixels(window.get(), &pw, &ph);
            if (try_touch) {
                const bool press = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN, lift = event.type == SDL_EVENT_MOUSE_BUTTON_UP;
                if (((press || lift) && event.button.button == SDL_BUTTON_LEFT) ||
                    (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_LMASK))) {
                    const float x = press || lift ? event.button.x : event.motion.x;
                    const float y = press || lift ? event.button.y : event.motion.y;
                    SDL_Event finger{};
                    finger.type = press ? SDL_EVENT_FINGER_DOWN : lift ? SDL_EVENT_FINGER_UP : SDL_EVENT_FINGER_MOTION;
                    finger.tfinger.fingerID = 1;
                    finger.tfinger.x = x / float(std::max(wide, 1)), finger.tfinger.y = y / float(std::max(tall, 1));
                    event = finger;
                }
            }
            // the phone's back buton
            if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) && event.key.key == SDLK_AC_BACK)
                event.key.key = SDLK_ESCAPE, event.key.scancode = SDL_SCANCODE_ESCAPE;
            if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_MOTION ||
                event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) {
                if (event.type == SDL_EVENT_FINGER_CANCELED) event.type = SDL_EVENT_FINGER_UP;
#ifdef __ANDROID__
                // SDL measures a finger against the pic
                if (const char* by = SDL_getenv_unsafe("CHICAGO_TOUCH_SCALE"))
                    event.tfinger.x *= std::strtof(by, nullptr), event.tfinger.y *= std::strtof(by, nullptr);
#endif
                const SDL_TouchFingerEvent finger = event.tfinger;
                const bool mine = pointer.down && finger.fingerID == pointer.finger;
                if (play.active() && !mine && !settings.is_open() && !loading.shown() && !scenes.busy() &&
                    play.touch(event))
                    continue;
                const bool press = finger.type == SDL_EVENT_FINGER_DOWN;
                if (press ? pointer.down : !mine) continue;
                const float x = finger.x * float(pw), y = finger.y * float(ph);
                if (press) pointer.dragged = 0;
                else pointer.dragged += y - pointer.y;
                pointer.used = true, pointer.finger = finger.fingerID, pointer.x = x, pointer.y = y;
                pointer.down = finger.type != SDL_EVENT_FINGER_UP;
                set_finger_pointer(pointer.down);
                if (const float notch = float(ph) / 14; std::abs(pointer.dragged) > notch) {
                    SDL_Event wheel{};
                    wheel.type = SDL_EVENT_MOUSE_WHEEL;
                    wheel.wheel.y = pointer.dragged > 0 ? 1.0f : -1.0f;
                    wheel.wheel.mouse_x = x, wheel.wheel.mouse_y = y;
                    pointer.dragged = 0;
                    SDL_PushEvent(&wheel);
                }
                event = SDL_Event{};
                if (finger.type == SDL_EVENT_FINGER_MOTION) {
                    event.type = SDL_EVENT_MOUSE_MOTION;
                    event.motion.state = SDL_BUTTON_LMASK;
                    event.motion.x = x, event.motion.y = y;
                } else {
                    event.type = press ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                    event.button.button = SDL_BUTTON_LEFT;
                    event.button.x = x, event.button.y = y;
                }
            }
            if (loading.shown() || scenes.busy()) {
                if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT &&
                    !scenes.busy() && !session.hosting() && loading.cancel_at(event.button.x, event.button.y)) {
                    // _exit_game: the music stops, and the title comes back with it from the top
                    session.leave();
                    waiting.clear();
                    arrived = false;
                    audio.stop_music();
                    scenes.start([&] { give_up(""), menu.restart_music(); });
                }
                continue;
            }
            // "primary_action" is the left mouse button only
            const bool left_down =
                event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT;
            const bool left_up = event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT &&
                                 splash.phase() >= Splash::Phase::Reveal;
            if (splash.phase() < Splash::Phase::Reveal) {
                if (left_down) splash.skip();
                continue;
            }
            if (settings.is_open()) {
                if (left_down) settings.press(in_x(event.button.x), in_y(event.button.y));
                if (left_up) settings.release(in_x(event.button.x), in_y(event.button.y));
                if (event.type == SDL_EVENT_TEXT_INPUT) settings.text_input(event.text.text);
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.which == Gamepad::kId &&
                    event.key.key == SDLK_ESCAPE)
                    settings.back();
            } else if (play.active()) {
                play.event(event);
            } else if (lobby.is_open()) {
                if (left_down) lobby.press(in_x(event.button.x), in_y(event.button.y));
                if (left_up) lobby.release(in_x(event.button.x), in_y(event.button.y));
                if (event.type == SDL_EVENT_TEXT_INPUT) lobby.text_input(event.text.text);
                if (event.type == SDL_EVENT_KEY_DOWN) {
                    // looked at only for a paste: a phone tells the player each time
                    const bool ctrl = (event.key.mod & SDL_KMOD_CTRL) != 0;
                    std::unique_ptr<char, decltype(&SDL_free)> clipboard(ctrl ? SDL_GetClipboardText() : nullptr,
                                                                         &SDL_free);
                    lobby.key(int(event.key.key), ctrl, clipboard ? clipboard.get() : "");
                }
            } else if (save_menu.is_open()) {
                if (left_down) save_menu.press(in_x(event.button.x), in_y(event.button.y));
                if (left_up) save_menu.release(in_x(event.button.x), in_y(event.button.y));
            } else {
                if (left_down) menu.press(event.button.x, event.button.y);
                if (left_up) {
                    menu.release(event.button.x, event.button.y);
                    if (menu.take_settings_request()) settings.open();
                    if (menu.take_save_request()) save_menu.open();
                    if (menu.take_create_request()) lobby.open_create();
                    if (menu.take_join_request()) lobby.open_join();
                }
            }
            if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                const bool flipped = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED;
                const float steps = flipped ? -event.wheel.y : event.wheel.y;
                if (settings.is_open()) settings.wheel(in_x(event.wheel.mouse_x), in_y(event.wheel.mouse_y), steps);
                else if (lobby.is_open() && !play.active()) lobby.wheel(steps);
            }
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.which == Gamepad::kId) {
                // not a key to bind or type with
            } else if (event.type == SDL_EVENT_KEY_DOWN && settings.wants_text()) {
                settings.edit_key(int(event.key.key));
            } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && settings.is_open()) {
                // the unshifted symbol of the key, as Godot names it
                const int code = godot_scancode(SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false));
                if (code) settings.key(code);
            }
        }

        const Uint64 now = SDL_GetTicksNS();
        const float elapsed = (now - previous) / 1e9f;
        const float dt = std::min(elapsed, 0.1f);  // no jumps after a stall
        // the world and the network keep real time even at a few frames a second
        const float world_dt = std::min(elapsed, 1.0f);
        previous = now;
        if (capture_path) {
            while (splash.total() < capture_time && splash.phase() != Splash::Phase::Done)
                splash.update(1.0f / 60.0f);
        } else {
            splash.update(dt);
        }

        if (!revealing && splash.phase() == Splash::Phase::Reveal) {
            audio.play(guitar, kVolumeDb);
            revealing = true;
        }
        audio.update();

        // lobby windows: host, join, and what the network has to say
        if (const auto config = lobby.take_host()) {
            if (session.host(*config, player_name, cosmetics())) {
                arrived = true;
                load_into("creating world");
            } else {
                lobby.message("Could not open a port for the lobby.");
            }
        }
        if (const auto request = lobby.take_join()) {
            std::ofstream(save_folder / "name.txt") << player_name << '\n';
            joining.emplace(request->target, request->code);
            attempts = 0;
            ask_in();
            lobby.close();
            load_into("connecting to world");
        }
        if (lobby.take_cancel() && !session.connected()) session.leave();
        // captures are nobodys business
        discord.update(world_dt, !capture_path && options.choice[kDiscord] == 1, play.status());
        for (const NetEvent& event : session.update(world_dt)) {
            if (event.type == NetEvent::Joined) {
                arrived = true;
                if (!joining) audio.play(let_in, -4, Audio::kSfx);  // else as the screen says so
            } else if (event.type == NetEvent::Failed && event.id == 1 && joining) {
                ++attempts;  // nobody picked up: again, until CANCEL
                asked_at = -1;
                ask_in();
            } else if (event.type == NetEvent::Failed) {
                audio.play(turned_away, -4, Audio::kSfx);
                give_up(event.text);
            } else if (event.type == NetEvent::Disconnected) {
                give_up("");
                if (play.active()) scenes.start([&] { leave_game("Lost connection to Host."); });
                else lobby.message("Lost connection to Host.");
            } else if (play.active()) {
                play.net(event);
            } else {
                waiting.push_back(event);
            }
        }
        // two seconds on the loading screen, then into the world
        if (loading.shown() && created_at < 0) {
            const float t = loading.time();
            if (joining && asked_at < 0 && t >= 1 && (session.reached() || arrived)) asked_at = t;
            if (arrived && (!joining || (asked_at >= 0 && t - asked_at >= 1))) {
                created_at = t;
                loading.label("creating world");
                if (joining) audio.play(let_in, -4, Audio::kSfx);  // the host's yes
            } else if (joining && asked_at >= 0) {
                loading.label("asking to join lobby");
            } else if (joining) {
                loading.label(attempts > 0 ? "connecting to world (attempt " + std::to_string(attempts + 1) + ")"
                                           : "connecting to world");
            }
        }
        if (loading.shown() && arrived && created_at >= 0 && loading.time() - created_at > 2 && !scenes.busy())
            scenes.start(
                [&] {
                    loading.hide();
                    arrived = false;
                    enter_game();
                    for (const NetEvent& event : waiting) play.net(event);
                    waiting.clear();
                },
                0.3f, false, true);
        if (play.take_settings_request()) settings.open();
        if (play.take_quit_request()) scenes.start([&] { leave_game(""); });
        if (play.take_saved()) save_menu.saved();
        // _close_game: save, show that it happened, and go half a second later
        if (play.take_close_request() && closing < 0) {
            saves.quick_save();
            save_menu.saved();
            closing = 0.5f;
        }
        if (closing >= 0 && (closing -= dt) <= 0) running = false;
        scenes.update(dt);
        loading.update(dt);

        int now_w = 0, now_h = 0;
        SDL_GetWindowSizeInPixels(window.get(), &now_w, &now_h);
        if (now_w > 0 && now_h > 0) {
            pixels_w = now_w;
            pixels_h = now_h;
        }
        layout();
        const float ease = capture_path ? 1.0f : 1 - std::pow(0.99f, dt * 60);
        fog_begin += (options.fog_begin() - fog_begin) * ease;
        fog_end += (options.fog_end() - fog_end) * ease;
        if (!play.active()) renderer.set_world_fog(fog_begin, fog_end);
        // widgets that look for a held mouse themselves must see the controllers
        if (pad.active()) set_finger_pointer(pad.clicking()), pad_pointing = true;
        else if (std::exchange(pad_pointing, false)) release_finger_pointer(pointer.used && pointer.down, pointer.used);
        {
            int across = 0, down = 0;
            SDL_GetWindowSize(window.get(), &across, &down);
            pad.update(dt, float(across), float(down));
        }
        if (pad.active() != cursor_hidden) {
            cursor_hidden = pad.active();
            cursor_hidden ? SDL_HideCursor() : SDL_ShowCursor();
        }
        const bool capture_mouse = play.wants_mouse_capture() && !capture_path;
        if (capture_mouse != SDL_GetWindowRelativeMouseMode(window.get()))
            SDL_SetWindowRelativeMouseMode(window.get(), capture_mouse);
        const bool typing = settings.wants_text() || play.wants_text() || (!play.active() && lobby.wants_text());
        if (typing != SDL_TextInputActive(window.get())) {
            if (typing) SDL_StartTextInput(window.get());
            else SDL_StopTextInput(window.get());
        }

        const VkExtent2D screen{std::uint32_t(pixels_w), std::uint32_t(pixels_h)};
        quads.clear();
        if (splash.phase() >= Splash::Phase::Reveal) {
            float x = -1, y = -1;
            SDL_MouseButtonFlags buttons = SDL_GetMouseState(&x, &y);
            if (SDL_GetMouseFocus() != window.get()) x = y = -1;
            if (pointer.used) {
                x = pointer.down ? pointer.x : -1, y = pointer.down ? pointer.y : -1;
                buttons = pointer.down ? SDL_BUTTON_LMASK : 0;
            }
            if (pad.active() && !capture_path) {
                x = pad.x(), y = pad.y();
                buttons = pad.clicking() ? SDL_BUTTON_LMASK : 0;
            }
            const float step = capture_path ? std::max(0.0f, capture_time - splash.total()) : dt;
            const float mouse_x = capture_path ? capture_x : x, mouse_y = capture_path ? capture_y : y;
            // an open window covers the title scren and takes the mouse
            const bool covered = settings.is_open() || save_menu.is_open() || lobby.is_open();
            menu_time += dt;
            // shaders' TIME. captures hold it at zero, like the reference shots
            renderer.set_world_time(capture_path ? 0.0f : std::fmod(menu_time, 3600.0f));
            if (play.active()) {
                play.update(capture_path ? 0 : world_dt, mouse_x, mouse_y, settings.is_open() || closing >= 0);
                save_menu.tick(dt);
            } else {
                menu.update(step, covered ? -1 : mouse_x, covered ? -1 : mouse_y,
                            !covered && (buttons & SDL_BUTTON_LMASK));
                save_menu.update(step, settings.is_open() ? -1 : in_x(mouse_x), settings.is_open() ? -1 : in_y(mouse_y),
                                 !capture_path && (buttons & SDL_BUTTON_LMASK) != 0);
                lobby.update(step, in_x(mouse_x), in_y(mouse_y), !capture_path && (buttons & SDL_BUTTON_LMASK) != 0);
            }
            settings.update(capture_ui.empty() ? step : 0, in_x(mouse_x), in_y(mouse_y),
                            capture_path ? false : (buttons & SDL_BUTTON_LMASK) != 0);
            const bool plain = !capture_ui.empty() && !play.active();
            if (play.active()) {
                play.draw(quads);
            } else {
                if (!plain) menu.draw(quads);
                else quads.push_back({Renderer::kWhite, 0, 0, float(screen.width), float(screen.height), {0.5f, 0.5f, 0.5f, 1}});
                window_draw(save_menu, quads);
                window_draw(lobby, quads);
            }
            float pointer_x = 0, pointer_y = 0;
            bool held = SDL_GetMouseState(&pointer_x, &pointer_y) & SDL_BUTTON_LMASK;
            if (pointer.used) pointer_x = pointer.x, pointer_y = pointer.y, held = pointer.down;
            if (pad.active()) pointer_x = pad.x(), pointer_y = pad.y(), held = pad.clicking();
            loading.draw(quads, std::min(pixels_w / 1920.0f, pixels_h / 1080.0f) * (ui_zoom > 1 ? 1.7f : 1.0f), float(screen.width),
                         float(screen.height), !session.hosting(), pointer_x, pointer_y, held);
            window_draw(settings, quads);
            scenes.draw(quads, float(screen.width), float(screen.height));
            running = running && !menu.quit_requested();
        }
        if (splash.bar_visible() && splash.progress() > 0.0f)
            quads.push_back(progress_bar(fish, screen, splash.progress(), ui_zoom > 1 ? 2.0f : 1.0f));
        const TextureId textures[] = {lame, made_with, fmod_credit};
        for (std::size_t i = 0; i < kCards.size(); ++i)
            if (const float a = splash.card_alpha(kCards[i]); a > 0.0f)
                quads.push_back(card_quad(textures[i], screen, a, ui_zoom > 1 ? 2.0f : 1.0f));
        if (splash.circle() < 1.05f)
            quads.push_back({Renderer::kWhite, 0, 0, float(screen.width), float(screen.height),
                             kNavy, 1.0f, splash.circle()});

        if (splash.phase() >= Splash::Phase::Reveal) save_menu.draw_saving_icon(quads);
        if (cursor_image && pad.cursor_shown() && splash.phase() >= Splash::Phase::Reveal) {
            int across = 0, down = 0;
            SDL_GetWindowSize(window.get(), &across, &down);
            const float dense = float(pixels_w) / float(std::max(across, 1));
            quads.push_back({pad_cursor, pad.x() * dense, pad.y() * dense, float(cursor_image->w) * dense,
                             float(cursor_image->h) * dense});
        }

        renderer.draw(kNavy, quads, capture_path);
        if (capture_path) running = false;
        // out of sight or out of focus, there is less to keep up with
        const SDL_WindowFlags flags = SDL_GetWindowFlags(window.get());
        int limit = options.fps_limit();
#ifdef __ANDROID__
        // half the frames is near half the heat: 30 unless 60 is asked for
        if (!limit || limit > 60) limit = 30;
        const Uint64 untouched = SDL_GetTicks() - touched;
        if (awake != untouched < 180'000) {
            awake = !awake;
            awake ? SDL_DisableScreenSaver() : SDL_EnableScreenSaver();
        }
        // left alone for a minute, fewer frames
        if (untouched > 60'000) limit = std::min(limit, 20);
        if (!(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS)) limit = 10;
#endif
        if (flags & SDL_WINDOW_MINIMIZED) limit = 10;
        else if (!(flags & SDL_WINDOW_INPUT_FOCUS) && (!limit || limit > 30)) limit = 30;
        if (limit && running) {
            const Uint64 frame = SDL_NS_PER_SECOND / limit, spent = SDL_GetTicksNS() - frame_start;
            #ifdef __ANDROID__
            if (spent < frame) SDL_DelayNS(frame - spent);  // precise means spinning
#else
            if (spent < frame) SDL_DelayPrecise(frame - spent);
#endif
        }
    }
    SDL_RemoveEventWatch(put_away, &away);
    if (play.active()) saves.quick_save();
    return EXIT_SUCCESS;
}

// what brought the game down, kept in crash.log beside the saves
char crash_log[4096] = "";

void write_crash(const char* what) {
#ifdef _WIN32
    if (std::FILE* out = std::fopen(crash_log, "a")) std::fprintf(out, "%s\n", what), std::fclose(out);
#else
    const int fd = open(crash_log, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    (void)!write(fd, what, std::strlen(what));
    (void)!write(fd, "\n", 1);
#ifndef __ANDROID__  // the system's tombstone has the frames there
    void* frames[64];
    backtrace_symbols_fd(frames, backtrace(frames, 64), fd);
#endif
    close(fd);
#endif
}

void on_signal(int number) {
    write_crash(number == SIGSEGV ? "segfault" : number == SIGABRT ? "abort" : "crash");
    std::signal(number, SIG_DFL);
    std::raise(number);
}

}  // namespace

int main(int argc, char** argv) {
    if (char* folder = SDL_GetPrefPath("Chicago", "WEBFISHING")) {
        std::snprintf(crash_log, sizeof crash_log, "%scrash.log", folder);
        SDL_free(folder);
        for (const int number : {SIGSEGV, SIGABRT, SIGFPE, SIGILL}) std::signal(number, on_signal);
#ifdef SIGBUS
        std::signal(SIGBUS, on_signal);
#endif
    }
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        write_crash(error.what());
        SDL_Log("fatal: %s", error.what());
        std::string said = error.what();
        if (said.find("Vulkan") != std::string::npos || said.find("OpenGL") != std::string::npos)
            said += "\n\nChicago needs Vulkan 1.0 or OpenGL 3.3. Install the newest graphics driver from NVIDIA, "
                    "AMD or Intel.";
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Chicago", said.c_str(), nullptr);
        return EXIT_FAILURE;
    }
}
