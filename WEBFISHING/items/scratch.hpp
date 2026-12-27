// the scratch off: Scenes/Minigames/ScratchTicket
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "render/renderer.hpp"

namespace chicago {

struct TicketSpot;

class Font;

class ScratchTicket {
public:
    struct Event {
        enum Kind { Win, Lose, Jingle, Closed } kind;
        int amount = 0;
        bool won = false;
    };

    ScratchTicket(Renderer& renderer, const std::string& game_dir);
    ~ScratchTicket();
    bool is_open() const { return open_; }
    void open(int type, const std::vector<TicketSpot>& list, std::mt19937& random);
    void abandon() { open_ = false; }
    // mouse in virtual units, `screen` is the virtual size
    void press(bool down, float x, float y, float screen_w, float screen_h);
    void move(float x, float y) { mouse_x_ = x, mouse_y_ = y; }
    void step(float screen_w, float screen_h);
    std::vector<Event> take() { return std::exchange(events_, {}); }
    // how loud the scratching is, for the looping sound
    float noise() const { return noise_; }
    void draw(std::vector<Quad>& out, float screen_w, float screen_h, float scale);

private:
    struct Spot { float x, y; int number, prize; bool winning, scratched, paid; };
    struct Star { float x, y, vx, vy, age, angle, turn; };
    static constexpr int kColumns = 64, kRows = 56;

    void scratch(int gx, int gy, int from_x, int from_y);
    bool bare(const Spot& s) const;  // no tile left over it
    void node(float screen_w, float screen_h, float& x, float& y, float& angle) const;

    Renderer& renderer_;
    std::string game_;
    std::unique_ptr<Font> font_, small_;
    float scale_ = 0;
    std::array<TextureId, 3> paper_{};
    TextureId tiles_ = 0, star_ = 0;
    std::array<bool, kColumns * kRows> covered_{};
    std::vector<Spot> spots_;
    std::vector<Star> stars_;
    std::vector<Event> events_;
    std::mt19937 random_;
    int type_ = 0, age_ = 0, scratching_ = 0, pay_in_ = 0, next_ = 0, last_x_ = 0, last_y_ = 0;
    bool open_ = false, held_ = false, have_last_ = false, done_ = false, won_ = false, closable_ = false;
    float mouse_x_ = 0, mouse_y_ = 0, noise_ = -80, level_ = -50;
};

}  // namespace chicago
