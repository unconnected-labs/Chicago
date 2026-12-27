// the HUD: hotbar, chat, notes, status boxes and dialogue
#include "hud/game_ui_internal.hpp"

namespace chicago {

// --- HUD ----------------------------------------------------------------

Hud::Hud(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {}

TextureId Hud::texture(const std::string& path) {
    auto found = textures_.find(path);
    if (found == textures_.end()) found = textures_.emplace(path, renderer_.load_png(game_ + path)).first;
    return found->second;
}

void Hud::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
}

void Hud::step(bool prompting) {
    chat_top_ += ((chat_expand_ ? 0.2f : 0.66f) - chat_top_) * 0.2f;
    chat_left_ += ((chat_hidden_ ? -0.52f : 0.02f) - chat_left_) * 0.2f;
    clock_ += 1.0f / 60;
    bounce_ += 1.0f / 60;
    if (prompting) cloud_ = std::min(cloud_ + 2, 28);
    else cloud_ = std::max(std::min(cloud_, 28) - 2, 0);
}

namespace {

// where the top-right buttons sit: backpack, tacklebox, props, emotes, camera
std::array<Rect, 5> menu_buttons(float width) {
    return {Rect{width - 79, 15, 64, 64}, Rect{width - 119, 11, 34, 34}, Rect{width - 120, 54, 34, 34},
            Rect{width - 88, 86, 34, 34}, Rect{width - 45, 85, 34, 34}};
}

// under thumbs the bait's count sits just below the hotbar
Rect bait_under(float width, float height) { return {width / 2 - 66, height - 64, 132, 54}; }

// `apart`: from one slot's left to the next's, 82 in the orignal
Rect hotbar_slot(int i, float width, float height, float apart) {
    return {width / 2 - 36 + float(i - 2) * apart, 12 + 0.9f * (height - 24), 72, 72};
}

}  // namespace

int Hud::slot_at(float x, float y, float width, float height) const {
    x = width / 2 + (x - width / 2) / hotbar_scale_, y = height + (y - height) / hotbar_scale_;
    for (int i = 0; i < 5; ++i)
        if (hotbar_slot(i, width, height, hotbar_scale_ > 1 ? 98.0f : 82.0f).contains(x, y)) return i;
    return -1;
}

Hud::Click Hud::click(float x, float y, float width, float height, int& slot) {
    if (const int at = slot_at(x, y, width, height); at >= 0) {
        slot = at;
        return Click::Slot;
    }
    if (corner_ > 1 && bait_under(width, height).grown(20, 8).contains(x, y)) {
        slot = 1;  // as the tacklebox
        return Click::Menu;
    }
    x = width + (x - width) / corner_, y /= corner_;
    const std::array<Rect, 5> buttons = menu_buttons(width);
    for (int i = 0; i < 5; ++i)
        if (buttons[std::size_t(i)].contains(x, y)) {
            slot = i;
            return Click::Menu;
        }
    return Click::None;
}

void Hud::draw(std::vector<Quad>& out, const HudState& state, const Variant& player, const GameData& game,
               float width, float height) {
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto image = [&](const std::string& path, Rect r) { out.push_back(box_quad(texture(path), r, scale_)); };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), c);
    };
    auto centred = [&](const std::string& s, Rect r, Color c) {
        write(s, r.x + (r.w - font_->width(s)) / 2, r.y + (r.h - font_->height()) / 2, c);
    };

    // pop-up notes slide in from the left, stay three seconds and leave
    const bool thumbs = corner_ > 1;
    const std::size_t notes_from = out.size();
    float note_y = 43.2f;
    for (const auto& [s, left, bad] : state.notes) {
        const float age = kNoteTime - left;
        const float out_by = age < 0.3f ? 1 - age / 0.3f : age > 3.0f ? (age - 3.0f) / 0.3f : 0;
        const float gone = std::clamp(out_by * out_by * (3 - 2 * out_by), 0.0f, 1.0f);
        const bool middle = thumbs && !chat_hidden_;
        const float x = middle ? (width - font_->width(s)) / 2 : 38.4f - 600 * gone;
        const float y = middle ? note_y - 24 - 300 * gone + (state.notes_lower ? 90.0f : 0.0f)
                               : thumbs ? note_y + 36 : note_y;
        box({x - 12, y, font_->width(s) + 24, 34}, bad ? rgb(0.67451f, 0, 0.160784f) : kGreen, 17);
        write(s, x, y + (34 - font_->height()) / 2, kCream);
        note_y += 44;
    }
    for (std::size_t i = notes_from; thumbs && i < out.size(); ++i) {
        Quad& q = out[i];
        const float cx = (chat_hidden_ ? 12 : width / 2) * scale_;
        q.x = cx + (q.x - cx) * 1.35f, q.y *= 1.35f, q.w *= 1.35f, q.h *= 1.35f, q.radius *= 1.35f;
    }
    if (state.hidden) return;
    // scales what was drawn since `from` about a point, given in units
    auto magnify = [&](std::size_t from, float at_x, float at_y, float by) {
        for (std::size_t i = from; by != 1 && i < out.size(); ++i) {
            Quad& q = out[i];
            q.x = at_x * scale_ + (q.x - at_x * scale_) * by, q.y = at_y * scale_ + (q.y - at_y * scale_) * by;
            q.w *= by, q.h *= by, q.radius *= by, q.border_top *= by, q.border_bottom *= by;
        }
    };

    constexpr const char* kIcons[]{"ui_buttons_alt1", "ui_buttons_alt4", "ui_buttons_alt2", "ui_buttons_alt3",
                                   "cameraicon"};
    const std::array<Rect, 5> buttons = menu_buttons(width);
    const std::size_t corner_from = out.size();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        box(buttons[i].grown(2, 2), kCream, 32);
        image(std::string("Assets/Textures/UI/") + kIcons[i] + ".png", buttons[i]);
    }
    magnify(corner_from, width, 0, corner_);

    // static_effects: a column down the left, from 0.18 of the screen
    const float fx = 12, fy = 12 + 0.18f * (height - 24);  // inside main/in_game
    for (std::size_t i = 0; i < state.effects.size(); ++i) {
        const HudState::Effect& e = state.effects[i];
        const float alpha = e.fading ? std::sin(float(SDL_GetTicks()) * 0.003f) * 0.35f + 0.5f : 1.0f;
        const Rect r{fx, fy + float(i) * 88, 72, 72};
        Color fill = kGreen;  // the style has a border colour but no border
        fill.a = alpha;
        box(r.grown(2, 2), fill, 12);
        Quad icon = box_quad(texture(e.icon == -2 ? std::string("engine/assets/items/lantern.png")
                               : e.icon < 0 ? std::string("engine/assets/items/flashlight.png")
                                               : "Assets/Textures/UI/effect_icons" + std::to_string(e.icon) + ".png"), r, scale_);
        icon.tint.a = alpha;
        out.push_back(icon);
    }
    for (std::size_t i = 0; i < state.effects.size(); ++i) {
        const HudState::Effect& e = state.effects[i];
        if (Rect{fx, fy + float(i) * 88, 72, 72}.contains(state.mouse_x, state.mouse_y))
            draw_tooltip(out, *font_, e.name, std::string(e.what) + "\n" + std::to_string(e.minutes) + " min",
                         state.mouse_x, state.mouse_y, width, height, scale_);
    }

    // the hotbar: what each slot holds, the one in hand full size
    const Variant* hotbar = player.find("hotbar");
    const Variant* inventory = player.find("inventory");
    const Variant* hovered = nullptr;  // the slot's entry under the mouse
    const std::size_t bar_from = out.size();
    for (int i = 0; i < 5; ++i) {
        std::int64_t ref = 0;
        if (hotbar)
            for (const auto& [key, value] : hotbar->pairs())
                if (key.as_int() == i) ref = value.as_int();
        std::string icon;
        std::int64_t quality = 0, stack = 0;
        if (inventory)
            for (const Variant& entry : inventory->items()) {
                const Variant *own = entry.find("ref"), *id = entry.find("id");
                if (!own || own->as_int() != ref || !id) continue;
                const auto found = game.items.find(id->as_string());
                if (found != game.items.end()) icon = found->second.icon;
                if (const Variant* count = entry.find("count")) stack = count->as_int();
                if (const Variant* q = entry.find("quality")) quality = q->as_int();
                if (slot_at(state.mouse_x, state.mouse_y, width, height) == i) hovered = &entry;
            }
        const bool held = i == state.equipped;
        const Rect slot = hotbar_slot(i, width, height, hotbar_scale_ > 1 ? 98.0f : 82.0f);
        const float size = held ? 1.0f : 0.8f;
        auto part = [&](float x, float y, float w, float h) {
            return Rect{slot.x + 45 * (1 - size) + x * size, slot.y + 45 * (1 - size) + y * size, w * size, h * size};
        };
        box(part(-2, -2, 76, 76), kCream, 32 * size);
        if (held) {
            box(part(-4, -4, 80, 80), kGreen, 32);
            box(part(0, 0, 72, 72), kCream, 28);
        } else if (quality > 0) {
            box(part(-3, -3, 78, 78), kQualityColors[std::min<std::int64_t>(quality, 5)], 32 * size);
            box(part(1, 1, 70, 70), kCream, 28 * size);
        }
        if (!icon.empty()) image(icon, part(6, 6, 60, 60));
        if (stack > 1) {
            // stack_count: bottom right, outlined in cream
            const std::string text = "x" + std::to_string(stack);
            const Rect corner = part(74, 80, 0, 0);
            const float tx = corner.x - font_->width(text), ty = corner.y - font_->height();
            for (int dx = -2; dx <= 2; dx += 2)
                for (int dy = -2; dy <= 2; dy += 2)
                    if (dx || dy) write(text, tx + float(dx), ty + float(dy), kCream);
            write(text, tx, ty, kInk);
        }
        // inventory_item.tscn "locked": the star of a favourite, bottom left
        if (const Variant* locked = player.find("locked_refs"); locked && ref != 0 && !icon.empty())
            for (const Variant& v : locked->items())
                if (v.as_int() == ref) image("Assets/Textures/UI/item_star.png", part(-12, 45, 38, 38));
        const Rect badge = part(50, -16, 34, 32);
        box(badge, kGreen, 17 * size);
        centred(std::to_string(i + 1), badge, kCream);
    }
    magnify(bar_from, width / 2, height, hotbar_scale_);

    // item_help, above the bait: what clicking does with the thing in hand
    if (!state.help.empty()) {
        constexpr float kRight = 1903.0f / 1920;
        const float right = width * kRight, y = height * 0.896f;
        image("Assets/Textures/UI/small_m1.png", {right - 28, y, 28, 28});
        write(state.help, right - 36 - font_->width(state.help), y, rgb(1, 0.933333f, 0.835294f, 0.482353f));
    }

    // Bait
    {
        const Variant* selected = player.find("bait_selected");
        const std::string bait = selected ? selected->as_string() : "";
        const Variant* stock = player.find("bait_inv");
        const Variant* left = stock && !bait.empty() ? stock->find(bait) : nullptr;
        const char* number = "1";
        for (const BaitIcon& b : kBaitIcons)
            if (bait == b.id) number = b.icon;
        const Rect pill{width - 124, height - 76, 106, 46};
        const std::size_t bait_from = out.size();
        // bait_showcase.tscn "update": what is in the badge dips and comes back
        const std::string showing = bait + " " + std::to_string(left ? left->as_int() : 0);
        if (showing != bait_shown_) bounce_ = bait_shown_.empty() ? 1.0f : 0.0f, bait_shown_ = showing;
        const float dip = 8 * std::max(0.0f, bounce_ < 0.05f ? bounce_ / 0.05f : 1 - (bounce_ - 0.05f) / 0.3f);
        box(pill, kGreen, 23);
        // only a rod takes bait: with anything else in hand, the cross
        bool rod = false;
        if (inventory)
            for (const auto& [key, value] : hotbar ? hotbar->pairs() : Variant::Pairs{})
                if (key.as_int() == state.equipped)
                    for (const Variant& entry : inventory->items()) {
                        const Variant *own = entry.find("ref"), *id = entry.find("id");
                        rod = rod || (own && id && own->as_int() == value.as_int() &&
                                      id->as_string().rfind("fishing_rod", 0) == 0);
                    }
        image(std::string("Assets/Textures/UI/bait_icons") + (rod ? number : "1") + ".png",
              {pill.x + (rod ? 11 : 32), pill.y + 2 + dip, 42, 42});
        if (rod)
            write("x" + std::to_string(left ? left->as_int() : 0), pill.x + 61, pill.y + dip + (46 - font_->height()) / 2,
                  kCream);
        if (thumbs) {
            const Rect to = bait_under(width, height);
            const float by = to.w / pill.w;
            for (std::size_t i = bait_from; i < out.size(); ++i) {
                Quad& q = out[i];
                q.x = to.x * scale_ + (q.x - pill.x * scale_) * by, q.y = to.y * scale_ + (q.y - pill.y * scale_) * by;
                q.w *= by, q.h *= by, q.radius *= by;
            }
        }
    }

    draw_chat(out, state, width, height);

    // the interact cloud bobs up from the bottom of the screen
    if (cloud_ > 0) {
        const int frame = cloud_ / 7 > 3 ? 3 + int(std::ceil(std::sin(clock_ * 10))) : cloud_ / 7;
        const float w = width - 24, h = height - 24 + 12 + std::sin(clock_ * 2) * 12;
        const float fit = std::min(w / 1920, h / 1080);
        const float lift = state.touch ? 140.0f : 0.0f;  // over the hotbar
        image("Assets/Textures/UI/cloud" + std::to_string(std::clamp(frame + 1, 1, 5)) + ".png",
              {12 + (w - 1920 * fit) / 2, 12 + (h - 1080 * fit) / 2 - lift, 1920 * fit, 1080 * fit});
        if (frame >= 3 && !state.prompt.empty())
            centred(state.touch ? state.prompt : "[E] " + state.prompt, {12 + 0.2f * w, 12 + 0.76f * h - lift, 0.6f * w, 0.04f * h}, kGreen);
    }

    // inventory_item.tscn's tooltip_node, on the hotbar's own items
    if (hovered)
        if (const Variant* id = hovered->find("id"))
            if (const auto found = game.items.find(id->as_string()); found != game.items.end()) {
                const GameData::Item& item = found->second;
                const Variant *size_v = hovered->find("size"), *q = hovered->find("quality"), *ref = hovered->find("ref");
                const Variant* locked = player.find("locked_refs");
                bool favourite = false;
                if (locked && ref)
                    for (const Variant& v : locked->items()) favourite |= v.as_int() == ref->as_int();
                std::string body = item.description + "\n" + (favourite ? "(Right-Click to unfavorite item.)"
                                                                        : "(Right-Click to favorite item.)");
                const double size = size_v ? size_v->as_real() : 0;
                const std::string name = item_label(*hovered, item.name, item.uses_size, item.average_size);
                if (item.uses_size) {
                    char text[32];
                    std::snprintf(text, sizeof text, size < 100 ? "%g cm" : "%g m", size < 100 ? size : size / 100);
                    body += std::string("\n") + text;
                }
                draw_tooltip(out, *font_, name, body, state.mouse_x, state.mouse_y, width, height, scale_,
                             item.can_be_sold ? "Worth $" + std::to_string(item_worth(game, *hovered)) : std::string(),
                             q ? int(q->as_int()) : 0, texture("Assets/Textures/UI/stars.png"));
            }
}

