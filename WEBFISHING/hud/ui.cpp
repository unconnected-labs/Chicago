#include "hud/ui.hpp"

#include <SDL3/SDL.h>

#include "fishing/fishing.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {

namespace {
int finger_pointer = -1;  // -1: no touch screen in use
}

bool pointer_down() {
    return finger_pointer < 0 ? (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) != 0 : finger_pointer != 0;
}

void set_finger_pointer(bool down) { finger_pointer = down; }

void release_finger_pointer(bool down, bool finger) { finger_pointer = finger ? int(down) : -1; }

Quad box_quad(TextureId texture, Rect r, float scale) {
    const float x = std::round(r.x * scale), y = std::round(r.y * scale);
    return {texture, x, y, std::round((r.x + r.w) * scale) - x, std::round((r.y + r.h) * scale) - y};
}

Quad box_quad(Rect rect, float scale, Color color, float radius) {
    Quad q = box_quad(Renderer::kWhite, rect, scale);
    q.tint = color;
    q.radius = radius * scale;
    return q;
}

void draw_tooltip(std::vector<Quad>& out, const Font& font, const std::string& header, const std::string& body,
                  float mouse_x, float mouse_y, float screen_w, float screen_h, float scale,
                  const std::string& footer, int quality, TextureId star) {
    std::size_t line = 0, most = header.size();
    for (const char c : body) line = c == '\n' ? 0 : line + 1, most = std::max(most, line);
    const float longest = float(most);
    float w = std::clamp(longest * 64, 84.0f, 512.0f);
    if (quality > 0)
        w = std::max(w, 40 + float(quality) * 16 + font.width(kQualityNames[std::min(quality, 5)]) + font.width(header));

    std::vector<std::string> lines{""};
    std::string word;
    for (const char* c = body.c_str();; ++c) {
        if (*c && *c != ' ' && *c != '\n') { word += *c; continue; }
        const std::string joined = lines.back().empty() ? word : lines.back() + " " + word;
        if (font.width(joined) > w - 32 && !lines.back().empty()) lines.push_back(word);
        else lines.back() = joined;
        word.clear();
        if (!*c) break;
        if (*c == '\n') lines.emplace_back();
    }
    const float h = (lines.size() + (footer.empty() ? 0 : 1)) * font.height() + 64;
    float x = mouse_x + 16, y = mouse_y + 12;
    if (x + w > screen_w) x -= w;
    if (y + h > screen_h) y -= h;

    out.push_back(box_quad({x, y, w, h}, scale, kCream, 32));
    // _get_item_name: a star a grade, the grade's name in its colour, the rest
    float at = x + 16;
    for (int i = 0; i < quality && star; ++i, at += 16)
        out.push_back(box_quad(star, {at, y + 16 + (font.height() - 16) / 2, 16, 16}, scale));
    if (quality > 0) {
        at += font.width(" ") + 4;
        const std::string grade = kQualityNames[std::min(quality, 5)];
        font.draw(out, grade, at * scale, (y + 16) * scale, kQualityColors[std::min(quality, 5)]);
        at += font.width(grade) + font.width(" ") + 4;
    }
    font.draw(out, header, at * scale, (y + 16) * scale, kBrown);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        // a line starting with \1 to \6 has what comes before the colon in that qualitys colour
        std::string text = lines[i];
        float left = x + 16;
        const float top = (y + 52 + i * font.height()) * scale;
        if (!text.empty() && text[0] >= 1 && text[0] <= 6) {
            const int grade = std::max(text[0] - 1, 1);  // normal wears shinings tan
            const std::size_t colon = std::min(text.find(':'), text.size());
            const std::string name = text.substr(1, colon ? colon - 1 : 0);
            font.draw(out, name, left * scale, top, kQualityColors[grade]);
            left += font.width(name);
            text.erase(0, colon);
        }
        // a price you can pay is green (shop_button.gd)
        const bool price = text.rfind("Costs $", 0) == 0 && text.find("Cannot") == std::string::npos;
        font.draw(out, text, left * scale, top, price ? rgb(0.643f, 0.667f, 0.224f) : kTan);
    }
    if (!footer.empty())
        font.draw(out, footer, (x + 16) * scale, (y + 52 + lines.size() * font.height()) * scale,
                  rgb(0.643f, 0.667f, 0.224f));
}

void close_button(std::vector<Quad>& out, const Rect& r, float scale, bool lit) {
    Color glow = kCream;
    glow.a = lit ? 0.6f : 0.28f;
    out.push_back(box_quad(r.grown(12, 12), scale, glow, std::min(r.w, r.h) / 2 + 12));
    out.push_back(box_quad(r.grown(5, 5), scale, kCream, std::min(r.w, r.h) / 2 + 5));
    out.push_back(box_quad(r, scale, lit ? kOlive : kGreen, std::min(r.w, r.h) / 2));
    // two bars, turned: a quad turns about its own corner
    const float cx = (r.x + r.w / 2) * scale, cy = (r.y + r.h / 2) * scale;
    const float side = std::min(r.w, r.h), wide = side * 0.58f * scale, thick = side * 0.14f * scale;
    for (const float angle : {0.7853982f, -0.7853982f}) {
        Quad bar = box_quad(r, scale, kCream, side * 0.07f);
        const float c = std::cos(angle), s = std::sin(angle);
        bar.w = wide, bar.h = thick, bar.angle = angle;
        bar.x = cx - (c * wide - s * thick) / 2, bar.y = cy - (s * wide + c * thick) / 2;
        out.push_back(bar);
    }
}

}  // namespace chicago
