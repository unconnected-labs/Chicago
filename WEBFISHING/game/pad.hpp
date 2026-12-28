// controller support. the orignal has none, so this is ours: buttons turn into the keys and clicks
// the game already knows, the sticks walk and look, and in menus the left one is a mouse
#pragma once
#include <SDL3/SDL.h>

#include <map>

namespace chicago {

class Game;
struct Options;

class Gamepad {
public:
    // what our made up events say they came from
    static constexpr Uint32 kId = 0x50414421;

    Gamepad(Game& play, const Options& options);
    ~Gamepad();

    // every event goes past here: pads come and go, buttons act, a real mouse takes over again
    void event(const SDL_Event& event);
    // once a frame. `wide` and `tall` are the window's
    void update(float dt, float wide, float tall);

    // a pad was the last thing touched: the pointer is ours
    bool active() const { return active_; }
    bool cursor_shown() const { return active_ && !walking(); }
    float x() const { return x_; }
    float y() const { return y_; }
    // goes by our clicks as they arrive, a frame after the button: else a menu sees the mouse up
    // before the release and forgets what was pressed
    bool clicking() const { return down_; }

private:
    struct Held {
        SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
        Uint8 mouse = 0;
    };

    void gyro(const float (&rate)[3], float dt);  // radians a second about across, up, toward you
    bool walking() const;
    void button(int which, bool down);
    Held press(int which);
    void send_key(SDL_Scancode code, bool down);
    void send_mouse(Uint8 which, bool down);
    void send_wheel(float steps);
    void send_motion(float rel_x, float rel_y);
    SDL_Scancode bound(const char* action) const;
    void let_go();

    Game& play_;
    const Options& options_;
    std::map<SDL_JoystickID, SDL_Gamepad*> pads_;
    std::map<int, Held> held_;
    bool active_ = false, down_ = false;
    int left_ = 0;  // buttons holding the left mouse button down
    float x_ = 0, y_ = 0, wide_ = 0, tall_ = 0, wheel_wait_ = 0;
    float tap_ = 0, rest_ = 0;  // time left for the second tap, how long the stick has rested
    int way_ = 0;               // wich way the first one went
    bool posed_ = false;        // the pads gyro has moved them
    SDL_Sensor* phone_ = nullptr;  // the phones own gyroscope
    bool pushed_ = false, running_ = false;
};

}  // namespace chicago
