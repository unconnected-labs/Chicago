#include "hud/backpack.hpp"
#include "hud/game_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "fishing/fishing.hpp"

namespace chicago {
namespace {

constexpr Color kOliveGreen = rgb(0.611765f, 0.568627f, 0.290196f);
constexpr const char* kTabIcons[]{"badges1", "badges2", "badges4", "badges5", "badges6"};
// the colours of the journal's progress bars, one a quality
constexpr Color kQualityShade[]{{0.353f, 0.459f, 0.353f, 1}, {0.835f, 0.667f, 0.451f, 1}, {0.643f, 0.616f, 0.612f, 1},
                                {0, 0.522f, 0.514f, 1},      {0.902f, 0.616f, 0, 1},       {0.804f, 0.016f, 0.384f, 1}};
struct Tip { const char *act, *head, *body; };
constexpr Tip kPlayerTips[]{
    {"mute", "Mute Player", "Prevent seeing messages and hearing this player."},
    {"block", "Block Player", "Fully block all communications with this player, and hide their avatar. "},
    {"steam", "Steam Account", "Visit this player's steam account."},
    {"kick", "Kick Player", "Kicks the player from the current lobby. They can attempt to join again afterwards."},
    {"ban", "Ban Player", "Bans this player, kicking them from the lobby and not allowing them to attempt to return."},
    {"accept", "Accept Player", "Accept this player into the lobby."},
    {"deny", "Deny Player", "Deny this player from joining, and prevent them from sending any further join requests."},
    {"unban", "Un-Ban Player", "Unbans this player from lobby, allowing them to attempt to join once more."},
    {"unblock", "Un-Block Player", "Unblocks this player, allowing you to see and hear them again."}};
constexpr const char* kTabNames[]{"inventory", "journal", "outfit", "inbox", "players"};
constexpr float kIconOffset[]{26, 3, -14, 1, 23};
constexpr float kSide = 340;  // the menu's column beside the players, under thumbs

// the menu fills "main", which has a margin of 12
struct Frame { Rect main, panel, tabs; };
Frame frame(float width, float height) {
    const Rect m{12, 12, width - 24, height - 24};
    const Rect panel{m.x + 0.2f * m.w, m.y + 0.3f * m.h, 0.6f * m.w, 0.6f * m.h};
    return {m, panel, panel.inset(12)};
}

Rect part(const Rect& r, float left, float top, float right, float bottom) {
    return {r.x + left * r.w, r.y + top * r.h, (right - left) * r.w, (bottom - top) * r.h};
}

std::string text_of(const Variant* v) { return v && v->type() == Variant::kString ? v->as_string() : std::string(); }

const Variant* entry_of(const Variant& player, std::int64_t ref) {
    if (const Variant* inventory = player.find("inventory"))
        for (const Variant& e : inventory->items())
            if (const Variant* own = e.find("ref"); own && own->as_int() == ref) return &e;
    return nullptr;
}

// the scrollbar at the right of what scrolls (main.tres VScrollBar)
Rect bar_of(const Rect& view) { return {view.x + view.w - 12, view.y, 12, view.h}; }

void clip_from(std::vector<Quad>& out, std::size_t first, const Rect& r, float scale) {
    if (r.w <= 0) return;
    for (std::size_t i = first; i < out.size(); ++i)
        out[i].clip_x = r.x * scale, out[i].clip_y = r.y * scale, out[i].clip_w = r.w * scale, out[i].clip_h = r.h * scale;
}

struct Section { const char *category, *title; };
struct Voice { const char *key, *name; double lo, hi, step, usual; };
constexpr Voice kVoice[]{{"voice_pitch", "Voice Pitch", 0.7, 2.5, 0.1, 1.5}, {"voice_speed", "Voice Speed", 1, 12, 1, 5}};
const std::map<std::string, std::vector<Section>> kWardrobe{
    {"body", {{"species", "species"}, {"pattern", "pattern"}, {"primary_color", "primary color"},
              {"secondary_color", "secondary color"}, {"tail", "tail"}}},
    {"face", {{"eye", "eyes"}, {"nose", "nose"}, {"mouth", "mouth"}}},
    {"clothes", {{"hat", "hat"}, {"undershirt", "undershirt"}, {"overshirt", "overshirt"}, {"legs", "legs"},
                 {"accessory", "accessory"}}},
    {"misc", {{"title", "title"}, {"bobber", "bobber"}}},
};

std::string size_text(float size) {
    char out[32];
    std::snprintf(out, sizeof out, "%g", std::round(double(size) * 100) / 100);
    return out;
}

std::vector<std::string> wrapped(const Font& font, const std::string& text, float width) {
    std::vector<std::string> lines{""};
    std::string word;
    auto flush = [&] {
        if (word.empty()) return;
        const std::string longer = lines.back().empty() ? word : lines.back() + " " + word;
        if (!lines.back().empty() && font.width(longer) > width) lines.push_back(word);
        else lines.back() = longer;
        while (lines.back().size() > 1 && font.width(lines.back()) > width) {  // a word wider than the box
            std::size_t fit = lines.back().size() - 1;
            while (fit > 1 && font.width(lines.back().substr(0, fit)) > width) --fit;
            const std::string rest = lines.back().substr(fit);
            lines.back().resize(fit);
            lines.push_back(rest);
        }
        word.clear();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const bool escaped = text[i] == '\\' && i + 1 < text.size() && text[i + 1] == 'n';
        if (text[i] == ' ') flush();
        else if (text[i] == '\n' || escaped) flush(), lines.emplace_back(), i += escaped;
        else word += text[i];
    }
    flush();
    return lines;
}

}  // namespace

Backpack::Backpack(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {
    art_.preload(renderer_, game_, "intro", 33);
    art_.preload(renderer_, game_, "zip", 19);
    art_.preload(renderer_, game_, "zip_b", 20);
}

TextureId Backpack::texture(const std::string& path) {
    auto found = textures_.find(path);
    if (found == textures_.end()) found = textures_.emplace(path, renderer_.load_png(game_ + path)).first;
    return found->second;
}

void Backpack::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
}

void Backpack::open(Tab tab) {
    // _open_menu plays "intro", changing tab zips to and fro, both at double speed
    if (!open_)
        art_.play("intro", 33, 1.083f / 2);
    else if (int(tab) % 2)
        art_.play("zip_b", 20, 0.625f / 2);
    else
        art_.play("zip", 19, 0.583f / 2);
    open_ = true;
    tab_ = tab;
    fade_ = 0;
    zoom_ = 1;
    scroll_ = page_ = 0;
    shown_.clear();
    shown_ref_ = 0;
}

void Backpack::scroll(int rows) { scroll_ = std::clamp(scroll_ + rows * 60, 0, max_scroll_); }

bool Backpack::zoom_at(float x, float y, int steps, float width, float height) {
    const Rect w = window(width, height);
    if (!open_ || tab_ != Customize || !w.contains(x, y)) return false;
    zoom_ = std::clamp(zoom_ * std::pow(1.2f, float(steps)), 1.0f, 3.5f);
    // head at the top of the view, feet at the bottom
    if (steps > 0) focus_ = std::clamp(1.2f - (y - w.y) / w.h * 2.4f, -0.9f, 0.6f);
    return true;
}

namespace {
Rect slider_of(const Rect& window) { return {window.x + 20, window.y + window.h - 36, window.w - 40, 20}; }
}  // namespace

void Backpack::drag(float x, float y, float width, float height) {
    if (!open_) return;
    // the journal's and the wardrobe's scrollbars
    if (tab_ == Journal || tab_ == Customize) {
        const Rect view = view_;
        if (max_scroll_ > 0 && bar_of(view).grown(8, 0).contains(x, y)) {
            const float grab = std::max(view.h * view.h / (view.h + float(max_scroll_)), 24.0f);
            scroll_ = std::clamp(int((y - view.y - grab / 2) / (view.h - grab) * float(max_scroll_)), 0, max_scroll_);
            return;
        }
    }
    if (tab_ != Customize) return;
    const Rect s = slider_of(window(width, height));
    if (!s.grown(10, 14).contains(x, y)) return;
    turn_ = std::clamp((x - s.x) / s.w, 0.0f, 1.0f) * 360;
}

bool Backpack::slide(float x, float y, Variant& player, const GameData& game, float width, float height) const {
    if (!open_ || tab_ != Customize) return false;
    for (const Button& b : layout(player, game, width, height).buttons) {
        if (b.kind != "voice" || !b.rect.grown(10, 8).contains(x, y)) continue;
        for (const Voice& v : kVoice) {
            if (b.id != v.key) continue;
            double part = std::clamp((x - b.rect.x) / b.rect.w, 0.0f, 1.0f);
            // the speed is stored as a delay: slow goes on the left
            if (v.step >= 1) part = 1 - part;
            const double value = v.lo + std::round(part * (v.hi - v.lo) / v.step) * v.step;
            if (v.step >= 1) player.set(v.key, Variant(std::int64_t(std::llround(value))));
            else player.set(v.key, Variant(std::round(value * 10) / 10));
        }
        return true;
    }
    return false;
}

Rect Backpack::window(float width, float height) {
    const Rect t = frame(width, height).tabs;
    return part(t, 0.6f, 0, 1, 1).inset(12);
}

bool Backpack::hover(float x, float y, Variant& player, const GameData& game, float width, float height) {
    std::string now;
    if (open_ && tab_ == Customize)
        for (const Button& b : layout(player, game, width, height).buttons)
            if (b.kind == "wear" && b.rect.contains(x, y)) now = b.id;
    if (now == hovered_) return false;
    hovered_ = now;
    if (now.empty()) return false;
    if (Variant* fresh = player.find("new_cosmetics"))
        std::erase_if(fresh->items(), [&](const Variant& v) { return v.as_string() == now; });
    return true;
}

Backpack::Page Backpack::layout(const Variant& player, const GameData& game, float width, float height) const {
    const Frame f = frame(width, height);
    const Rect t = f.tabs;
    Page out;
    auto button = [&](const char* kind, std::string id, Rect r, std::string label = {}) -> Button& {
        out.buttons.push_back({kind, std::move(id), std::move(label), r});
        return out.buttons.back();
    };
    // under thumbs the whole bag is enlarged, so its x keeps by the panel
    button("close", "", thumbs_ ? Rect{f.panel.x + f.panel.w - 90, f.panel.y - 100, 80, 80}
                              : Rect{f.main.x + f.main.w - 48, f.main.y + 16, 32, 36}, "X");
    const Rect row = part(f.main, 0.25f, 0.114f, 0.75f, 0.2f);
    for (int i = 0; i < 5; ++i) {
        Button& b = button("tab", kTabNames[i],
                           {row.x + row.w / 2 - 368 + float(i) * 150, row.y + kIconOffset[i], 136, 131});
        b.index = i;
        b.selected = i == tab_;
    }

    if (tab_ == Inventory) {
        const Rect panel{t.x + 4, t.y + 57, 652, t.h - 61};
        button("kind", "tool", {panel.x, panel.y - 36, 217, 36}, "tools").selected = inventory_tab_ == "tool";
        button("kind", "fish", {panel.x + 217, panel.y - 36, 217, 36}, "creatures").selected = inventory_tab_ == "fish";
        std::vector<const Variant*> items;
        if (const Variant* inventory = player.find("inventory"))
            for (const Variant& e : inventory->items()) {
                const auto found = game.items.find(text_of(e.find("id")));
                if (found != game.items.end() && found->second.category == inventory_tab_) items.push_back(&e);
            }
        const int pages = items.empty() ? 1 : int(items.size() + 23) / 24;
        const int page = std::clamp(page_, 0, pages - 1);
        for (int i = page * 24; i < int(items.size()) && i < (page + 1) * 24; ++i) {
            const int at = i - page * 24;
            Button& b = button("item", text_of(items[std::size_t(i)]->find("id")),
                               {panel.x + 20 + float(at % 6) * 102, panel.y + 38 + float(at / 6) * 112, 90, 90});
            b.ref = items[std::size_t(i)]->find("ref")->as_int();
        }
        const float y = t.y + 0.904f * t.h - 12, x = panel.x + panel.w - 196;
        button("page", "prev", {x, y, 56, 34}, "<").disabled = page == 0;
        button("page", "next", {x + 124, y, 56, 34}, ">").disabled = page >= pages - 1;
        out.labels.push_back({std::to_string(page + 1) + " / " + std::to_string(pages), x + 68, y + 4});
    } else if (tab_ == Customize) {
        const Rect head = part(t, 0, 0.1f, 0.6f, 0.1f);
        constexpr const char* kHeads[]{"body", "face", "clothes", "misc"};
        constexpr const char* kHeadText[]{"BODY", "FACE", "CLOTHES", "MISC"};
        const float w = (head.w - 36) / 4;
        for (int i = 0; i < 4; ++i)
            button("wardrobe", kHeads[i], {head.x + float(i) * (w + 12), head.y, w, 34}, kHeadText[i]).selected =
                wardrobe_ == kHeads[i];
        const Rect panel = part(t, 0, 0.17f, 0.6f, 1);
        const Rect inner{panel.x + 24, panel.y + 12, panel.w - 48, panel.h - 36};
        float y = 0;
        const float from = float(scroll_), wide = inner.w - 18;  // room for the scrollbar
        out.view = inner;
        auto visible = [&](float top, float h) { return top - from + h > 0 && top - from < inner.h; };
        const Variant* unlocked = player.find("cosmetics_unlocked");
        const Variant* equipped = player.find("cosmetics_equipped");
        for (const Section& s : kWardrobe.at(wardrobe_)) {
            if (visible(y, 52)) out.labels.push_back({s.title, inner.x, inner.y + y - from + 13});
            y += 61;
            const bool titles = std::string(s.category) == "title";
            int column = 0;
            float x = 0;
            const Variant* on = equipped ? equipped->find(s.category) : nullptr;
            if (unlocked)
                for (const Variant& id : unlocked->items()) {
                    const auto found = game.cosmetics.find(id.as_string());
                    if (found == game.cosmetics.end() || found->second.category != s.category) continue;
                    const std::string label = titles ? found->second.name : std::string();
                    const float w_ = titles ? wide - 4 : 90;  // a title fills its row
                    if (titles ? column > 0 : column == 6) column = 0, x = 0, y += titles ? 43 : 102;
                    if (visible(y, titles ? 34 : 90)) {
                        Button& b = button("wear", found->first, {inner.x + 3 + x, inner.y + 3 + y - from, w_,
                                                                  titles ? 34.0f : 90.0f}, label);
                        b.clip = inner;
                        b.selected = on && (on->is_array() ? on->contains(found->first) : text_of(on) == found->first);
                    }
                    ++column;
                    x += w_ + 12;
                }
            y += titles ? 43 : 102;
            // under the overshirts: a hoodie's hood, up or down
            if (std::string(s.category) == "overshirt") {
                if (visible(y, 34)) {
                    const bool hoodie = text_of(on).starts_with("overshirt_sweatshirt_");
                    const bool up = equipped && equipped->find("hood") && text_of(equipped->find("hood")) == "up";
                    Button& b = button("hood", "hood", {inner.x + 3, inner.y + 3 + y - from, wide - 4, 34},
                                       !hoodie ? "hood: wear a hoodie first" : up ? "hood: up" : "hood: down");
                    b.clip = inner;
                    b.disabled = !hoodie;
                    b.selected = hoodie && up;
                }
                y += 43;
            }
            y += 20;
            if (visible(y, 32)) out.knots.push_back({inner.x, inner.y + y - from, inner.w, 32});
            y += 44;
        }
        // voice_modif.gd, under the titles and bobbers
        if (wardrobe_ == "misc") {
            if (visible(y, 40)) out.labels.push_back({"voice options", inner.x, inner.y + y - from + 6});
            y += 48;
            for (const Voice& v : kVoice) {
                const Variant* stored = player.find(v.key);
                const double value = stored ? stored->as_real() : v.usual;
                if (visible(y, 32)) {
                    char text[48];
                    std::snprintf(text, sizeof text, "%s: %s%g", v.name, std::abs(value - v.usual) < 0.01 ? "" : "! ",
                                  // the speed reads upward to the right, as it slides
                                  std::round((v.step >= 1 ? v.lo + v.hi - value : value) * 10) / 10);
                    out.labels.push_back({text, inner.x, inner.y + y - from + 6});
                    button("voice", v.key, {inner.x + wide / 3, inner.y + y - from + 4, wide * 2 / 3, 24}).clip = inner;
                }
                y += 48;
            }
        }
        out.content = y;
    } else if (tab_ == Journal) {
        const Rect head = part(t, 0, 0.02f, 0.6f, 0.1f).inset(12);
        constexpr const char* kIds[]{"lake", "ocean", "water_trash"};
        constexpr const char* kNames[]{"FRESHWATER", "SALTWATER", "MISC"};
        const float w = (head.w - 24) / 3;
        for (int i = 0; i < 3; ++i)
            button("book", kIds[i], {head.x + float(i) * (w + 12), head.y, w, std::max(head.h, 36.0f)}, kNames[i])
                .selected = journal_ == kIds[i];
        const Rect panel = part(t, 0, 0.17f, 0.6f, 1).inset(12);
        const std::vector<std::string> books =
            journal_ == "water_trash" ? std::vector<std::string>{"water_trash", "deep", "rain", "alien", "void"}
                                      : std::vector<std::string>{journal_};
        const Rect inner = panel.inset(12);
        out.view = inner;
        int at = 0, rows = 0;
        // journal.gd walks the log in the order the save keeps its books
        if (const Variant* journal = player.find("journal"))
            for (const auto& [name, held] : journal->pairs())
                if (const std::string book = name.as_string();
                    std::find(books.begin(), books.end(), book) != books.end())
                    for (const auto& [id, record] : held.pairs()) {
                        // journal_entry.tscn: 148 by 92, four apart
                        const float y = inner.y + float(at / 4) * 96 - float(scroll_);
                        if (y + 92 > inner.y && y < inner.y + inner.h) {
                            Button& b = button("creature", id.as_string(),
                                               {inner.x + float(at % 4) * 152, y, 148, 92}, book);
                            b.clip = inner;
                            const Variant* count = record.find("count");
                            b.disabled = !count || count->as_int() <= 0;
                        }
                        rows = at / 4 + 1;
                        ++at;
                    }
        out.content = float(rows) * 96 - 4;
    } else if (tab_ == Players) {
        out.roster = players_list(t);
        if (thumbs_) {
            out.view = {t.x, t.y + 101, t.w - kSide - 16, t.h - 101};
            out.content = out.roster.content;
            // the pause menu's own buttons, down the side
            std::vector<std::pair<const char*, const char*>> menu{{"spawn", "Return to Spawn"}, {"settings", "Settings"},
                                                                 {"save", "Save Game"}};
            if (roster_.online) menu.push_back({"code", "Copy Lobby Code"});
            menu.push_back({"quit", "Save and Quit"});
            const float gap = 8, each = std::min((t.h - float(menu.size() - 1) * gap) / float(menu.size()), 92.0f);
            for (std::size_t i = 0; i < menu.size(); ++i)
                button("menu", menu[i].first, {t.x + t.w - kSide, t.y + float(i) * (each + gap), kSide, each},
                       menu[i].second);
        }
        for (const Row& row : out.roster.rows)
            for (const Icon& icon : row.icons) {
                Button& b = button("player", icon.act, icon.rect, "");
                b.index = int(row.who);
                b.ref = std::int64_t(row.who);
                b.disabled = icon.disabled;
            }
        const char* kPages[]{"0", "1"};
        for (int i = 0; i < 2; ++i)
            button("plist", kPages[i], page_tab(t, i), "").selected = roster_page_ == i;
    }
    // remembered for the wheel and the scrollbar
    Backpack* self = const_cast<Backpack*>(this);
    self->view_ = out.view;
    self->max_scroll_ = std::max(int(std::ceil(out.content - out.view.h)), 0);
    self->scroll_ = std::min(scroll_, self->max_scroll_);
    return out;
}

Rect Backpack::page_tab(Rect t, int i) const {
    return thumbs_ ? Rect{t.x + float(i) * 320, t.y + 42, 320, 59} : Rect{t.x + float(i) * 247, t.y + 66, 247, 35};
}

// playerlist.tscn: names, with their buttons at the right end of each
Backpack::Listing Backpack::players_list(Rect t) const {
    Listing out;
    // under thumbs: rows twice as tall, beside the menu's buttons, and scrolled
    const Rect panel{t.x, t.y + 101, thumbs_ ? t.w - kSide - 16 : t.w, t.h - 101};
    const float tall = thumbs_ ? 84.0f : 42.0f, icon_w = thumbs_ ? 74.0f : 36.0f;
    float y = panel.y + 12 - (thumbs_ ? float(scroll_) : 0.0f);
    const float start = y;
    auto fits = [&](float h) { return y + h <= panel.y + panel.h && (!thumbs_ || y >= panel.y + 4); };
    auto title = [&](const std::string& text, bool heading) {
        if (fits(30)) out.labels.push_back({text, panel.x + 14, y, heading});
        y += 36;
    };
    auto add = [&](const Person& p, std::vector<std::pair<const char*, int>> buttons, bool member) {
        if (!fits(tall)) {
            y += tall + 4;
            return;
        }
        Row row{{panel.x + 12, y, panel.w - 24, tall}, p.name, member ? "ping: " + std::to_string(p.ping) : "", p.id, {}};
        // player_entry.tscn: the answering buttons carry their word too
        auto wide = [&](const std::string& act) {
            const char* word = act == "accept" ? "Accept" : act == "deny" ? "Deny" : act == "unban" ? "Un-Ban"
                               : act == "unblock" ? "Un-Block" : nullptr;
            return word && font_ ? icon_w + 4 + font_->width(word) : icon_w;
        };
        float x = row.rect.x + row.rect.w - 16 + 6;
        for (const auto& b : buttons) x -= wide(b.first) + 6;
        for (const auto& [act, icon] : buttons) {
            const std::string a = act;
            const bool off = member && a != "steam" && (p.self || ((a == "kick" || a == "ban") && !roster_.host));
            row.icons.push_back({a, {x, y + 4, wide(a), tall - 8}, icon, off});
            x += wide(a) + 6;
        }
        out.rows.push_back(std::move(row));
        y += tall + 4;
    };
    if (roster_page_ == 0) {
        title("Players", true);
        if (roster_.members.empty()) title("No Players Found.", false);
        for (const Person& p : roster_.members)
            // no Steam buton on a phone: a stray thumb leaves the game for it
            if (thumbs_)
                add(p, {{"mute", p.muted ? 2 : 1}, {"block", p.blocked ? 4 : 3}, {"kick", 6}, {"ban", 7}}, true);
            else
                add(p, {{"mute", p.muted ? 2 : 1}, {"block", p.blocked ? 4 : 3}, {"steam", 5}, {"kick", 6}, {"ban", 7}},
                    true);
        if (roster_.requesting) {
            y += 84;
            title("Join Requests", true);
            if (roster_.requests.empty()) title("No Requests Found.", false);
            for (const Person& p : roster_.requests) add(p, {{"accept", 8}, {"deny", 9}}, false);
        }
    } else {
        if (roster_.host) {
            title("Banned Players", true);
            if (roster_.banned.empty()) title("No Players Banned.", false);
            for (const Person& p : roster_.banned) add(p, {{"unban", 8}}, false);
            y += 84;
        }
        title("Blocked Players", true);
        if (roster_.hidden.empty()) title("No Players Blocked.", false);
        for (const Person& p : roster_.hidden) add(p, {{"unblock", 8}}, false);
    }
    out.content = y - start + 24;
    return out;
}

bool Backpack::center(const std::string& kind, int n, const Variant& player, const GameData& game, float width,
                      float height, float& x, float& y) const {
    for (const Button& b : layout(player, game, width, height).buttons)
        if (b.kind == kind && (b.clip.w <= 0 || b.clip.contains(b.rect.x + b.rect.w / 2, b.rect.y + b.rect.h / 2)) &&
            n-- == 0) {
            x = b.rect.x + b.rect.w / 2, y = b.rect.y + b.rect.h / 2;
            return true;
        }
    return false;
}

std::string Backpack::toggle_favourite(Variant& player, std::int64_t ref) {
    // favourites are never sold
    if (!player.find("locked_refs")) player.set("locked_refs", Variant::array());
    auto& locked = player.find("locked_refs")->items();
    const auto found = std::find_if(locked.begin(), locked.end(), [&](const Variant& v) { return v.as_int() == ref; });
    if (found != locked.end()) return locked.erase(found), "un-favorited item";
    if (locked.size() > 100) return {};
    locked.emplace_back(ref);
    return "favorited item";
}

bool Backpack::item_at(float x, float y, const Variant& player, const GameData& game, float width, float height) {
    for (const Button& b : layout(player, game, width, height).buttons)
        if (b.kind == "item" && b.rect.contains(x, y) && (b.clip.w <= 0 || b.clip.contains(x, y))) return true;
    return false;
}

Backpack::Result Backpack::click(float x, float y, bool right, Variant& player, const GameData& game, float width,
                                 float height) {
    Result result;
    for (const Button& b : layout(player, game, width, height).buttons) {
        if (!b.rect.contains(x, y) || (b.clip.w > 0 && !b.clip.contains(x, y)) ||
            (b.disabled && b.kind != "creature"))
            continue;
        if (b.kind == "item" && right) {
            result.notice = toggle_favourite(player, b.ref);
            result.changed = true;
            return result;
        }
        if (right) return result;
        if (b.kind == "close") {
            close();
        } else if (b.kind == "tab") {
            if (tab_ != Tab(b.index)) open(Tab(b.index)), fade_ = 1, result.sound = "zip";
        } else if (b.kind == "plist") {
            roster_page_ = std::stoi(b.id), result.sound = "button";
        } else if (b.kind == "menu") {
            result.menu = b.id, result.sound = "button";
        } else if (b.kind == "player") {
            result.act = b.id, result.who = std::uint64_t(b.ref), result.sound = "button";
        } else if (b.kind == "kind") {
            inventory_tab_ = b.id, page_ = 0, result.sound = "button";
        } else if (b.kind == "page") {
            page_ += b.id == "next" ? 1 : -1, result.sound = "button";
        } else if (b.kind == "item") {
            result.equip = b.ref;
            close();
        } else if (b.kind == "wardrobe") {
            wardrobe_ = b.id, scroll_ = 0, result.sound = "button";
        } else if (b.kind == "book") {
            journal_ = b.id, scroll_ = 0, result.sound = "button";
        } else if (b.kind == "hood") {
            Variant* equipped = player.find("cosmetics_equipped");
            if (!equipped || b.disabled) return result;
            const Variant* was = equipped->find("hood");
            equipped->set("hood", Variant(std::string(was && text_of(was) == "up" ? "down" : "up")));
            result.changed = result.dressed = true;
            result.sound = "equip";
        } else if (b.kind == "wear") {
            Variant* equipped = player.find("cosmetics_equipped");
            const auto found = game.cosmetics.find(b.id);
            if (!equipped || found == game.cosmetics.end()) return result;
            const std::string category = found->second.category;
            if (category == "accessory") {
                if (!equipped->find("accessory")) equipped->set("accessory", Variant::array());
                auto& on = equipped->find("accessory")->items();
                const auto at = std::find_if(on.begin(), on.end(),
                                             [&](const Variant& v) { return v.as_string() == b.id; });
                if (at != on.end()) on.erase(at);
                else if (on.size() < 5) on.emplace_back(b.id);  // four in the original
            } else {
                equipped->set(category.c_str(), Variant(b.id));
            }
            result.changed = result.dressed = true;
            result.sound = "equip";
        }
        return result;
    }
    return result;
}

Backpack::Result Backpack::bind(int slot, float x, float y, Variant& player, const GameData& game, float width,
                                float height) {
    Result result;
    Variant* hotbar = player.find("hotbar");
    if (!hotbar || tab_ != Inventory) return result;
    for (const Button& b : layout(player, game, width, height).buttons) {
        if (b.kind != "item" || !b.rect.contains(x, y)) continue;
        auto& pairs = hotbar->pairs();
        std::int64_t ref = b.ref;
        for (auto& [key, value] : pairs)
            if (key.as_int() == slot && value.as_int() == ref) ref = 0;  // again: take it off
        for (auto& [key, value] : pairs) {
            if (ref != 0 && value.as_int() == ref) value = Variant(std::int64_t{0});
            if (key.as_int() == slot) value = Variant(ref);
        }
        result.changed = true;
        break;
    }
    return result;
}

void Backpack::draw(std::vector<Quad>& out, const Variant& player, const GameData& game,
                    float mouse_x, float mouse_y, float width, float height) {
    art_.draw(out, renderer_, game_, width * scale_, height * scale_);
    if (!open_ && fade_ <= 0.05f) return;
    const std::size_t first = out.size();
    const Frame f = frame(width, height);
    const Rect t = f.tabs;
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto image = [&](const std::string& path, Rect r, Color tint = {1, 1, 1, 1}) {
        Quad q = box_quad(texture(path), r, scale_);
        q.tint = tint;
        out.push_back(q);
    };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), c);
    };
    auto centred = [&](const std::string& s, Rect r, Color c) {
        write(s, r.x + (r.w - font_->width(s)) / 2, r.y + (r.h - font_->height()) / 2, c);
    };
    auto paragraph = [&](const std::string& s, const Rect& r, float& y, Color c) {
        for (const std::string& line : wrapped(*font_, s, r.w)) {
            if (y + font_->height() > r.y + r.h) return;
            write(line, r.x, y, c);
            y += font_->height() + 1;
        }
    };

    box(f.panel, kCream, 32);
    if (tab_ == Customize) {
        const Rect w = window(width, height);
        box(w, kTan, 32);
        // the viewport is 427 x 600 and fills the panel, under the slider
        const float h = std::min(w.h, w.w * 600 / 427);
        if (preview_) out.push_back(box_quad(preview_, {w.x + (w.w - h * 427 / 600) / 2, w.y, h * 427 / 600, h}, scale_));
        const Rect s = slider_of(w);
        box({s.x, s.y + 7, s.w, 6}, kBrown, 3);
        box({s.x + turn_ / 360 * s.w - 10, s.y, 20, 20}, kCream, 10);
    }

    const Page page = layout(player, game, width, height);
    // folder tabs: rounded on top, thier feet hidden by the panel below
    auto folder = [&](const Rect& r, const std::string& label, bool selected, bool over) {
        const std::size_t first_quad = out.size();
        const Color fill = selected ? kTan
                           : over   ? rgb(0.772549f, 0.603922f, 0.384314f)
                                    : rgb(0.662745f, 0.498039f, 0.286275f);
        box({r.x, r.y, r.w, r.h + 72}, fill, 32);
        clip_from(out, first_quad, {r.x, r.y, r.w, r.h + 33}, scale_);
        write(label, r.x + 12, r.y + 4, kCream);
    };
    if (tab_ == Inventory) {
        for (const Button& b : page.buttons)
            if (b.kind == "kind")
                folder(b.rect, b.text, b.selected, open_ && b.rect.contains(mouse_x, mouse_y));
        box({t.x + 4, t.y + 57, 652, t.h - 61}, kTan, 32);
    } else if (tab_ == Customize) {
        const Rect r = part(t, 0, 0.17f, 0.6f, 1).inset(12);
        box({r.x - 7, r.y - 14, r.w + 9, r.h + 24}, kTan, 32);
    } else if (tab_ == Journal) {
        box(part(t, 0, 0.17f, 0.6f, 1).inset(12), kTan, 32);
    }
    const Rect top_right = part(t, 0.6f, 0, 1, 0.6f).inset(12), bottom_right = part(t, 0.6f, 0.6f, 1, 1).inset(12);
    if (tab_ == Inventory || tab_ == Journal) {
        box(top_right, kTan, 32);
        box(bottom_right, kTan, 32);
    }
    std::size_t scrolled = out.size();
    for (const Rect& k : page.knots) image("Assets/Textures/UI/knot_sep.png", {k.x + k.w / 2 - 256, k.y - 16, 512, 64});
    for (const Label& l : page.labels) write(l.text, l.x, l.y, kCream);
    clip_from(out, scrolled, page.view, scale_);

    const Variant* hotbar = player.find("hotbar");
    const Variant* locked = player.find("locked_refs");
    std::string tip_head, tip_body, tip_foot;
    int tip_quality = 0;
    Rect clip{0, 0, 0, 0};
    for (const Button& b : page.buttons) {
        clip_from(out, scrolled, clip, scale_);  // the one before
        scrolled = out.size(), clip = b.clip;
        const bool over = open_ && b.rect.contains(mouse_x, mouse_y) && (clip.w <= 0 || clip.contains(mouse_x, mouse_y));
        if (b.kind == "tab") {
            const float shade = b.selected ? 1.0f : over ? 0.7f : 0.6f;
            const float lift = b.selected ? -8.0f : 0.0f;
            // menu_button.tscn: the art keeps its own 136 by 192, past the button
            image("Assets/Textures/UI/badges8.png", {b.rect.x, b.rect.y + 4, b.rect.w, 192}, {shade, shade, shade, 0.294f});
            image(std::string("Assets/Textures/UI/") + kTabIcons[b.index] + ".png",
                  {b.rect.x, b.rect.y + lift, b.rect.w, 192}, {shade, shade, shade, 1});
            if (b.selected) image("Assets/Textures/UI/badges7.png", {b.rect.x, b.rect.y + lift - 3, b.rect.w, 192});
        } else if (b.kind == "item") {
            const Variant* entry = entry_of(player, b.ref);
            const auto item = game.items.find(b.id);
            if (!entry || item == game.items.end()) continue;
            const std::int64_t quality = entry->find("quality") ? entry->find("quality")->as_int() : 0;
            box(b.rect.grown(2, 2), over ? kGreen : kCream, 32);
            box(b.rect.inset(2), kCream, 28);
            // its grade's ring stands 3 out from the slot and lies over the hover's
            if (quality > 0) {
                box(b.rect.grown(3, 3), kQualityColors[std::min<std::int64_t>(quality, 5)], 32);
                box(b.rect.inset(1), over ? kGreen : kCream, 29);
                box(b.rect.inset(2), kCream, 28);
            }
            image(item->second.icon, b.rect.inset(8));
            std::string keys;
            if (hotbar)
                for (const auto& [key, value] : hotbar->pairs())
                    if (value.as_int() == b.ref) keys += std::to_string(key.as_int() + 1);
            if (!keys.empty()) {
                const Rect badge{b.rect.x + b.rect.w - 22, b.rect.y - 16, 34, 32};
                box(badge, kGreen, 16);
                centred(keys.size() > 1 ? "*" : keys, badge, kCream);
            }
            bool favourite = false;
            if (locked)
                for (const Variant& v : locked->items()) favourite |= v.as_int() == b.ref;
            if (favourite) image("Assets/Textures/UI/item_star.png", {b.rect.x - 15, b.rect.y + 56, 44, 44});
            if (const Variant* count = entry->find("count"); count && count->as_int() > 1)
            {
                // stack_count: the bottom right corner, outlined in cream
                const std::string text = "x" + std::to_string(count->as_int());
                const float tx = b.rect.x + b.rect.w + 2 - font_->width(text), ty = b.rect.y + b.rect.h + 8 - font_->height();
                for (int dx = -2; dx <= 2; dx += 2)
                    for (int dy = -2; dy <= 2; dy += 2)
                        if (dx || dy) write(text, tx + float(dx), ty + float(dy), kCream);
                write(text, tx, ty, kInk);
            }
            if (over) shown_ = b.id, shown_ref_ = b.ref;
            if (over) {
                // inventory_item.gd _update
                tip_head = item_label(*entry, item->second.name, item->second.uses_size, item->second.average_size);
                if (const Variant* count = entry->find("count"); count && count->as_int() > 1)
                    tip_head += " (x" + std::to_string(count->as_int()) + ")";
                tip_quality = int(quality);
                tip_body = item->second.description + "\n(Press 1-5 to equip to hotbar)\n" +
                           (favourite ? "(Right-Click to unfavorite item.)" : "(Right-Click to favorite item.)");
                if (item->second.uses_size) {
                    const double size = entry->find("size") ? entry->find("size")->as_real() : 0;
                    char text[32];
                    std::snprintf(text, sizeof text, size < 100 ? "%g cm" : "%g m", size < 100 ? size : size / 100);
                    tip_body += std::string("\n") + text;
                }
                if (item->second.can_be_sold) tip_foot = "Worth $" + std::to_string(item_worth(game, *entry));
            }
        } else if (b.kind == "creature") {
            const auto item = game.items.find(b.id);
            const Variant* journal = player.find("journal");
            const Variant* table = journal ? journal->find(b.text) : nullptr;
            const Variant* record = table ? table->find(b.id) : nullptr;
            box(b.rect, b.disabled ? Color{0.6f, 0.56f, 0.42f, 1} : kCream, 32);
            if (item != game.items.end())
                image(b.disabled ? std::string("Assets/Textures/fishico.png") : item->second.icon,
                      {b.rect.x + 34, b.rect.y + 9, 80, 80},
                      b.disabled ? Color{0, 0, 0, 1} : Color{1, 1, 1, 1});
            if (!b.disabled) {
                // a dot for each quality, filled once one has been caught
                const Variant* seen = record ? record->find("quality") : nullptr;
                for (int q = 0; q < 6; ++q) {
                    bool have = false;
                    if (seen)
                        for (const Variant& v : seen->items()) have = have || v.as_int() == q;
                    image(have ? "Assets/Textures/UI/journal_dots2.png" : "Assets/Textures/UI/journal_dots1.png",
                          {b.rect.x + 17 + float(q) * 18, b.rect.y - 1, 24, 24},
                          have ? kQualityShade[std::max(q, 1)] : Color{1, 1, 1, 1});
                }
            }
            if (over) {
                shown_ = b.id;
                if (item != game.items.end()) {
                    tip_head = b.disabled ? "UNKNOWN" : item->second.name;
                    tip_body = b.disabled ? "CATCH THIS CREATURE TO LEARN MORE ABOUT IT" : item->second.description;
                }
            }
        } else if (b.kind == "book") {
            // unpicked books are dimmed, not recoloured
            const float shade = b.selected ? 1.0f : 0.7f;
            const Color fill = over ? kOliveGreen : kGreen;
            box(b.rect.grown(2, 0), {fill.r * shade, fill.g * shade, fill.b * shade, 1}, 12);
            centred(b.text, b.rect, {kCream.r * shade, kCream.g * shade, kCream.b * shade, 1});
        } else if (b.kind == "voice") {
            for (const Voice& v : kVoice) {
                if (b.id != v.key) continue;
                const Variant* stored = player.find(v.key);
                float part = std::clamp(float(((stored ? stored->as_real() : v.usual) - v.lo) / (v.hi - v.lo)),
                                        0.0f, 1.0f);
                if (v.step >= 1) part = 1 - part;
                box({b.rect.x, b.rect.y + 9, b.rect.w, 6}, kBrown, 3);
                box({b.rect.x + part * b.rect.w - 10, b.rect.y + 2, 20, 20}, kCream, 10);
            }
        } else if (b.kind == "wear") {
            const auto found = game.cosmetics.find(b.id);
            if (found == game.cosmetics.end()) continue;
            const GameData::Cosmetic& c = found->second;
            // secondary.tres: a green ring under the mouse
            const float round = b.text.empty() ? 32.0f : 19.0f;
            const Color face = b.selected ? rgb(0.95f, 0.886f, 0.752f) : kCream;
            if (b.selected || over) {
                box(b.rect.grown(b.selected ? 3.0f : 2.0f, b.selected ? 3.0f : 2.0f), kGreen, round);
                box(b.rect.inset(b.selected ? 0.0f : 2.0f), face, round - 4);
            } else {
                box(b.rect.grown(2, 2), face, round);
            }
            if (!b.text.empty()) {
                centred(b.text, b.rect, kGreen);
            } else if (!c.icon.empty()) {
                Color tint = c.main_color;
                tint.r *= 0.98f, tint.g *= 0.98f, tint.b *= 0.98f, tint.a = 1;
                image(c.icon, b.rect.inset(6), tint);
            }
            if (over) tip_head = c.name, tip_body = c.desc;
            if (const Variant* fresh = player.find("new_cosmetics"); fresh && fresh->contains(b.id))
                image("Assets/Textures/UI/newbadge1.png", {b.rect.x - 15, b.rect.y - 15, 48, 48});
        } else if (b.kind == "close" && thumbs_) {
            close_button(out, b.rect, scale_, over);
        } else if (b.kind == "kind" || b.kind == "plist") {
            // folder tabs are drawn behind their panels
        } else {
            const Color fill = b.disabled ? kBrown : b.selected ? kBrown : over ? kOliveGreen : kGreen;
            box(b.rect.grown(2, 0), fill, 12);
            centred(b.text, b.rect, b.disabled || b.selected ? kTan : kCream);
            // the sections of the wardrobe that hold smth new
            if (b.kind == "wardrobe") {
                const Variant* fresh = player.find("new_cosmetics");
                bool any = false;
                for (const Section& s : kWardrobe.at(b.id))
                    for (std::size_t i = 0; fresh && !any && i < fresh->items().size(); ++i) {
                        const auto found = game.cosmetics.find(fresh->items()[i].as_string());
                        any = found != game.cosmetics.end() && found->second.category == s.category;
                    }
                if (any) image("Assets/Textures/UI/newbadge1.png", {b.rect.x - 15, b.rect.y - 15, 48, 48});
            }
        }
    }

    clip_from(out, scrolled, clip, scale_);
    if (max_scroll_ > 0 && (tab_ == Journal || tab_ == Customize)) {
        const Rect bar = bar_of(page.view);
        const float grab = std::max(bar.h * bar.h / (bar.h + float(max_scroll_)), 24.0f);
        box(bar, kInk, 4);
        box({bar.x, bar.y + (bar.h - grab) * float(std::min(scroll_, max_scroll_)) / float(max_scroll_), bar.w, grab},
            open_ && bar.grown(8, 0).contains(mouse_x, mouse_y) ? kOliveGreen : kGreen, 4);
    }

    if (tab_ == Journal) {
        // six bars over one another: the share of creatures caught in each quality
        const Rect head = part(t, 0, 0.02f, 0.6f, 0.1f).inset(12);
        const Rect bar{head.x, head.y + std::max(head.h, 36.0f) + 14, head.w, 36};
        const std::vector<std::string> books =
            journal_ == "water_trash" ? std::vector<std::string>{"water_trash", "deep", "rain", "alien", "void"}
                                      : std::vector<std::string>{journal_};
        int total = 0, caught[6]{};
        // journal.gd walks the log in the order the save keeps its books
        if (const Variant* journal = player.find("journal"))
            for (const auto& [name, held] : journal->pairs())
                if (const std::string book = name.as_string();
                    std::find(books.begin(), books.end(), book) != books.end())
                    for (const auto& [id, record] : held.pairs()) {
                        ++total;
                        if (const Variant* seen = record.find("quality"))
                            for (const Variant& v : seen->items())
                                if (v.as_int() >= 0 && v.as_int() < 6) ++caught[v.as_int()];
                    }
        box(bar, kBrown, 12);
        for (int q = 0; q < 6; ++q)
            if (total > 0 && caught[q] > 0)
                box({bar.x, bar.y, std::max(bar.w * float(caught[q]) / float(total), 24.0f), bar.h}, kQualityShade[q], 12);
        if (open_ && total > 0 && bar.contains(mouse_x, mouse_y)) {
            constexpr const char* kTitles[]{"Normal ", "Shining ", "Glistening ", "Opulent ", "Radiant ", "Alpha "};
            const std::string where = journal_ == "lake" ? "FRESHWATER" : journal_ == "ocean" ? "SALTWATER" : "MISC";
            tip_head = "Journal Progress";
            tip_body = "Progress for " + where + ": ";
            for (int q = 0; q < 6; ++q)  // the grades name in its colour
                tip_body += "\n" + std::string(1, char(1 + q)) + kTitles[q] + ": " + std::to_string(caught[q]) + "/" +
                            std::to_string(total) + "(" + std::to_string(caught[q] * 100 / total) + "%)";
        }
    }

    if (tab_ == Inventory) {
        // inv_preview: the podium stands there whether or not anything is on it
        const Rect view = top_right.inset(16);
        show_aspect_ = view.w / view.h;
        if (preview_) out.push_back(box_quad(preview_, view, scale_));
    }
    if (tab_ == Inventory && shown_ref_ != 0) {
        const Variant* entry = entry_of(player, shown_ref_);
        const auto item = entry ? game.items.find(text_of(entry->find("id"))) : game.items.end();
        if (item != game.items.end()) {
            const Rect text = bottom_right.inset(12);
            float y = text.y;
            paragraph(item->second.name, text, y, kBrown);
            paragraph(item->second.description, text, y, kCream);
            if (item->second.catch_blurb != item->second.description)  // some say one thing twice
                paragraph(item->second.catch_blurb, text, y, kCream);
            if (item->second.uses_size && entry->find("size"))
                paragraph(size_text(float(entry->find("size")->as_real())) + "cm", text, y, kCream);
        }
    } else if (tab_ == Journal) {
        const auto item = game.items.find(shown_);
        const Variant* journal = player.find("journal");
        const Variant* record = nullptr;
        for (const char* book : {"lake", "ocean", "water_trash", "deep", "rain", "alien", "void"})
            if (const Variant* table = journal ? journal->find(book) : nullptr; table && !record)
                record = table->find(shown_);
        if (item != game.items.end() && record) {
            const Variant* count = record->find("count");
            const bool known = count && count->as_int() > 0;
            const float side = std::min(top_right.w, top_right.h) * 0.7f;
            image(item->second.icon,
                  {top_right.x + (top_right.w - side) / 2, top_right.y + (top_right.h - side) / 2, side, side},
                  known ? Color{1, 1, 1, 1} : Color{0, 0, 0, 0.6f});
            const Rect text = bottom_right.inset(12);
            float y = text.y;
            paragraph(known ? item->second.name : "UNKNOWN", text, y, kBrown);
            if (known) {
                paragraph(item->second.description, text, y, kCream);
                paragraph("Tier: " + std::to_string(item->second.tier + 1), text, y, kCream);
                paragraph("Caught: " + std::to_string(count->as_int()), text, y, kCream);
                if (const Variant* best = record->find("record"))
                    paragraph("Record Size: " + size_text(float(best->as_real())), text, y, kCream);
            } else {
                paragraph("CATCH THIS CREATURE TO LEARN MORE ABOUT IT", text, y, kCream);
            }
        }
    } else if (tab_ == Letters) {
        // letters draws this one
    } else if (tab_ == Players) {
        const float x = t.x, top = t.y;
        write(roster_.server, x + 1, top + (thumbs_ ? 8 : 29), kGreen);
        const std::string count = std::to_string(roster_.members.size()) + " / " + std::to_string(roster_.cap) +
                                  " Player(s)";
        const Rect panel{x, top + 101, thumbs_ ? t.w - kSide - 16 : t.w, t.h - 101};
        if (thumbs_) {
            write(count, panel.x + panel.w - font_->width(count), top + 8, kGreen);
        } else {
            write(count, x + 915 - font_->width(count), top + 29, kGreen);
            // no Steam, so no overlay to invite through
            const Rect invite{x + 922, top + 11, 193, 60};
            box(invite, kBrown, 12);
            centred("Invite Players", invite, kTan);
        }
        const char* kPages[]{"player list", "banned / blocked"};
        for (int i = 0; i < 2; ++i) {
            const Rect tab = page_tab(t, i);
            folder(tab, kPages[i], i == roster_page_, open_ && tab.contains(mouse_x, mouse_y));
        }
        box(panel, kTan, 32);
        const std::size_t counts[]{roster_.requests.size(), roster_.banned.size() + roster_.hidden.size()};
        for (int i = 0; i < 2; ++i) {
            if (!counts[i]) continue;
            const Rect tab = page_tab(t, i);
            const Rect badge{tab.x + tab.w - 34, tab.y - 24, 40, 40};
            image("Assets/Textures/UI/newbadge2.png", badge);
            centred(std::to_string(counts[i]), badge, kCream);
        }
        for (const Label& l : page.roster.labels) write(l.text, l.x, l.y, l.heading ? kCream : kBrown);
        for (const Row& row : page.roster.rows) {
            box(row.rect, kCream, 20);
            const float middle = row.rect.y + (row.rect.h - font_->height()) / 2;
            write(row.name, row.rect.x + 16, middle, kGreen);
            if (!row.ping.empty())
                write(row.ping, row.icons.front().rect.x - font_->width(row.ping) - 12, middle, kGreen);
            for (const Icon& icon : row.icons) {
                const bool over = open_ && !icon.disabled && icon.rect.contains(mouse_x, mouse_y);
                box(icon.rect, icon.disabled ? kBrown : over ? kOliveGreen : kGreen, 12);
                const float by = thumbs_ ? 2.0f : 1.0f, icon_w = thumbs_ ? 74.0f : 36.0f;
                image("Assets/Textures/UI/player_options" + std::to_string(icon.picture) + ".png",
                      {icon.rect.x + (icon_w - 36 * by) / 2, icon.rect.y + (icon.rect.h - 20 * by) / 2, 36 * by,
                       20 * by});  // at its own size, as Godot draws it
                if (icon.rect.w > icon_w) {
                    const char* word = icon.act == "accept" ? "Accept" : icon.act == "deny" ? "Deny"
                                       : icon.act == "unban" ? "Un-Ban" : "Un-Block";
                    write(word, icon.rect.x + icon_w - 2, icon.rect.y + (icon.rect.h - font_->height()) / 2, kCream);
                }
                if (!open_ || !icon.rect.contains(mouse_x, mouse_y)) continue;
                for (const Tip& tip : kPlayerTips)
                    if (icon.act == tip.act) tip_head = tip.head, tip_body = tip.body;
            }
        }
    }

    // the tab's name, the rank, its badge and the money, on tilted tags
    auto tagged = [&](const Rect& tag, auto inside) {
        constexpr float kTilt = -2.7f * 3.14159265f / 180;
        const std::size_t start = out.size();
        box(tag, kGreen, std::min(32.0f, tag.h / 2));
        inside(tag);
        const float ox = tag.x * scale_, oy = tag.y * scale_, c = std::cos(kTilt), s = std::sin(kTilt);
        for (std::size_t i = start; i < out.size(); ++i) {
            const float dx = out[i].x - ox, dy = out[i].y - oy;
            out[i].x = ox + dx * c - dy * s;
            out[i].y = oy + dx * s + dy * c;
            out[i].angle = kTilt;
        }
    };
    const Rect m = f.main;
    auto at = [&](float left, float top, float right, float bottom, float dr, float db) {
        return Rect{m.x + left * m.w, m.y + top * m.h, (right - left) * m.w + dr, (bottom - top) * m.h + db};
    };
    tagged(at(0.145f, 0.255f, 0.259f, 0.316f, -3.9f, 10), [&](const Rect& r) { centred(kTabNames[tab_], r, kCream); });
    const Variant* stored = player.find("level");
    const int level = std::clamp(int(stored ? stored->as_int(1) : 1), 1, kMaxLevel);
    tagged(at(0.106f, 0.344f, 0.205f, 0.44f, -5.1f, 8.3f), [&](const Rect& r) {
        const Variant* xp = player.find("xp");
        const int goal = xp_goal(level);
        const std::string lines[]{rank_title(level), "RANK " + std::to_string(level),
                                  std::to_string(xp ? xp->as_int() : 0) + "/" + std::to_string(goal) + " xp"};
        float y = r.y + (r.h - 3 * font_->height() - 6) / 2;
        for (const std::string& line : lines) {
            write(line, r.x + (r.w - font_->width(line)) / 2, y, kCream);
            y += font_->height() + 3;
        }
    });
    tagged(at(0.106f, 0.454f, 0.206f, 0.594f, -7, 8.8f), [&](const Rect& r) {
        const TextureId badge = texture(rank_badge(level));
        turning_card(out, badge, r, float(spin_) * 0.25f, scale_);
    });
    tagged(at(0.106f, 0.622f, 0.202f, 0.656f, 0.7f, -0.7f), [&](const Rect& r) {
        const Variant* money = player.find("money");
        const std::string cash = std::to_string(money ? money->as_int() : 0);
        const std::string zeros = "$" + std::string(cash.size() < 9 ? 9 - cash.size() : 0, '0');
        const float x = r.x + (r.w - font_->width(zeros + cash)) / 2, y = r.y + (r.h - font_->height()) / 2;
        write(zeros, x, y, kTan);
        write(cash, x + font_->width(zeros), y, kCream);
    });

    const float alpha = std::clamp(fade_ * 1.3f, 0.0f, 1.0f);
    for (std::size_t i = first; i < out.size(); ++i) out[i].tint.a *= alpha, out[i].border.a *= alpha;
    // a finger covers what a tooltip would say
    if (!tip_head.empty() && !thumbs_)
        draw_tooltip(out, *font_, tip_head, tip_body, mouse_x, mouse_y, width, height, scale_, tip_foot,
                     tip_quality, texture("Assets/Textures/UI/stars.png"));
}

}  // namespace chicago