void Hud::dialogue(std::vector<Quad>& out, const std::vector<std::pair<std::string, Color>>& runs, int shown,
                   float width, float height) {
    const Rect panel{12 + 0.2f * (width - 24), 12 + 0.75f * (height - 24), 0.6f * (width - 24),
                     0.15f * (height - 24)};
    out.push_back(box_quad(panel, scale_, kCream, 32));
    // the "catch!" tab, tilted
    Quad tab = box_quad(Rect{panel.x - 110, panel.y - 49, 215, 76}, scale_, kGreen, 32);
    tab.angle = -2.7f * kDegrees;
    out.push_back(tab);
    font_->draw(out, "catch!", std::round((panel.x - 2 - font_->width("catch!") / 2) * scale_),
                std::round((panel.y - 11 - font_->height() / 2) * scale_), kCream);
    float x = 0, y = panel.y + 24;
    const float left = panel.x + 24, wide = panel.w - 48, row = font_->height() + 1;
    for (const auto& [text, color] : runs) {
        std::size_t at = 0;
        while (at < text.size() && shown > 0) {
            if (text[at] == '\n') {
                x = 0, y += row, ++at, --shown;
                continue;
            }
            if (text[at] == '\x01') {  // stars.png, one a quality grade
                if (x + 16 > wide) x = 0, y += row;
                out.push_back(box_quad(texture("Assets/Textures/UI/stars.png"),
                                       {left + x, y + (font_->height() - 16) / 2, 16, 16}, scale_));
                x += 16, ++at, --shown;
                continue;
            }
            std::size_t end = text.find_first_of(" \n\x01", at);
            end = end == std::string::npos ? text.size() : text[end] == ' ' ? end + 1 : end;
            std::string word = text.substr(at, end - at);
            if (x > 0 && x + font_->width(word) > wide) x = 0, y += row;
            const float advance = font_->width(word);
            if (int(word.size()) > shown) word.resize(std::size_t(shown));
            font_->draw(out, word, std::round((left + x) * scale_), std::round(y * scale_), color);
            shown -= int(end - at);
            x += advance;
            at = end;
        }
    }
}

}  // namespace chicago
