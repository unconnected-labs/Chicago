#include "game/pad.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "app/keys.hpp"
#include "game/game.hpp"
#include "menus/options.hpp"

namespace chicago {
namespace {

// the triggers are sticks to SDL, buttons to us
constexpr int kLeftTrigger = 100, kRightTrigger = 101;
constexpr float kDead = 0.2f;
// minecrafts sprint, any way: push, back to the middle, push the same way again this soon
constexpr float kTapGap = 0.35f, kForward = 0.6f, kResting = 0.25f;
constexpr float kGyroGain = 1.5f, kGyroStill = 0.05f;  // turn for a turn of the pad. a resting ps4 one reads 0.035

// a stick, -1 to 1 each way, nothing while it only drifts
void stick(SDL_Gamepad* pad, SDL_GamepadAxis across, SDL_GamepadAxis down, float& x, float& y) {
    const float ax = float(SDL_GetGamepadAxis(pad, across)) / 32767, ay = float(SDL_GetGamepadAxis(pad, down)) / 32767;
    const float far = std::hypot(ax, ay);
    if (far < kDead) return;
    const float part = std::min((far - kDead) / (1 - kDead), 1.0f) / far;
    x += ax * part, y += ay * part;
}

}  // namespace

Gamepad::Gamepad(Game& play, const Options& options) : play_(play), options_(options) {
#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
    if (!SDL_InitSubSystem(SDL_INIT_SENSOR)) return;
    int count = 0;
    SDL_SensorID* ids = SDL_GetSensors(&count);
    for (int i = 0; ids && i < count && !phone_; ++i)
        if (SDL_GetSensorTypeForID(ids[i]) == SDL_SENSOR_GYRO) phone_ = SDL_OpenSensor(ids[i]);
    SDL_free(ids);
#endif
}

// tilting and turning it moves the neck or the hips, the camera stays
void Gamepad::gyro(const float (&rate)[3], float dt) {
    const float usual = float(Options{}.slider[kSensitivity]);
    const float gain = kGyroGain * dt * float(options_.slider[kSensitivity]) / std::max(usual, 1.0f);
    auto moved = [&](float r) { return std::abs(r) < kGyroStill ? 0.0f : r * gain; };
    play_.pad_gyro({moved(rate[0]), moved(rate[1]), moved(rate[2])});
}

Gamepad::~Gamepad() {
    if (phone_) SDL_CloseSensor(phone_);
    for (const auto& [id, pad] : pads_) SDL_CloseGamepad(pad);
}

bool Gamepad::walking() const { return play_.pad_walking(); }

SDL_Scancode Gamepad::bound(const char* action) const {
    for (int i = 0; i < kKeyCount; ++i) {
        if (std::strcmp(bindings()[std::size_t(i)].action, action) != 0) continue;
        for (int code = 1; code < SDL_SCANCODE_COUNT; ++code)
            if (godot_scancode(SDL_GetKeyFromScancode(SDL_Scancode(code), SDL_KMOD_NONE, false)) ==
                options_.keys[std::size_t(i)])
                return SDL_Scancode(code);
    }
    return SDL_SCANCODE_UNKNOWN;
}

void Gamepad::send_key(SDL_Scancode code, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.which = kId;
    e.key.scancode = code;
    e.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
    e.key.down = down;
    SDL_PushEvent(&e);
}

void Gamepad::send_mouse(Uint8 which, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.which = kId;
    e.button.button = which;
    e.button.down = down;
    e.button.x = x_, e.button.y = y_;
    SDL_PushEvent(&e);
}

void Gamepad::send_wheel(float steps) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.which = kId;
    e.wheel.y = steps;
    e.wheel.mouse_x = x_, e.wheel.mouse_y = y_;
    SDL_PushEvent(&e);
}

void Gamepad::send_motion(float rel_x, float rel_y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.which = kId;
    e.motion.state = left_ > 0 ? SDL_BUTTON_LMASK : 0;
    e.motion.x = x_, e.motion.y = y_;
    e.motion.xrel = rel_x, e.motion.yrel = rel_y;
    SDL_PushEvent(&e);
}

