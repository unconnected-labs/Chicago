// the save format, the slots and the save screen
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "audio/audio.hpp"
#include "render/renderer.hpp"
#include "menus/save_menu.hpp"
#include "save/saves.hpp"

using namespace chicago;
namespace fs = std::filesystem;
using Part = SaveMenu::Part;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (false)

namespace {

std::vector<char> bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::string keys(const Variant& d) {
    std::string out;
    for (const auto& [k, v] : d.pairs())
        out += k.as_string(std::to_string(k.as_int())) + ':' + std::to_string(v.type()) + ' ';
    return out;
}

// a save from the original: rewriting it must not change a byte
void check_real(const fs::path& folder, const GameData& game, const fs::path& temp) {
    int files = 0;
    for (const auto& entry : fs::directory_iterator(folder)) {
        const std::string extension = entry.path().extension().string();
        if (extension != ".sav" && extension != ".backup") continue;
        const auto value = read_var_file(entry.path());
        CHECK(value);
        CHECK(write_var_file(temp / "copy", *value));
        CHECK(bytes(temp / "copy") == bytes(entry.path()));
        ++files;
    }
    CHECK(files > 0);

    fs::create_directories(temp / "imported");
    Saves saves(temp / "imported", game);
    const fs::path from[]{folder};
    CHECK(saves.import_from(from) == folder);
    Options options;
    saves.start(options);
    CHECK(saves.current_slot() == saves.last_slot() && saves.current_slot() >= 0);
    // saving what was loaded keeps every value but the time and the shop
    const auto before = read_var_file(saves.slot_path(saves.current_slot()));
    CHECK(before && saves.quick_save());
    const auto after = read_var_file(saves.slot_path(saves.current_slot()));
    CHECK(after && keys(*before) == keys(*after));
    for (const auto& [key, value] : before->pairs()) {
        const std::string name = key.as_string();
        if (name == "recorded_time" || name == "shop") continue;
        if (!(*after->find(name) == value)) std::fprintf(stderr, "changed: %s\n", name.c_str());
        CHECK(*after->find(name) == value);
    }
    const auto general = read_var_file(saves.general_path());
    saves.save_general(options);
    CHECK(read_var_file(saves.general_path()) == general);

    // a slot reset here against one the original made and nothing has touched
    for (int i = 0; i < kSlots; ++i) {
        const auto real = read_var_file(folder / saves.slot_path(i).filename());
        if (!real || real->find("fish_caught")->as_int() != 0 || real->find("money")->as_int() != 25) continue;
        saves.reset_slot(i);
        const auto made = read_var_file(saves.slot_path(i));
        CHECK(made && keys(*made) == keys(*real));
        for (const auto& [key, value] : real->pairs()) {
            const std::string name = key.as_string();
            if (name == "recorded_time") continue;
            Variant ours = *made->find(name);
            if (name == "quests") {  // the ids are random
                CHECK(ours.pairs().size() == value.pairs().size());
                for (std::size_t q = 0; q < value.pairs().size(); ++q)
                    ours.pairs()[q].first = value.pairs()[q].first;
            }
            if (!(ours == value)) std::fprintf(stderr, "a new save differs: %s\n", name.c_str());
            CHECK(ours == value);
        }
        std::printf("a reset slot matches the original's slot %d\n", i + 1);
    }
}

}  // namespace

