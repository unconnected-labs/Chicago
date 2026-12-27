// shared by the title screen and the settings: theme colours
#pragma once
#include <string>
#include <vector>

#include "render/renderer.hpp"
#include "render/text.hpp"

namespace chicago {

constexpr Color rgb(float r, float g, float b, float a = 1) { return {r, g, b, a}; }
inline constexpr Color kCream = rgb(1, 0.933333f, 0.835294f);
inline constexpr Color kBrown = rgb(0.415686f, 0.266667f, 0.12549f);
inline constexpr Color kTan = rgb(0.835294f, 0.666667f, 0.45098f);
inline constexpr Color kDarkBrown = rgb(0.384314f, 0.156863f, 0.0627451f);
inline constexpr Color kGreen = rgb(0.352941f, 0.458824f, 0.352941f);
inline constexpr Color kOlive = rgb(0.611765f, 0.568627f, 0.290196f);
inline constexpr Color kInk = rgb(0.0627451f, 0.109804f, 0.192157f);

struct Rect {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Rect grown(float dx, float dy) const { return {x - dx, y - dy, w + 2 * dx, h + 2 * dy}; }
    Rect inset(float by) const { return grown(-by, -by); }
};

// whether the left button, or the finger standing in for it, is down
bool pointer_down();
void set_finger_pointer(bool down);  // from then on, a finger is the mouse
void release_finger_pointer(bool down, bool finger);  // a controller is done with it

// a rectangle in virtual units as a quad in window pixels
Quad box_quad(TextureId texture, Rect rect, float scale);
Quad box_quad(Rect rect, float scale, Color color, float radius = 0);

// the x of a window under thumbs: a big cross in a cream rim with a soft glow
void close_button(std::vector<Quad>& out, const Rect& r, float scale, bool lit);

// Scenes/Singletons/Tooltips: a panel that follows the mouse
void draw_tooltip(std::vector<Quad>& out, const Font& font, const std::string& header, const std::string& body,
                  float mouse_x, float mouse_y, float screen_w, float screen_h, float scale,
                  const std::string& footer = {}, int quality = 0, TextureId star = 0);

}  // namespace chicago