// what a button does just now, and what it will have to let go of
Gamepad::Held Gamepad::press(int which) {
    const bool walk = walking();
    auto key = [&](SDL_Scancode code) {
        if (code != SDL_SCANCODE_UNKNOWN) send_key(code, true);
        return Held{code, 0};
    };
    auto click = [&](Uint8 mouse) {
        if (mouse == SDL_BUTTON_LEFT) ++left_;
        send_mouse(mouse, true);
        return Held{SDL_SCANCODE_UNKNOWN, mouse};
    };
    switch (which) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return walk ? key(bound("move_jump")) : click(SDL_BUTTON_LEFT);
    case SDL_GAMEPAD_BUTTON_EAST: return key(walk ? bound("move_sneak") : SDL_SCANCODE_ESCAPE);
    case SDL_GAMEPAD_BUTTON_WEST: return walk ? key(bound("interact")) : click(SDL_BUTTON_RIGHT);
    case SDL_GAMEPAD_BUTTON_NORTH: return key(SDL_SCANCODE_TAB);  // the backpack
    case SDL_GAMEPAD_BUTTON_START: return key(SDL_SCANCODE_ESCAPE);
    case SDL_GAMEPAD_BUTTON_BACK: return key(bound("chicago_talk"));
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:  // what the gyro moves, as littlebigplanet does
        if (walk && options_.choice[kGyro] != 0) play_.gyro_swap();
        return {};
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return walk ? key(SDL_SCANCODE_F5) : Held{};  // first person
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return key(SDL_SCANCODE_C);     // the emote wheel, held
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return key(SDL_SCANCODE_B);   // the tacklebox
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return key(bound("bark"));
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return key(SDL_SCANCODE_V);  // props
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: {
        const int way = which == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ? -1 : 1;
        if (walk) play_.pad_hotbar(way);
        else send_wheel(float(-way));
        return {};
    }
    case kRightTrigger: return click(SDL_BUTTON_LEFT);  // cast and reel
    case kLeftTrigger: return walk ? key(bound("move_sprint")) : click(SDL_BUTTON_RIGHT);
    default: return {};
    }
}

void Gamepad::button(int which, bool down) {
    const auto found = held_.find(which);
    if (down) {
        if (found != held_.end()) return;
        active_ = true;
        held_[which] = press(which);
        // square held turns a meow into a purr, as the walk key does
        if (which == SDL_GAMEPAD_BUTTON_WEST) play_.pad_purr(true);
        return;
    }
    if (found == held_.end()) return;
    const Held was = found->second;
    held_.erase(found);
    if (which == SDL_GAMEPAD_BUTTON_WEST) play_.pad_purr(false);
    if (was.key != SDL_SCANCODE_UNKNOWN) send_key(was.key, false);
    if (was.mouse) {
        if (was.mouse == SDL_BUTTON_LEFT) left_ = std::max(left_ - 1, 0);
        send_mouse(was.mouse, false);
    }
}

void Gamepad::let_go() {
    while (!held_.empty()) button(held_.begin()->first, false);
    play_.pad_move(0, 0);
}

void Gamepad::event(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        if (SDL_Gamepad* pad = SDL_OpenGamepad(event.gdevice.which)) {
            pads_[event.gdevice.which] = pad;
            if (SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO)) SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true);
        }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (const auto found = pads_.find(event.gdevice.which); found != pads_.end()) {
            let_go();
            SDL_CloseGamepad(found->second);
            pads_.erase(found);
            active_ = false;
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: button(event.gbutton.button, event.gbutton.down); break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const bool left = event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
        if (!left && event.gaxis.axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) break;
        // further in to press than to let go, so it dont chatter
        const int which = left ? kLeftTrigger : kRightTrigger;
        if (event.gaxis.value > 16000) button(which, true);
        else if (event.gaxis.value < 9000) button(which, false);
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST: let_go(); break;
    case SDL_EVENT_MOUSE_MOTION:
        if (event.motion.which != kId) active_ = false;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.which != kId) active_ = false;
        else if (event.button.button == SDL_BUTTON_LEFT) down_ = event.button.down;
        break;
    default: break;
    }
}

