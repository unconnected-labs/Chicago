// SDL keycodes to the Godot 3 scancodes the orignal's bindings use
#pragma once
#include <SDL3/SDL_keycode.h>

namespace chicago {

// 0 for a key that cannot be bound
inline int godot_scancode(SDL_Keycode key) {
    constexpr int kSpecial = 1 << 24;
    if (key >= SDLK_A && key <= SDLK_Z) return int(key - SDLK_A) + 'A';
    if (key >= SDLK_F1 && key <= SDLK_F12) return kSpecial + 28 + int(key - SDLK_F1);
    if (key >= SDLK_KP_1 && key <= SDLK_KP_9) return kSpecial + 135 + int(key - SDLK_KP_1);
    switch (key) {
        case SDLK_ESCAPE: return kSpecial + 1;
        case SDLK_TAB: return kSpecial + 2;
        case SDLK_BACKSPACE: return kSpecial + 4;
        case SDLK_RETURN: return kSpecial + 5;
        case SDLK_KP_ENTER: return kSpecial + 6;
        case SDLK_INSERT: return kSpecial + 7;
        case SDLK_DELETE: return kSpecial + 8;
        case SDLK_PAUSE: return kSpecial + 9;
        case SDLK_PRINTSCREEN: return kSpecial + 11;
        case SDLK_HOME: return kSpecial + 13;
        case SDLK_END: return kSpecial + 14;
        case SDLK_LEFT: return kSpecial + 15;
        case SDLK_UP: return kSpecial + 16;
        case SDLK_RIGHT: return kSpecial + 17;
        case SDLK_DOWN: return kSpecial + 18;
        case SDLK_PAGEUP: return kSpecial + 19;
        case SDLK_PAGEDOWN: return kSpecial + 20;
        case SDLK_LSHIFT: case SDLK_RSHIFT: return kSpecial + 21;
        case SDLK_LCTRL: case SDLK_RCTRL: return kSpecial + 22;
        case SDLK_LGUI: case SDLK_RGUI: return kSpecial + 23;
        case SDLK_LALT: case SDLK_RALT: return kSpecial + 24;
        case SDLK_CAPSLOCK: return kSpecial + 25;
        case SDLK_NUMLOCKCLEAR: return kSpecial + 26;
        case SDLK_SCROLLLOCK: return kSpecial + 27;
        case SDLK_KP_MULTIPLY: return kSpecial + 129;
        case SDLK_KP_DIVIDE: return kSpecial + 130;
        case SDLK_KP_MINUS: return kSpecial + 131;
        case SDLK_KP_PERIOD: return kSpecial + 132;
        case SDLK_KP_PLUS: return kSpecial + 133;
        case SDLK_KP_0: return kSpecial + 134;
        default: return key > 32 && key < 127 ? int(key) : key == SDLK_SPACE ? 32 : 0;
    }
}

}  // namespace chicago
