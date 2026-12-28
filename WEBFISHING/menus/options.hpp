// the settings the original keeps in PlayerData.player_options
#pragma once
#include <array>
#include <string>

namespace chicago {

// the dropdowns of options_menu.tscn, in the order they appear
enum Choice {
    kResolution, kFullscreen, kVsync, kResizable, kFpsLimit, kWater, kViewDistance, kPixel, kReelBars,
    kPunchable, kSprintToggle, kChalk, kChatFilter, kCatchBell, kMailClose, kAutoclick, kAltFont,
    kInvert, kVoice, kVoiceMode, kVoiceReach, kDiscord, kMicrophone,
    kGyro, kChoiceCount
};
enum Slider { kMainVolume, kSfxVolume, kMusicVolume, kInstrumentVolume, kSensitivity, kVoiceVolume, kSliderCount };
inline constexpr int kKeyCount = 22;

struct Resolution { int w, h; };
inline constexpr std::array<Resolution, 20> kResolutions{{
    {640, 480},   {720, 480},   {800, 1200},  {1280, 720},  {1280, 1024}, {1280, 800},  {1360, 768},
    {1366, 768},  {1440, 900},  {1600, 900},  {1680, 1050}, {1920, 1200}, {1920, 1080}, {2560, 1080},
    {2560, 1600}, {2560, 1440}, {2880, 1800}, {3440, 1440}, {3840, 2160}, {5120, 1440}}};

struct Binding {
    const char* action;  // InputMap name in project.godot
    const char* label;
    int key;             // default, as a Godot 3 scancode
};
const std::array<Binding, kKeyCount>& bindings();

struct Options {
    // selected item of each dropdown
    std::array<int, kChoiceCount> choice{9, 0, 1, 0, 3, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 1};
    // volumes in percent (0 to 200), sensitivity 1 to 100
    std::array<int, kSliderCount> slider{70, 100, 100, 100, 50, 100};
    std::array<int, kKeyCount> keys;  // Godot 3 scancodes
    std::string mic;  // the microphone by name, "" is the systems default

    Options();
    int fps_limit() const;     // 0: unlimited
    float pixel_amount() const;
    float fog_begin() const;
    float fog_end() const;
};

int slider_min(Slider slider);
int slider_max(Slider slider);

// OS.get_scancode_string
std::string key_name(int scancode);
inline constexpr int kKeyEscape = 16777217;

// the state of the remap buttons, following input_remap_button.gd
struct Remap {
    std::array<int, kKeyCount> set{};     // applied (0: not yet)
    std::array<int, kKeyCount> queued{};  // chosen but not applied (0: none)
    int waiting = -1;                     // button listening for a key

    void press(int button);               // toggles listening
    void key(int scancode);               // a key press while listening
    void reset();                         // "Reset To Default"
    void apply();                         // _remap_key on every button
    int shown(int button) const;
};

}  // namespace chicago
