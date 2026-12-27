// the guitar (Minigames/Guitar): a fret board with saved chord shapes on the left
#pragma once
#include <SDL3/SDL.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "audio/audio.hpp"
#include "render/renderer.hpp"
#include "render/text.hpp"
#include "core/variant.hpp"

namespace chicago {

class Guitar {
public:
    Guitar(Renderer& renderer, Audio& audio, const std::string& game_dir);
    bool is_open() const { return open_; }
    void open(const Variant& player);
    // keeps the chord shapes in the save
    void close(Variant& player);
    // mouse in virtual units, true if the exit buton was pressed
    bool event(const SDL_Event& event, float x, float y);
    void step();
    // strings plucked since last asked: the player bobs to them
    int strummed();
    // every note played, for the others to hear: how many so far
    int played() const { return played_; }
    std::string recent() const;
    // someone else's note, on voices of thier own
    void hear(unsigned code, int voice, float volume_db, float pitch, float pan);
    void draw(std::vector<Quad>& out, float scale);

private:
    void select_shape(int shape, bool hammer);
    void fret(int string, int fret, bool overwrite);
    void pluck(int string, float softness);
    void hammer(int string);
    // plays from `from` seconds into the string's recording, `f` frets in
    void sing(int string, int f, float from, float volume);

    Renderer& renderer_;
    Audio& audio_;
    std::string game_;
    std::array<int, 6> sounds_{};
    TextureId screen_ = 0, marker_ = 0, string_ = 0;
    std::unique_ptr<Font> font_;
    float scale_ = 0, last_x_ = -1, last_y_ = -1;
    bool open_ = false, held_ = false;
    int page_ = 0, shape_ = 0, plucks_ = 0, age_ = 0;
    int played_ = 0;
    std::vector<unsigned> log_;
    std::array<int, 6> frets_{}, sung_{};  // sung_: the stretch each string last played
    std::array<float, 6> wobble_{};
    std::array<bool, 6> inside_{};
    std::array<std::array<std::array<int, 6>, 9>, 6> shapes_{};
};

}  // namespace chicago
