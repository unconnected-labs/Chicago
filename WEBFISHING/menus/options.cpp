#include "menus/options.hpp"


namespace chicago {
const std::array<Binding, kKeyCount>& bindings() {
    static constexpr std::array<Binding, kKeyCount> all{{
        {"move_forward", "Move Forward: ", 'W'},
        {"move_back", "Move Backwards: ", 'S'},
        {"move_right", "Move Right: ", 'D'},
        {"move_left", "Move Left: ", 'A'},
        {"move_sprint", "Sprint: ", 16777237},
        {"move_jump", "Jump/Dive/Get Up: ", 32},
        {"move_sneak", "Sneak: ", 16777238},
        {"move_walk", "Slow Walk: ", 16777240},
        {"interact", "Interact: ", 'E'},
        {"menu_open", "Open Backpack: ", 16777218},
        {"emote_wheel", "Open Emotes: ", 'C'},
        {"bait_menu", "Open Tacklebox: ", 'B'},
        {"build", "Open Props: ", 'V'},
        {"cam_move", "Toggle Free Camera: ", 'N'},
        {"hide_hud", "Toggle HUD: ", 'H'},
        {"move_up", "Fly Up: ", 'E'},
        {"move_down", "Fly Down: ", 'Q'},
        {"bark", "Bark/Meow: ", 'G'},
        {"kiss", "Kiss: ", 'K'},
        {"alt_primary", "Alt Fishing Bind: ", 92},
        {"chicago_talk", "Push to Talk: ", 'T'},
        {"chicago_mute", "Toggle Voice Mute: ", 'M'},
    }};
    return all;
}

Options::Options() {
    for (int i = 0; i < kKeyCount; ++i) keys[i] = bindings()[i].key;
}

int Options::fps_limit() const { return std::array{30, 60, 120, 0}[choice[kFpsLimit]]; }
float Options::pixel_amount() const { return std::array{1.0f, 2.25f, 6.0f, 16.0f}[choice[kPixel]]; }
float Options::fog_begin() const { return std::array{125.0f, 50.0f, 15.0f, 6.0f}[choice[kViewDistance]]; }
float Options::fog_end() const { return std::array{500.0f, 200.0f, 75.0f, 12.0f}[choice[kViewDistance]]; }

int slider_min(Slider slider) { return slider == kSensitivity ? 1 : 0; }
int slider_max(Slider slider) { return slider == kSensitivity ? 100 : 200; }

std::string key_name(int code) {
    // printable ASCII, from space to AsciiTilde
    static constexpr const char* punctuation[]{
        "Space", "Exclam", "QuoteDbl", "NumberSign", "Dollar", "Percent", "Ampersand", "Apostrophe",
        "ParenLeft", "ParenRight", "Asterisk", "Plus", "Comma", "Minus", "Period", "Slash"};
    if (code >= 32 && code <= 47) return punctuation[code - 32];
    switch (code) {
        case 58: return "Colon";
        case 59: return "Semicolon";
        case 60: return "Less";
        case 61: return "Equal";
        case 62: return "Greater";
        case 63: return "Question";
        case 64: return "At";
        case 91: return "BracketLeft";
        case 92: return "BackSlash";
        case 93: return "BracketRight";
        case 94: return "AsciiCircum";
        case 95: return "UnderScore";
        case 96: return "QuoteLeft";
        case 123: return "BraceLeft";
        case 124: return "Bar";
        case 125: return "BraceRight";
        case 126: return "AsciiTilde";
        case kKeyEscape: return "Escape";
        case 16777218: return "Tab";
        case 16777220: return "BackSpace";
        case 16777221: return "Enter";
        case 16777222: return "Kp Enter";
        case 16777223: return "Insert";
        case 16777224: return "Delete";
        case 16777225: return "Pause";
        case 16777227: return "Print";
        case 16777229: return "Home";
        case 16777230: return "End";
        case 16777231: return "Left";
        case 16777232: return "Up";
        case 16777233: return "Right";
        case 16777234: return "Down";
        case 16777235: return "PageUp";
        case 16777236: return "PageDown";
        case 16777237: return "Shift";
        case 16777238: return "Control";
        case 16777239: return "Meta";
        case 16777240: return "Alt";
        case 16777241: return "CapsLock";
        case 16777242: return "NumLock";
        case 16777243: return "ScrollLock";
        case 16777345: return "Kp Multiply";
        case 16777346: return "Kp Divide";
        case 16777347: return "Kp Subtract";
        case 16777348: return "Kp Period";
        case 16777349: return "Kp Add";
        default: break;
    }
    if (code > 47 && code < 127) return std::string(1, char(code));
    if (code >= 16777244 && code <= 16777255) return "F" + std::to_string(code - 16777243);
    if (code >= 16777350 && code <= 16777359) return "Kp " + std::to_string(code - 16777350);
    return "Unknown";
}

void Remap::press(int button) { waiting = waiting == button ? -1 : button; }

void Remap::key(int code) {
    if (waiting < 0) return;
    const int self = waiting;
    waiting = -1;
    if (code == kKeyEscape) return;
    // buttons already using this key give it up
    for (int i = 0; i < kKeyCount; ++i) {
        if (i == self || (set[i] != code && queued[i] != code)) continue;
        const int fallback = bindings()[i].key;
        queued[i] = fallback != code ? fallback : set[self];
    }
    queued[self] = code;
}

void Remap::reset() {
    for (int i = 0; i < kKeyCount; ++i) queued[i] = bindings()[i].key;
    waiting = -1;
}

void Remap::apply() {
    for (int i = 0; i < kKeyCount; ++i) {
        set[i] = shown(i);
        queued[i] = 0;
    }
    waiting = -1;
}

int Remap::shown(int button) const {
    return queued[button] ? queued[button] : set[button] ? set[button] : bindings()[button].key;
}

}  // namespace chicago