void Gamepad::update(float dt, float wide, float tall) {
    float lx = 0, ly = 0, rx = 0, ry = 0;
    for (const auto& [id, pad] : pads_) {
        stick(pad, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, lx, ly);
        stick(pad, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, rx, ry);
    }
    if (lx != 0 || ly != 0 || rx != 0 || ry != 0) active_ = true;
    if (wide != wide_ || tall != tall_) wide_ = wide, tall_ = tall, x_ = wide / 2, y_ = tall / 2;
    play_.pad_move(0, 0);
    // tapped the same way twice: sprinting until the stick comes back
    tap_ = std::max(tap_ - dt, 0.0f);
    const float far = std::hypot(lx, ly);
    // swung to another side it stays, its only let go once it rests a moment (not just crossing the middle)
    rest_ = far < kResting ? rest_ + dt : 0.0f;
    if (rest_ > 0.12f) running_ = false;
    if (far < kResting) {
        pushed_ = false;
    } else if (far > kForward && !pushed_) {
        const int way = std::abs(lx) > std::abs(ly) ? (lx > 0 ? 1 : 3) : (ly > 0 ? 2 : 0);
        running_ = running_ || (tap_ > 0 && way == way_);
        pushed_ = true, tap_ = kTapGap, way_ = way;
    }
    const bool tilts = options_.choice[kGyro] != 0;
    play_.phone_gyro(phone_ && tilts && !active_);
    if (!tilts || (posed_ && !active_)) play_.pad_pose_rest(), posed_ = false;
    float rate[3]{};  // about the screens across, up and toward-you axes
    if (phone_ && tilts && !active_ && play_.pad_walking() && SDL_GetSensorData(phone_, rate, 3)) {
        // the sensor goes by the phone stood upright, the game is on its side
        const bool flipped = SDL_GetCurrentDisplayOrientation(SDL_GetPrimaryDisplay()) == SDL_ORIENTATION_LANDSCAPE_FLIPPED;
        const float across = flipped ? rate[1] : -rate[1], up = flipped ? -rate[0] : rate[0];
        gyro({across, up, rate[2]}, dt);
    }
    if (!active_) return;

    if (play_.pad_wheel()) {
        // the emote wheel: either stick points at a square
        x_ = wide / 2 + std::clamp(lx + rx, -1.0f, 1.0f) * tall * 0.22f;
        y_ = tall / 2 + std::clamp(ly + ry, -1.0f, 1.0f) * tall * 0.22f;
    } else if (walking()) {
        x_ = wide / 2, y_ = tall / 2;  // where clicks go, and where a menu finds the pointer
        play_.pad_move(lx, ly, running_);
        const float usual = float(Options{}.slider[kSensitivity]);
        const float turn = 2.8f * dt * float(options_.slider[kSensitivity]) / std::max(usual, 1.0f);
        const int invert = options_.choice[kInvert];
        // squared: fine aim near the middle, quick at the rim
        const float far = std::hypot(rx, ry);
        play_.pad_look(rx * far * turn * (invert == 1 || invert == 3 ? -1.0f : 1.0f),
                       ry * far * turn * (invert >= 2 ? -1.0f : 1.0f));
        if (!tilts) return;
        for (const auto& [id, pad] : pads_) {
            float turned[3]{};
            if (SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, turned, 3)) gyro(turned, dt), posed_ = true;
        }
    } else {
        const float speed = tall * 1.2f * dt * std::hypot(lx, ly);
        const float was_x = x_, was_y = y_;
        x_ = std::clamp(x_ + lx * speed, 0.0f, wide - 1), y_ = std::clamp(y_ + ly * speed, 0.0f, tall - 1);
        if (x_ != was_x || y_ != was_y) send_motion(x_ - was_x, y_ - was_y);
        // the right one scrolls
        wheel_wait_ -= dt;
        if (std::abs(ry) > 0.5f && wheel_wait_ <= 0) send_wheel(ry > 0 ? -1.0f : 1.0f), wheel_wait_ = 0.14f;
    }
}

}  // namespace chicago
