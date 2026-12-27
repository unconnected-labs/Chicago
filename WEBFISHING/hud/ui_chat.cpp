// the game chat: playerhud.tscn main/in_game/gamechat and show_chat
#include "hud/game_ui_internal.hpp"
#include <cstring>

namespace chicago {
namespace {

enum { kGlobal, kLocal, kExpand, kHide, kShow, kButtons };
constexpr float kThumbChat = 1.3f;  // how much larger the chat is under thumbs

const Color kButtonText = rgb(1, 0.933333f, 0.835294f), kPressedText = rgb(0.835294f, 0.666667f, 0.45098f);
// the LineEdit's own modulate, over its style and its words
Color lined(float r, float g, float b, float a) { return {r * 0.960784f, g * 0.909804f, b * 0.843137f, a}; }
Color faded(Color c, float by) {
    c.a *= by;
    return c;
}

// `thumbs`: bigger ones, and no expanding
Rect button_rect(int id, const Rect& chat, float width, float height, bool thumbs) {
    if (thumbs) switch (id) {
    case kGlobal: return {chat.x, chat.y - 54, 160, 48};
    case kLocal: return {chat.x + 170, chat.y - 54, 160, 48};
    case kHide: return {chat.x + chat.w - 96, chat.y - 54, 96, 48};
    case kShow: return {16, 16, 92, 52};
    default: return {0, 0, 0, 0};
    }
    switch (id) {
    case kGlobal: return {chat.x - 0.92f, chat.y - 28.96f, 84, 38};
    case kLocal: return {chat.x + 95.08f, chat.y - 28.96f, 84, 38};
    case kExpand: return {chat.x + 194, chat.y - 29, 46, 38};
    case kHide: return {chat.x + 254, chat.y - 29, 46, 38};
    default:
        return {12 + 0.0158228f * (width - 24) - 2, 12 + 0.660038f * (height - 24) - 29, 46, 38};
    }
}

// the address a word of chat is, or nothing
std::string link_of(std::string word) {
    while (!word.empty() && std::string(".,!?)]}'\"").find(word.back()) != std::string::npos) word.pop_back();
    while (!word.empty() && std::string("([{'\"").find(word.front()) != std::string::npos) word.erase(0, 1);
    auto starts = [&](const char* with) {
        return word.size() > std::strlen(with) + 2 && SDL_strncasecmp(word.c_str(), with, std::strlen(with)) == 0;
    };
    for (const char c : word)
        if (c < 33 || c > 126) return {};
    if (starts("http://") || starts("https://")) return word;
    if (starts("www.")) return "https://" + word;
    return {};
}

}  // namespace

void Hud::into_chat(float& x, float& y) const {
    if (corner_ > 1) x = 12 + (x - 12) / kThumbChat, y = 12 + (y - 12) / kThumbChat;
}

std::string Hud::chat_text_at(float x, float y) const {
    into_chat(x, y);
    for (const auto* list : {&links_, &said_})
        for (const auto& [r, text] : *list)
            if (r.contains(x, y)) return text;
    return {};
}

Rect Hud::chat_line(const Rect& chat) const {
    const float tall = corner_ > 1 ? 46.0f : 34.0f;
    return {chat.x + 24, chat.y + chat.h - 16 - tall, chat.w - 48, tall};
}

Rect Hud::chat_rect(float width, float height) const {
    // under thumbs it hangs from the top left, and slides off that side
    if (corner_ > 1) return {16 + (chat_left_ - 0.02f) * (width - 24), 72, 600, 390};
    return {12 + chat_left_ * (width - 24), 12 + chat_top_ * (height - 24), 0.26f * (width - 24),
            (0.965f - chat_top_) * (height - 24)};
}

bool Hud::over_chat(float x, float y, float width, float height) const {
    if (chat_away_) return false;
    into_chat(x, y);
    // put away, only the button that brings it back is in the way
    if (chat_hidden_) return chat_button_at(x, y, width, height) == kShow;
    // its buttons stand outside the panel
    return chat_rect(width, height).grown(8, 8).contains(x, y) || chat_button_at(x, y, width, height) >= 0 || chat_drag_;
}

int Hud::chat_button_at(float x, float y, float width, float height) const {
    const Rect chat = chat_rect(width, height);
    for (int i = 0; i < kButtons && !chat_away_; ++i)
        if ((i != kShow || chat_hidden_) && button_rect(i, chat, width, height, corner_ > 1).contains(x, y)) return i;
    return -1;
}

int Hud::chat_mouse(float x, float y, float width, float height) {
    into_chat(x, y);
    const int now = chat_button_at(x, y, width, height);
    const bool entered = now >= 0 && now != chat_hover_;
    chat_hover_ = now;
    if (chat_drag_ && bar_.h > 0) {
        const float room = std::max(bar_.h - bar_tall_, 1.0f);
        const float at = std::clamp((y - bar_grip_ - bar_.y) / room, 0.0f, 1.0f);
        chat_back_ = int(std::lround((1 - at) * float(bar_over_)));
    }
    return entered ? 1 : 0;
}

Hud::Press Hud::chat_press(float x, float y, float width, float height, bool typing) {
    into_chat(x, y);
    chat_down_ = chat_button_at(x, y, width, height);
    if (chat_down_ >= 0) return Press::Button;
    if (typing && bar_.h > 0 && bar_.contains(x, y)) {
        const float top = bar_.y + (bar_.h - bar_tall_) * (1 - float(chat_back_) / float(std::max(bar_over_, 1)));
        bar_grip_ = y >= top && y < top + bar_tall_ ? y - top : bar_tall_ / 2;
        chat_drag_ = true;
        return Press::Bar;
    }
    for (const auto& [r, link] : links_)
        if (r.contains(x, y)) return pressed_link_ = link, Press::Link;
    // the box's LineEdit
    const Rect chat = chat_rect(width, height);
    if (chat_line(chat).contains(x, y)) return Press::Line;
    return Press::None;
}

bool Hud::chat_release(float x, float y, float width, float height) {
    into_chat(x, y);
    chat_drag_ = false;
    const int pressed = chat_down_;
    chat_down_ = -1;
    if (pressed < 0) return false;
    if (chat_button_at(x, y, width, height) != pressed) return true;
    if (pressed == kGlobal || pressed == kLocal) chat_local_ = pressed == kLocal, chat_back_ = 0;
    if (pressed == kExpand) chat_expand_ = !chat_expand_;
    if (pressed == kHide) chat_hidden_ = true;
    if (pressed == kShow) chat_hidden_ = false;
    return true;
}

void Hud::grow_chat(std::vector<Quad>& out, std::size_t from) const {
    const float at = 12 * scale_;
    for (std::size_t i = from; i < out.size(); ++i) {
        Quad& q = out[i];
        q.x = at + (q.x - at) * kThumbChat, q.y = at + (q.y - at) * kThumbChat;
        q.w *= kThumbChat, q.h *= kThumbChat, q.radius *= kThumbChat;
        q.border_top *= kThumbChat, q.border_bottom *= kThumbChat;
    }
}

void Hud::draw_chat(std::vector<Quad>& out, const HudState& state, float width, float height) {
    if (chat_away_) return;
    const std::size_t from = out.size();
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), c);
    };
    const Rect chat = chat_rect(width, height);
    // under thumbs a chat that is out stays solid: it was asked for
    const bool thumbs = corner_ > 1;
    const float words = thumbs ? 1.0f : state.chat_alpha, panel = thumbs ? 0.94f : state.panel_alpha * state.chat_alpha;
    float mouse_x = state.mouse_x, mouse_y = state.mouse_y;
    into_chat(mouse_x, mouse_y);

    // the panels go when nobody is talking
    box(chat.grown(8, 8), faded(kCream, panel), 32);
    box(chat, faded(kPanel, panel), 32);

    auto button = [&](int id, float alpha) {
        const Rect r = button_rect(id, chat, width, height, corner_ > 1);
        const bool down = chat_down_ == id && chat_hover_ == id, over = chat_hover_ == id && !down;
        // the channel not shown is modulated down
        const float dim = (id == kGlobal && chat_local_) || (id == kLocal && !chat_local_) ? 0.7f : 1.0f;
        auto tint = [&](Color c) { return Color{c.r * dim, c.g * dim, c.b * dim, c.a * alpha}; };
        box(over ? r.grown(3, 1) : r.grown(2, 0), tint(over ? kOlive : kGreen), 12);
        if (id == kGlobal || id == kLocal) {
            const std::string label = id == kGlobal ? "GLOBAL" : "LOCAL";
            write(label, r.x + (r.w - font_->width(label)) / 2, r.y + (r.h - font_->height()) / 2,
                  tint(down ? kPressedText : kButtonText));
            return;
        }
        const int arrow = id == kExpand ? (chat_expand_ ? 2 : 1) : id == kHide ? 3 : 4;
        Quad icon = box_quad(texture("Assets/Textures/UI/chat_arrow" + std::to_string(arrow) + ".png"),
                             {r.x + (r.w - 38) / 2, r.y + (r.h - 38) / 2, 38, 38}, scale_);
        icon.tint = tint({1, 1, 1, 1});
        out.push_back(icon);
    };
    for (int i = kGlobal; i <= kHide; ++i)
        if (i != kExpand || !thumbs) button(i, panel);
    if (chat_hidden_) button(kShow, 1);  // not a child of the chat: it never fades

    // the messages, each name is kept apart to be coloured
    struct Span { std::size_t at, size; std::string link; };
    struct Row { const ChatLine* from; std::string name, text; std::vector<Span> links{}; };
    const float line = font_->height() + 1, tall = chat.h - (thumbs ? 96 : 84);
    const int fits = std::max(int(tall / line), 1);
    auto wrap = [&](float wide) {
        std::vector<Row> rows;
        if (!state.chat) return rows;
        for (const ChatLine& m : *state.chat) {
            if (m.local != chat_local_) continue;
            if (rows.empty()) rows.push_back({&m, "", ""});  // every message starts with "\n"
            const std::string tag = m.local ? "[local] " : "";
            const std::string name = tag + (m.me ? "(" : "") + m.name;
            const std::string rest = m.me ? " " + m.text + ")" : m.name.empty() ? m.text : ": " + m.text;
            Row row{&m, name, ""};
            std::size_t at = 0;
            while (at < rest.size()) {
                std::size_t next = rest.find(' ', at + 1);
                if (next == std::string::npos) next = rest.size();
                std::string word = rest.substr(at, next - at);
                const std::string link = link_of(word.substr(std::min(word.find_first_not_of(' '), word.size())));
                if (font_->width(row.name + row.text + word) > wide && !(row.name + row.text).empty()) {
                    rows.push_back(row);
                    row = {&m, "", ""};
                    if (!word.empty() && word[0] == ' ') word.erase(0, 1);
                }
                while (font_->width(word) > wide && word.size() > 1) {
                    std::size_t n = word.size() - 1;
                    while (n > 1 && font_->width(word.substr(0, n)) > wide) --n;
                    rows.push_back({&m, row.name, row.text + word.substr(0, n), row.links});
                    if (!link.empty()) rows.back().links.push_back({row.text.size(), n, link});
                    row = {&m, "", ""};
                    word.erase(0, n);
                }
                if (!link.empty()) {
                    const std::size_t skip = std::min(word.find_first_not_of(' '), word.size());
                    row.links.push_back({row.text.size() + skip, word.size() - skip, link});
                }
                row.text += word;
                at = next;
            }
            rows.push_back(row);
        }
        return rows;
    };
    // scroll_active only while typing: else no bar, and the newest is followed
    std::vector<Row> rows = wrap(chat.w - 24);
    const bool bar = state.typing && int(rows.size()) > fits;
    if (bar) rows = wrap(chat.w - 36);
    const int over = std::max(int(rows.size()) - fits, 0);
    chat_back_ = state.typing ? std::clamp(chat_back_, 0, over) : 0;
    const int first = over - chat_back_;
    bar_ = {};
    if (bar) {
        bar_ = {chat.x + chat.w - 24, chat.y + 24, 12, tall};
        bar_tall_ = std::max(tall * float(fits) / float(rows.size()), 24.0f);
        bar_over_ = over;
        const bool lit = chat_drag_ || bar_.contains(mouse_x, mouse_y);
        box(bar_, faded(rgb(0.0627451f, 0.109804f, 0.192157f), words), 4);
        box({bar_.x, bar_.y + (tall - bar_tall_) * float(first) / float(over), 12, bar_tall_},
            faded(lit ? kOlive : kGreen, words), lit ? 6 : 4);
    }
    float y = chat.y + 24;
    links_.clear(), said_.clear();
    for (std::size_t i = std::size_t(first); i < std::size_t(std::min(first + fits, int(rows.size()))); ++i, y += line) {
        const Row& row = rows[i];
        float x = chat.x + 12;
        if (!row.name.empty()) {
            const std::string tag = row.from->local ? "[local] " : "";
            if (!tag.empty()) write(tag, x, y, faded(rgb(0.643f, 0.459f, 0.416f), words));
            x += tag.empty() ? 0 : font_->width(tag);
            const std::string name = row.name.substr(tag.size());
            write(name, x, y, faded(row.from->color, words));
            x += font_->width(name);
        }
        write(row.text, x, y, faded(row.from->tinted ? row.from->color : kButtonText, words));
        const ChatLine& m = *row.from;
        said_.emplace_back(Rect{chat.x + 12, y, chat.w - 36, line}, m.name.empty() ? m.text : m.name + ": " + m.text);
        for (const Span& span : row.links) {  // blue and underlined, over the words
            const std::string part = row.text.substr(span.at, span.size);
            const float from = x + font_->width(row.text.substr(0, span.at)), wide = font_->width(part);
            const Rect r{from, y, wide, line};
            const Color ink = r.contains(mouse_x, mouse_y) ? rgb(0.62f, 0.85f, 1) : rgb(0.12f, 0.28f, 0.62f);
            write(part, from, y, faded(ink, words));
            box({from, y + line - 4, wide, 2}, faded(ink, words), 0);
            links_.emplace_back(r, span.link);
        }
    }

    // the line: text from the very left of it, the caret blinking every 0.4 s
    const Rect entry = chat_line(chat);
    box(entry, lined(0.737255f, 0.580392f, 0.376471f, words), 16);
    const float ty = entry.y + (entry.h - font_->height()) / 2;
    if (!state.typing) {
        write(thumbs ? "Tap here to type..." : "ENTER to begin typing...", entry.x, ty, lined(0.835294f, 0.666667f, 0.45098f, 0.9f * words));
        if (thumbs) grow_chat(out, from);
        return;
    }
    std::string shown = state.typed;  // scrolled to keep the caret in
    while (!shown.empty() && font_->width(shown) > entry.w - 4) shown.erase(0, 1);
    if (shown.empty()) write("Type to chat!", entry.x, ty, lined(0.415686f, 0.266667f, 0.12549f, 0.9f * words));
    else write(shown, entry.x, ty, lined(0.415686f, 0.266667f, 0.12549f, words));
    if (std::fmod(clock_, 0.8f) < 0.4f)
        box({entry.x + (shown.empty() ? 0 : font_->width(shown)), ty, 2, font_->height()},
            lined(0.0627451f, 0.109804f, 0.192157f, words), 0);
    if (corner_ > 1) grow_chat(out, from);
}

}  // namespace chicago
