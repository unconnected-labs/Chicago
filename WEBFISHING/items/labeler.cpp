#include "items/labeler.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {

constexpr int kNameLength = 28;  // the LineEdit's max_length

Rect body_of(float w, float h) { return {0.35f * w, 0.42f * h, 0.3f * w, 0.16f * h}; }
Rect grid_of(float w, float h) { return {0.2f * w, 0.2f * h, 0.6f * w, 0.6f * h}; }
int grid_rows(float w, float h) { return std::max(int((grid_of(w, h).h - 160 + 24) / 114), 1); }

const Variant* entry_of(const Variant& player, std::int64_t ref) {
    if (const Variant* inventory = player.find("inventory"))
        for (const Variant& e : inventory->items())
            if (const Variant* r = e.find("ref"); r && r->as_int() == ref) return &e;
    return nullptr;
}

// item_select.gd with ignore_specified off: whatever may be renamed
std::vector<std::int64_t> nameable(const Variant& player, const GameData& game) {
    std::vector<std::int64_t> out;
    if (const Variant* inventory = player.find("inventory"))
        for (const Variant& e : inventory->items()) {
            const Variant *id = e.find("id"), *ref = e.find("ref");
            const auto found = id ? game.items.find(id->as_string()) : game.items.end();
            if (ref && found != game.items.end() && !found->second.unrenamable) out.push_back(ref->as_int());
        }
    return out;
}

}  // namespace

