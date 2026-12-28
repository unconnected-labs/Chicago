// controls for a touch screen: a thumbstick, round buttons in the game's own colours
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "hud/ui.hpp"

namespace chicago {

// the voice chat's microphone, `size` tall about (x, y): white while it hears
void draw_mic(std::vector<Quad>& out, float scale, float x, float y, float size, bool muted);

class TouchPad {
public:
    enum Button { kJump, kSprint, kSneak, kMeow, kMic, kGyro, kButtons };
    struct Result {
        int pressed = -1, released = -1;  // a buton
        float look_x = 0, look_y = 0;     // how far the looking finger went, virtual units
        float zoom = 0;                   // fingers parting is positive
        bool tap = false;                 // the glass was tapped: act once
        bool let_go = false;              // a finger that was holding the action lifted
        bool used = false;                // the finger is the pad's, not the HUD's
    };

    TouchPad(Renderer& renderer, std::string game_dir);
    void set_scale(float scale);
    // the stick and buttons are there only while `walking`
    void show(bool walking, bool flying);
    void hide_stick(bool hide) { no_stick_ = hide; }
    bool held(Button b) const;
    // the microphone, there only in a lobby with voice chat on
    void mic(bool there, bool muted) { mic_ = there, muted_ = muted; }
    bool talking() const { return held(kMic); }
    // the neck or hips button, on a phone with a gyroscope
    void gyro(bool there, bool hips) { gyro_ = there, hips_ = hips; }
    // true once, when a finger has rested on the glass long enough to be holding the action down
    bool hold();

    // `x`, `y`: virtual units, as are `width` and `height` of the scren
    Result down(long long finger, float x, float y, float width, float height, bool taken);
    Result move(long long finger, float x, float y);
    Result up(long long finger);
    void clear();

    // the stick, each way -1 to 1, up negative
    void stick(float& x, float& y) const;
    // sprint and sneak are switched on and off, one at a time
    bool running() const { return running_; }
    void run(bool on) { running_ = on, sneaking_ = sneaking_ && !on; }
    void sneak(bool on) { sneaking_ = on, running_ = running_ && !on; }
    bool sneaking() const { return sneaking_; }
    void draw(std::vector<Quad>& out, float width, float height);
    // the middle of a buton, for tests
    static void centre(Button b, float width, float height, float& x, float& y);

private:
    static float radius(Button b);
    bool shown(Button b) const;
    struct Finger {
        int button = -1;  // or -1: looking, -2: the stick, -3: nothing
        float x = 0, y = 0;
        float from_x = 0, from_y = 0;  // where a looking finger came down
        std::uint64_t since = 0;
        // a looking finger: not yet known, turning the camera, or acting
        enum { kPending, kLooking, kActing } what = kPending;
    };

    Renderer& renderer_;
    std::string game_;
    std::map<long long, Finger> fingers_;
    std::unique_ptr<Font> font_;
    float scale_ = 0;
    std::map<std::string, TextureId> icons_;
    bool mic_ = false, muted_ = false;
    bool gyro_ = false, hips_ = false;
    bool walking_ = true, no_stick_ = false, flying_ = false, sneaking_ = false, running_ = false;
    float from_x_ = 0, from_y_ = 0, to_x_ = 0, to_y_ = 0;  // the stick
};

}  // namespace chicago