int main() {
    SDL_setenv_unsafe("CHICAGO_MUTE", "1", 1);  // the tests make no noise
    const fs::path temp = fs::temp_directory_path() / "chicago_saves_test";
    fs::remove_all(temp);
    fs::create_directories(temp / "saves");
    const GameData game = load_game_data(CHICAGO_GAME_DIR);

    // the format
    const Variant value = Variant::dictionary(
        {{"nil", Variant()}, {"yes", true}, {"small", -5}, {"big", std::int64_t(4000000000)}, {"half", 0.5},
         {"fine", 1.12}, {"text", "abcde"}, {"size", Variant::vector2(1600, 900)}, {7, Variant::array({1, "x"})}});
    CHECK(Variant::decode(value.encode()) == value);
    std::vector<std::uint8_t> cut = value.encode();
    cut.resize(cut.size() - 3);
    CHECK(!Variant::decode(cut));

    // settings to player_options and back
    Options written;
    written.choice[kPixel] = 3;
    written.choice[kResolution] = 3;
    written.choice[kFpsLimit] = 1;
    written.slider[kMusicVolume] = 35;
    written.slider[kSensitivity] = 7;
    written.keys[0] = 'I';
    Variant player_options = Variant::dictionary();
    options_into(written, player_options);
    const Options read = options_from(player_options);
    CHECK(read.choice == written.choice && read.slider == written.slider && read.keys == written.keys);

    // first start: a general save appears and no profile is chosen
    {
        Saves saves(temp / "saves", game);
        Options options;
        saves.start(options);
        CHECK(saves.last_slot() == -1 && saves.current_slot() == -1);
        CHECK(fs::exists(saves.general_path()) && !saves.quick_save() && !saves.quick_open(0));
        saves.load_slot(2);  // empty: becomes a new save and its backup
        CHECK(saves.current_slot() == 2 && saves.quick_open(2));
        CHECK(bytes(saves.slot_path(2)) == bytes(saves.backup_path(2)));
        CHECK(saves.quick_open(2)->find("money")->as_int() == 25);
        saves.save_general(options);
    }
    // the next start loads that slot
    {
        Saves saves(temp / "saves", game);
        Variant changed = *read_var_file(saves.backup_path(2));
        changed.set("money", 900);
        CHECK(write_var_file(saves.backup_path(2), changed));
        std::ofstream(saves.slot_path(2), std::ios::trunc) << "damaged";
        Options options;
        saves.start(options);
        CHECK(saves.current_slot() == 2 && saves.player().find("money")->as_int() == 900);
        CHECK(fs::exists(saves.slot_path(2).string() + ".unreadable0"));
        CHECK(saves.quick_save() && saves.quick_open(2)->find("money")->as_int() == 900);
    }
    // import copies only into a folder without saves and leaves the source be
    {
        fs::create_directories(temp / "fresh");
        Saves saves(temp / "fresh", game);
        const fs::path from[]{temp / "nowhere", temp / "saves"};
        const auto source = bytes(temp / "saves" / "webfishing_general_data.sav");
        CHECK(saves.import_from(from) == temp / "saves");
        CHECK(saves.quick_open(2) && saves.import_from(from).empty());
        CHECK(bytes(temp / "saves" / "webfishing_general_data.sav") == source);
    }
    // read only: nothing is written
    {
        fs::create_directories(temp / "untouched");
        Saves saves(temp / "untouched", game, true);
        Options options;
        saves.start(options);
        saves.load_slot(0);
        saves.save_general(options);
        CHECK(fs::is_empty(temp / "untouched"));
    }
    if (const char* real = std::getenv("CHICAGO_REAL_SAVES")) check_real(real, game, temp);

    // the save screen
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* window = SDL_CreateWindow("saves test", 1600, 900, Renderer::window_flags(SDL_getenv("CHICAGO_OPENGL")) | SDL_WINDOW_HIDDEN);
    CHECK(window);
    {
        const std::string base = SDL_GetBasePath();
        Renderer renderer(window, base + "shaders/");
        Audio audio;
        fs::create_directories(temp / "screen");
        Saves saves(temp / "screen", game);
        SaveMenu menu(renderer, audio, CHICAGO_GAME_DIR "/", saves);
        menu.resize(1600.0f / 1920.0f, 1600, 900, false);

        float x = 0, y = 0;
        std::vector<Quad> quads;
        auto click = [&](Part part, int index = 0) {
            menu.locate(part, index, x, y);
            menu.update(0, x, y, false);
            menu.press(x, y);
            menu.release(x, y);
            quads.clear();
            menu.draw(quads);
            menu.draw_saving_icon(quads);
            renderer.draw({}, quads);
        };

        menu.open();
        CHECK(!menu.card(0).used);
        click(Part::Close);  // with no profile loaded, "x" takes slot 1
        CHECK(!menu.is_open() && saves.current_slot() == 0 && menu.saving_icons() == 0);

        menu.open();
        CHECK(menu.card(0).used && menu.card(0).selected && !menu.card(1).used);
        click(Part::Slot, 1);  // saves slot 1, then loads slot 2
        CHECK(!menu.is_open() && saves.current_slot() == 1 && menu.saving_icons() == 1);
        menu.update(3.9f, -1, -1, false);
        CHECK(menu.saving_icons() == 1);
        menu.update(0.2f, -1, -1, false);
        CHECK(menu.saving_icons() == 0);

        Variant rich = *saves.quick_open(0);
        rich.set("money", 500);
        rich.set("fish_caught", 12);
        CHECK(write_var_file(saves.slot_path(0), rich));
        menu.open();
        CHECK(menu.card(0).fish == 12 && !menu.card(0).selected && menu.card(1).selected);
        for (int i = 0; i < 9; ++i) click(Part::Reset, 0);
        CHECK(menu.is_open() && saves.quick_open(0)->find("money")->as_int() == 500);
        menu.open();  // reopening starts the count again
        for (int i = 0; i < 9; ++i) click(Part::Reset, 0);
        CHECK(menu.is_open());
        click(Part::Reset, 0);
        CHECK(!menu.is_open() && saves.current_slot() == 0);
        CHECK(saves.quick_open(0)->find("money")->as_int() == 25);

        // pressing on one button and letting go on another does nothing
        menu.open();
        menu.locate(Part::Slot, 2, x, y);
        menu.press(x, y);
        menu.locate(Part::Slot, 3, x, y);
        menu.release(x, y);
        CHECK(menu.is_open() && !saves.quick_open(2) && !saves.quick_open(3));
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    fs::remove_all(temp);
    std::puts("saves ok");
}