Labeler::Labeler(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {}

void Labeler::open() {
    page_ = Page::Main, chosen_ = marked_ = 0, scroll_ = 0;
    text_.clear(), typing_ = false;
}

TextureId Labeler::texture(const std::string& path) {
    auto found = textures_.find(path);
    if (found == textures_.end()) found = textures_.emplace(path, renderer_.load_png(game_ + path)).first;
    return found->second;
}

// placed as hand_laber_menu.tscn and item_select.tscn anchor them
std::vector<Labeler::Button> Labeler::buttons(const Variant& player, const GameData& game, float width,
                                              float height) const {
    std::vector<Button> out;
    if (page_ == Page::Main) {
        const Rect b = body_of(width, height);
        auto part = [&](const char* kind, float left, float top, float right, float bottom) {
            out.push_back({kind, 0, {b.x + left * b.w, b.y + top * b.h, (right - left) * b.w, (bottom - top) * b.h}});
        };
        part("name", 0.4045f, 0.3356f, 0.9236f, 0.6539f);
        part("choose", 0.109375f, 0.6944f, 0.3559f, 0.8912f);
        part("rename", 0.5972f, 0.6945f, 0.9201f, 0.8912f);
        part("close", 0.9653f, -0.0753f, 1.0243f, 0.1215f);
    } else if (page_ == Page::Pick) {
        const Rect box = grid_of(width, height);
        const std::vector<std::int64_t> refs = nameable(player, game);
        for (int at = 0; at < 10 * grid_rows(width, height) && scroll_ * 10 + at < int(refs.size()); ++at)
            out.push_back({"item", refs[std::size_t(scroll_ * 10 + at)],
                           {box.x + 24 + float(at % 10) * 114 * (box.w - 48) / 1116, box.y + 76 + float(at / 10) * 114,
                            90, 90}});
        const float y = box.y + 0.937f * box.h - 30, h = 0.028f * box.h + 34;
        out.push_back({"cancel", 0, {box.x + box.w / 2 - 144, y, 128, h}});
        out.push_back({"confirm", 0, {box.x + box.w / 2 + 16, y, 128, h}});
    }
    return out;
}

bool Labeler::center(const std::string& kind, const Variant& player, const GameData& game, float width, float height,
                     float& x, float& y) const {
    for (const Button& b : buttons(player, game, width, height))
        if (b.kind == kind) {
            x = b.rect.x + b.rect.w / 2, y = b.rect.y + b.rect.h / 2;
            return true;
        }
    return false;
}

Labeler::Result Labeler::event(const SDL_Event& event, float x, float y, Variant& player, const GameData& game,
                               float width, float height) {
    Result result;
    if (page_ == Page::Shut) return result;
    if (event.type == SDL_EVENT_TEXT_INPUT && typing_ && page_ == Page::Main) {
        // counted in characters, not bytes
        auto length = [](const std::string& s) {
            return std::count_if(s.begin(), s.end(), [](char c) { return (c & 0xC0) != 0x80; });
        };
        for (const char* c = event.text.text; *c;) {
            int n = 1;
            while ((c[n] & 0xC0) == 0x80) ++n;
            if (length(text_) < kNameLength && static_cast<unsigned char>(*c) >= 32) text_.append(c, std::size_t(n));
            c += n;
        }
    } else if (event.type == SDL_EVENT_KEY_DOWN) {
        if (event.key.key == SDLK_ESCAPE) page_ = page_ == Page::Pick ? Page::Main : Page::Shut;
        else if (event.key.key == SDLK_BACKSPACE && typing_ && !text_.empty()) {
            while (!text_.empty() && (text_.back() & 0xC0) == 0x80) text_.pop_back();
            if (!text_.empty()) text_.pop_back();
        }
    } else if (event.type == SDL_EVENT_MOUSE_WHEEL && page_ == Page::Pick) {
        const int rows = (int(nameable(player, game).size()) + 9) / 10;
        scroll_ = std::clamp(scroll_ - (event.wheel.y > 0 ? 1 : -1), 0, std::max(rows - grid_rows(width, height), 0));
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
        typing_ = false;
        for (const Button& b : buttons(player, game, width, height)) {
            if (!b.rect.contains(x, y)) continue;
            if (b.kind == "name") typing_ = true;
            else if (b.kind == "close") page_ = Page::Shut;
            else if (b.kind == "choose") page_ = Page::Pick, marked_ = 0, scroll_ = 0;
            else if (b.kind == "item") {
                // one at most: a second pick waits for the first to be let go
                if (marked_ == b.ref) marked_ = 0;
                else if (marked_ == 0) marked_ = b.ref;
            } else if (b.kind == "cancel") page_ = Page::Main;
            else if (b.kind == "confirm" && marked_ != 0) chosen_ = marked_, page_ = Page::Main;
            else if (b.kind == "rename" && chosen_ != 0) {
                if (Variant* inventory = player.find("inventory"))
                    for (Variant& e : inventory->items())
                        if (const Variant* r = e.find("ref"); r && r->as_int() == chosen_)
                            e.set("custom_name", Variant(text_));
                result.named = true;
                page_ = Page::Shut;
            }
            break;
        }
    }
    return result;
}

void Labeler::draw(std::vector<Quad>& out, const Variant& player, const GameData& game, float mouse_x, float mouse_y,
                   float width, float height, float scale) {
    if (page_ == Page::Shut) return;
    if (scale != scale_) scale_ = scale, font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto image = [&](const std::string& path, Rect r) { out.push_back(box_quad(texture(path), r, scale_)); };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), c);
    };
    const bool held = pointer_down();
    auto button = [&](Rect r, const std::string& label, bool disabled = false) {
        const bool over = !disabled && r.contains(mouse_x, mouse_y), lit = over && !held;
        box(r.grown(lit ? 3 : 2, lit ? 1 : 0), disabled ? kBrown : lit ? kOlive : kGreen, 12);
        write(label, r.x + (r.w - font_->width(label)) / 2, r.y + (r.h - font_->height()) / 2,
              disabled || (over && held) ? kTan : kCream);
    };
    // an inventory_item: the thing's pic in a round cream tile
    auto tile = [&](Rect r, std::int64_t ref, bool chosen) {
        const bool over = r.contains(mouse_x, mouse_y);
        if (chosen) box(r.grown(4, 4), kGreen, 40);
        box(r, over ? kTan : kCream, 32);
        box(r.inset(3), kCream, 29);
        const Variant* entry = entry_of(player, ref);
        const Variant* id = entry ? entry->find("id") : nullptr;
        const auto item = id ? game.items.find(id->as_string()) : game.items.end();
        if (item != game.items.end() && !item->second.icon.empty()) image(item->second.icon, r.inset(9));
    };
    box({0, 0, width, height}, {kInk.r, kInk.g, kInk.b, 0.431373f}, 0);

    if (page_ == Page::Main) {
        const Rect b = body_of(width, height);
        box(b, kCream, 32);
        const Rect in = b.inset(12);
        box(in, kTan, 32);
        write("Hand Labeler", in.x + 0.406f * in.w, in.y + 0.121f * in.h, kGreen);
        tile({b.x + 0.149f * b.w, b.y + 0.1267f * b.h, 0.157f * b.w, 0.521f * b.h}, chosen_, false);
        for (const Button& at : buttons(player, game, width, height)) {
            if (at.kind == "name") {
                box(at.rect, {0.737255f, 0.580392f, 0.376471f, 1}, 16);
                const float ty = at.rect.y + (at.rect.h - font_->height()) / 2;
                if (text_.empty()) write("New Name Here", at.rect.x + 4, ty, {kBrown.r, kBrown.g, kBrown.b, 0.6f});
                write(text_ + (typing_ && (SDL_GetTicks() / 650) % 2 == 0 ? "|" : ""), at.rect.x + 4, ty, kBrown);
            } else {
                if (at.kind == "close" && thumbs_) close_button(out, at.rect.grown(16, 16), scale_, false);
                else button(at.rect, at.kind == "choose" ? "Choose Item" : at.kind == "rename" ? "Name Item" : "x");
            }
        }
        // the labeler itself, over everything, shifted as the scene has it
        out.push_back(box_quad(texture("Assets/Textures/UI/HandLabeler/handlabelerbg.png"), {40, 58, width, height},
                               scale_));
    } else {
        const Rect g = grid_of(width, height);
        box(g, kCream, 32);
        const std::string head = std::string("SELECT ITEMS (") + (marked_ ? "1" : "0") + "/1)";
        write(head, g.x + (g.w - font_->width(head)) / 2, g.y + 17, kGreen);
        box({g.x + 12, g.y + 64, g.w - 24, g.h - 148}, kTan, 32);
        std::string tip;
        for (const Button& at : buttons(player, game, width, height)) {
            if (at.kind == "item") {
                tile(at.rect, at.ref, at.ref == marked_);
                if (const Variant* e = entry_of(player, at.ref); e && at.rect.contains(mouse_x, mouse_y))
                    if (const Variant* id = e->find("id"))
                        if (const auto item = game.items.find(id->as_string()); item != game.items.end())
                            tip = item->second.name;
            } else {
                button(at.rect, at.kind == "cancel" ? "CANCEL" : "CONFIRM", at.kind == "confirm" && !marked_);
            }
        }
        if (!tip.empty()) {
            box({mouse_x + 16, mouse_y + 16, font_->width(tip) + 24, 40}, kCream, 16);
            write(tip, mouse_x + 28, mouse_y + 36 - font_->height() / 2, kBrown);
        }
    }
}

}  // namespace chicago
