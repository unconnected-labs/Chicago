// clicks through the settings menu the way a player would, in a hidden window
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "audio/audio.hpp"
#include "menus/menu.hpp"
#include "menus/options_menu.hpp"
#include "render/renderer.hpp"
#include "render/world.hpp"

using namespace chicago;
using Part = OptionsMenu::Part;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (false)

int main() {
    SDL_setenv_unsafe("CHICAGO_MUTE", "1", 1);  // the tests make no noise
    // rebinding to a key in use makes its previous owner give it up
    Remap remap;
    remap.apply();
    remap.press(0);  // move forward
    remap.key('S');  // which move backwards holds
    CHECK(remap.shown(0) == 'S' && remap.shown(1) == 'W');
    remap.press(0);
    remap.key(kKeyEscape);
    CHECK(remap.waiting < 0 && remap.shown(0) == 'S');

    // the menu itself
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* window = SDL_CreateWindow("settings test", 1600, 900, Renderer::window_flags(SDL_getenv("CHICAGO_OPENGL")) | SDL_WINDOW_HIDDEN);
    CHECK(window);
    {
        const std::string base = SDL_GetBasePath();
        Renderer renderer(window, base + "shaders/");
        Audio audio;
        Options saved;
        int applied = 0;
        OptionsMenu menu(renderer, audio, CHICAGO_GAME_DIR "/", saved, [&] { ++applied; });
        const float scale = 1600.0f / 1920.0f;
        menu.resize(scale, 1600, 900);

        float x = 0, y = 0;
        auto frame = [&](float dt = 0) { menu.update(dt, x, y, false); };
        auto click = [&](Part part, int index = 0) {
            CHECK(menu.locate(part, index, x, y));
            frame();
            menu.press(x, y);
            menu.release(x, y);
        };
        auto pick = [&](int choice, int item) {
            click(Part::Dropdown, choice);
            click(Part::DropdownItem, item);
        };

        menu.open();
        pick(kFullscreen, 2);
        CHECK(menu.selection().choice[kFullscreen] == 2 && saved.choice[kFullscreen] == 0);
        click(Part::Close);
        CHECK(!menu.is_open());
        menu.open();  // unapplied choices are dropped
        CHECK(menu.selection().choice[kFullscreen] == 0);
        pick(kVsync, 0);
        click(Part::Apply);
        CHECK(applied == 1 && saved.choice[kVsync] == 0);

        // dragging a slider past its ends, and the wheel
        CHECK(menu.locate(Part::SliderTrack, kMainVolume, x, y));
        menu.press(x, y);
        menu.update(0, 4000, y, true);
        CHECK(menu.selection().slider[kMainVolume] == 200);
        menu.update(0, 0, y, true);
        CHECK(menu.selection().slider[kMainVolume] == 0);
        menu.release(0, y);
        menu.wheel(x, y, 1);
        CHECK(menu.selection().slider[kMainVolume] == 1);

        // a new resolution has to be confirmed: deny, time out, then keep
        pick(kResolution, 3);
        click(Part::Apply);
        CHECK(saved.choice[kResolution] == 3 && saved.slider[kMainVolume] == 1);
        click(Part::Deny);
        CHECK(saved.choice[kResolution] == 9 && menu.selection().choice[kResolution] == 9);
        pick(kResolution, 3);
        click(Part::Apply);
        for (int i = 0; i < 19; ++i) frame(1);
        CHECK(saved.choice[kResolution] == 3);
        frame(1.5f);
        CHECK(saved.choice[kResolution] == 9);
        pick(kResolution, 12);
        click(Part::Apply);
        click(Part::Confirm);
        for (int i = 0; i < 30; ++i) frame(1);
        CHECK(saved.choice[kResolution] == 12);

        // rebinding on the controls tab
        click(Part::Tab, 1);
        click(Part::KeyButton, 0);
        CHECK(menu.remap().waiting == 0);
        menu.key('I');
        click(Part::Apply);
        CHECK(saved.keys[0] == 'I');

        click(Part::Reset);
        CHECK(menu.selection().choice[kVsync] == 1 && saved.choice[kVsync] == 0);  // not applied yet
        click(Part::Apply);
        CHECK(saved.choice == Options{}.choice);
        CHECK(saved.keys == Options{}.keys && saved.slider == Options{}.slider);

        // switching what the renderer does while frames are being drawn
        const std::string pack = CHICAGO_GAME_DIR "/.chicago_export/";
        const WorldData data = load_world(pack + "world.bin");
        const TextureId world = renderer.load_world(data, base + "shaders/", {712, 400});
        Menu title(renderer, audio, CHICAGO_GAME_DIR "/", world);
        std::vector<Quad> quads;
        const struct { int w, h; float pixel; bool alt, vsync, low; } cases[]{
            {1600, 900, 2.25f, false, true, false}, {1280, 1024, 16, true, false, true},
            {800, 1200, 1, false, false, false},    {2560, 1080, 6, true, true, true},
            {1600, 900, 2.25f, false, true, false}};
        for (int round = 0; round < 8; ++round)  // enough to run out of textures if any leaked
            for (const auto& c : cases) {
                CHECK(SDL_SetWindowSize(window, c.w, c.h) && SDL_SyncWindow(window));
                saved.choice[kAltFont] = c.alt;
                const float fit = std::min(c.w / 1920.0f, c.h / 1080.0f);
                title.resize(fit, float(c.w), float(c.h), c.alt);
                menu.resize(fit, float(c.w), float(c.h));
                renderer.resize_world({std::uint32_t(c.w / c.pixel) + 1, std::uint32_t(c.h / c.pixel) + 1});
                renderer.set_vsync(c.vsync);
                renderer.set_water_low(c.low);
                renderer.set_world_fog(c.low ? 6.0f : 125.0f, c.low ? 12.0f : 500.0f);
                menu.show(round % 2 ? "dropdown" : "main");
                quads.clear();
                title.draw(quads);
                menu.draw(quads);
                for (int i = 0; i < 3; ++i) renderer.draw({}, quads);
            }
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
