// create game positions are main_menu.tscn's in the original's 1920x1080 "2d, expand" units
#include "menus/lobby_menu.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace chicago {
namespace {

enum Sound { kSwish, kDown, kUp };
constexpr Color kMature = rgb(0.67451f, 0, 0.160784f), kMatureLit = rgb(0.803922f, 0.0156863f, 0.384314f);
constexpr Color kField = rgb(0.737255f, 0.580392f, 0.376471f);

constexpr const char* kTypes[]{"Public", "Unlisted", "Private", "Offline"};
constexpr const char* kRequests[]{"Automatic", "Manual"};
constexpr const char* kTagNames[]{"Talkative", "Quiet",    "Grinding",     "Chill",
                                  "Silly",     "Hardcore", "Mature (18+)", "Modded"};
constexpr const char* kTimes[]{"Day And Night", "Always Day", "Always Evening", "Always Night"};
constexpr const char* kNights[]{"Normal", "Scary"};
constexpr int kItems[]{4, 32, 2, 4, 2};
constexpr int columns(int dropdown) { return dropdown == 1 ? 4 : 1; }  // 32 would not fit in one

std::string item_text(int dropdown, int item) {
    return dropdown == 0 ? kTypes[item] : dropdown == 1 ? std::to_string(item + 1) : dropdown == 2 ? kRequests[item] : dropdown == 3 ? kTimes[item] : kNights[item];
}

struct Tip { const char* header; const char* body; };
constexpr Tip kRowTips[]{
    {"Lobby Display Name", "Set the lobby name that all players can visually see!"},
    {"Lobby Type",
     "Choose how the lobby operates.\nPUBLIC: Public and visible in the Game Browser for all to join.\n"
     "UNLISTED: Public, but not visible in the Game Browser, while still allowing players to join via code and "
     "game invites.\nPRIVATE: Private lobby, only players directly invited may join.\nOFFLINE: Start a game alone, "
     "with players unable to join you."},
    {"Max Players", "Maximum player count for your lobby."},
    {"Request To Join",
     "Choose whether or not players must request your permission to enter your lobby.\nAUTOMATIC: Players are "
     "automatically accepted into your lobby, unless banned or blocked.\nMANUAL: Players send you a request to "
     "join, and you may accept or deny this before they enter."},
    {"Time", "Let the day pass, or keep it day, evening or night for everyone."},
    {"Night", "Normal: dim, with a moon.\nScary: you can barely see without a light."},
    {"Social Tags", "Optional tags for your lobby to assist with filtering."},
};

}  // namespace

LobbyMenu::LobbyMenu(Renderer& renderer, Audio& audio, const std::string& game, Session& session, std::string& name)
    : renderer_(renderer), audio_(audio), game_(game), session_(session), name_(name),
      knot_(renderer.load_png(game + "Assets/Textures/UI/knot_sep2.png")),
      unchecked_(renderer.load_png(game + "Assets/Textures/UI/checkbox_ui1.png")),
      checked_(renderer.load_png(game + "Assets/Textures/UI/checkbox_ui3.png")) {
    // a dropdown arrow: two small triangles
    std::array<std::uint8_t, 12 * 12 * 4> arrow{};
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 12; ++x) {
            const float half = y >= 1 && y <= 4 ? (y - 1) * 0.9f + 0.5f : y >= 7 && y <= 10 ? (10 - y) * 0.9f + 0.5f : -1;
            std::uint8_t* p = &arrow[(y * 12 + x) * 4];
            p[0] = p[1] = p[2] = 224;
            p[3] = std::abs(x - 5.5f) <= half ? 255 : 0;
        }
    arrow_ = renderer.load_rgba(arrow.data(), 12, 12);
    const std::string ui = game + "Assets/Textures/UI/";
    spinner_ = renderer.load_png(ui + "loading_dial.png");
    request_icon_ = renderer.load_png(ui + "request_icon2.png");
    dial_bg_ = renderer.load_png(ui + "playercount_dial_bg.png");
    dial_bar_ = renderer.load_png(ui + "playercount_dial_bg2.png");
    dial_block_ = renderer.load_png(ui + "playercount_dial_blocks_tiny.png");
    sounds_ = {audio.load(game + "Sounds/ui_swish.ogg"), audio.load(game + "Sounds/button_down.ogg"),
               audio.load(game + "Sounds/button_up.ogg")};
}

void LobbyMenu::resize(float scale, float pixels_w, float pixels_h, bool alt_font) {
    if (!font_ || scale != scale_ || alt_font != alt_font_) {
        font_.reset();
        font_ = std::make_unique<Font>(
            renderer_, game_ + (alt_font ? "Assets/Themes/unifont-16.0.01.otf" : "Assets/Themes/accid___.ttf"), 28,
            alt_font ? -2 : 2, scale);
        tiny_font_.reset();
        tiny_font_ = std::make_unique<Font>(
            renderer_, game_ + (alt_font ? "Assets/Themes/unifont-16.0.01.otf" : "Assets/Themes/accid___.ttf"), 18,
            alt_font ? -2 : 2, scale);
        alt_font_ = alt_font;
    }
    scale_ = scale;
    width_ = pixels_w / scale;
    height_ = pixels_h / scale;
}

bool LobbyMenu::ask_name(Screen then) {
    if (!name_.empty() && name_ != "Player") return false;
    screen_ = Screen::Name;
    field_ = Field::NewName;
    after_ = then;
    typed_.clear();
    hovered_ = pressed_ = {Kind::None, 0};
    return true;
}

void LobbyMenu::take_name() {
    const auto from = typed_.find_first_not_of(' ');
    if (from == std::string::npos) return;
    const std::string name = typed_.substr(from, typed_.find_last_not_of(' ') - from + 1);
    std::string lower = name;
    for (char& letter : lower) letter = char(std::tolower(static_cast<unsigned char>(letter)));
    if (lower == "player") return;  // that is the point
    name_ = name;
    if (named_) named_();
    if (after_ == Screen::Join) open_join();
    else open_create();
}

void LobbyMenu::open_create() {
    if (ask_name(Screen::Create)) return;
    screen_ = Screen::Create;
    field_ = Field::None;
    dropdown_ = -1;
    hovered_ = pressed_ = {Kind::None, 0};
}

void LobbyMenu::open_join() {
    if (ask_name(Screen::Join)) return;
    screen_ = Screen::Join;
    field_ = Field::None;
    dropdown_ = -1;
    hovered_ = pressed_ = {Kind::None, 0};
    pending_filter_ = dragging_ = -1;
    scroll_[0] = scroll_[1] = 0;
    refresh();
}

void LobbyMenu::message(const std::string& text, const std::string& button) {
    screen_ = Screen::Message;
    field_ = Field::None;
    message_ = text;
    button_ = button;
    hovered_ = pressed_ = {Kind::None, 0};
}

void LobbyMenu::close() {
    screen_ = Screen::None;
    field_ = Field::None;
}

std::vector<std::string> LobbyMenu::warnings_for(unsigned tags, int cap) {
    std::vector<std::string> out;
    if (tags & 1u << 6)
        out.push_back("The lobby you're attempting to join has been marked as 'Mature'. By clicking 'Accept' you "
                      "are aware this lobby's discussions could contain adult topics.");
    if (tags & 1u << 7 || cap > 12)
        out.push_back("The lobby you're attempting to join has been marked as 'Modded'. By clicking 'Accept' you "
                      "are aware this lobby's gameplay could not be accurate to a typical, intended gameplay "
                      "experience.");
    return out;
}

std::optional<LobbyConfig> LobbyMenu::take_host() { return std::exchange(host_, std::nullopt); }
std::optional<JoinRequest> LobbyMenu::take_join() { return std::exchange(join_, std::nullopt); }
bool LobbyMenu::take_cancel() { return std::exchange(cancel_, false); }

Rect LobbyMenu::panel() const {
    switch (screen_) {
        case Screen::Tags: return {0.32f * width_, 0.34f * height_, 0.36f * width_, 0.32f * height_};
        case Screen::Join: return {0.2f * width_, 0.2f * height_, 0.6f * width_, 0.6f * height_};
        case Screen::Warning: return {0.28f * width_, 0.3f * height_, 0.44f * width_, 0.4f * height_};
        case Screen::Message: return {0.32f * width_, 0.38f * height_, 0.36f * width_, 0.24f * height_};
        case Screen::Name: return {0.32f * width_, 0.34f * height_, 0.36f * width_, 0.32f * height_};
        // taller than the original by the rows for the time and the night
        default: return {0.2f * width_, 0.32f * height_, 0.6f * width_, 0.32f * height_ + 90};
    }
}

std::vector<LobbyMenu::Widget> LobbyMenu::widgets() const {
    std::vector<Widget> out;
    const Rect p = panel();
    const Rect inner{p.x + 24, p.y + 64, p.w - 48, p.h - 88};
    const Rect box = inner.inset(16);
    // a button hanging off the inner panel's bottom right corner
    const Rect overhang{inner.x + 0.818384f * inner.w - 0.496f, inner.y + 0.943198f * inner.h - 0.02f,
                        (1.03308f - 0.818384f) * inner.w, (1.16721f - 0.943198f) * inner.h};
    const Rect close{p.x + 0.974826f * p.w, p.y - 0.0360082f * p.h, 0.041704f * p.w - 0.04f,
                     0.121008f * p.h + 2.95f};
    switch (screen_) {
        case Screen::Create: {
            out.push_back({Kind::Close, 0, close});
            // the control's share of an HBox row after its label
            auto control = [&](int row, float label_ratio, float ratio) {
                const float w = std::floor((box.w - 4) * ratio / (ratio + label_ratio));
                return Rect{box.x + box.w - w, box.y + row * 45, w, 33.6f};
            };
            out.push_back({Kind::Field, 0, control(0, 4, 12.5f)});
            out.push_back({Kind::Dropdown, 0, control(1, 1.16f, 0.39f)});
            out.push_back({Kind::Dropdown, 1, control(2, 2.94f, 1)});
            out.push_back({Kind::Dropdown, 2, control(3, 2.94f, 1)});
            out.push_back({Kind::Dropdown, 3, control(4, 2.94f, 1)});
            out.push_back({Kind::Dropdown, 4, control(5, 2.94f, 1)});
            out.push_back({Kind::Tags, 0, control(6, 2.94f, 1)});
            out.push_back({Kind::Create, 0, overhang});
            if (dropdown_ >= 0)
                for (const Widget& w : std::vector<Widget>(out))
                    if (w.kind == Kind::Dropdown && w.index == dropdown_) {
                        const float item = std::floor(font_->height()) + 4;
                        const int across = columns(dropdown_);
                        const float wide = w.rect.w / float(across);
                        for (int i = 0; i < kItems[dropdown_]; ++i)
                            out.push_back({Kind::Item, i, {w.rect.x + float(i % across) * wide,
                                                           w.rect.y + w.rect.h + float(i / across) * item, wide, item}});
                    }
            break;
        }
        case Screen::Tags: {
            const float w = (box.w - 24) / 2, h = (box.h - 3 * 16) / 4;
            for (int i = 0; i < 8; ++i)
                out.push_back({Kind::Tag, i, {box.x + (i % 2) * (w + 24), box.y + (i / 2) * (h + 16), w, h}});
            out.push_back({Kind::Confirm, 0, {p.x + 0.76847f * p.w, p.y + 0.911074f * p.h, 170, 49}});
            break;
        }
        case Screen::Join: browser_widgets(out); break;
        case Screen::Message:
            out.push_back({Kind::Ok, 0, {p.x + p.w / 2 - 85, p.y + p.h - 72, 170, 49}});
            break;
        case Screen::Warning:
            out.push_back({Kind::Accept, 0, {p.x + p.w / 2 - 190, p.y + p.h - 72, 170, 49}});
            out.push_back({Kind::Decline, 0, {p.x + p.w / 2 + 20, p.y + p.h - 72, 170, 49}});
            break;
        case Screen::Name:
            out.push_back({Kind::Close, 0, close});
            out.push_back({Kind::Field, 3, {p.x + p.w / 2 - 190, p.y + p.h / 2 - 17, 380, 34}});
            out.push_back({Kind::Named, 0, {p.x + p.w / 2 - 85, p.y + p.h - 72, 170, 49}});
            break;
        case Screen::None: break;
    }
    return out;
}

const LobbyMenu::Widget* LobbyMenu::at(float x, float y, const std::vector<Widget>& all) const {
    for (auto it = all.rbegin(); it != all.rend(); ++it)
        if (it->rect.contains(x, y) && (it->clip.w == 0 || it->clip.contains(x, y))) return &*it;
    return nullptr;
}

void LobbyMenu::update(float dt, float mouse_x, float mouse_y, bool mouse_down) {
    if (!is_open()) return;
    time_ += dt;
    mouse_x_ = mouse_x / scale_;
    mouse_y_ = mouse_y / scale_;
    if (!mouse_down) pressed_ = {Kind::None, 0}, dragging_ = -1;
    searching_ = std::max(0.0f, searching_ - dt);
    // playercount_dial.gd: the two dials push each other along
    if (dragging_ == 0 || dragging_ == 1) {
        const float left = scroll_view(1).x + 10 + 16, width = 229;
        const int step = std::clamp(int(std::floor((mouse_x_ - left) / width * 32)), 0, 31);
        if (dragging_ == 0) {
            min_players_ = step;
            if (min_players_ >= max_players_) max_players_ = min_players_, dragging_ = 1;
        } else {
            max_players_ = step;
            if (max_players_ < min_players_) min_players_ = max_players_, dragging_ = 0;
        }
    } else if (dragging_ >= 2) {
        const int which = dragging_ - 2;
        const Rect view = scroll_view(which);
        const float tall = content_height(which);
        scroll_[which] = std::clamp((mouse_y_ - view.y) / view.h * tall - view.h / 2, 0.0f, std::max(0.0f, tall - view.h));
    }
    const float ease = std::min(1.0f, dt * 60 * 0.8f);
    dial_x_[0] += (float(min_players_) - dial_x_[0]) * ease;
    dial_x_[1] += (float(max_players_) - dial_x_[1]) * ease;
    const auto all = widgets();
    const Widget* w = at(mouse_x_, mouse_y_, all);
    const std::pair<Kind, int> now = w ? std::pair{w->kind, w->index} : std::pair{Kind::None, 0};
    if (now == hovered_) return;
    hovered_ = now;
    if (w && w->kind != Kind::Field && w->kind != Kind::Item) audio_.play(sounds_[kSwish], -8);
}

void LobbyMenu::press(float x, float y) {
    if (!is_open()) return;
    const auto all = widgets();
    const Widget* w = at(x / scale_, y / scale_, all);
    // a click anywhere else closes a dropdown
    if (dropdown_ >= 0 && (!w || w->kind != Kind::Item)) {
        dropdown_ = -1;
        return;
    }
    field_ = screen_ == Screen::Name ? Field::NewName : Field::None;  // the only thing to type in
    if (!w) return;
    pressed_ = {w->kind, w->index};
    if (w->kind == Kind::Field) field_ = Field(w->index + 1);
    else if (w->kind == Kind::Dropdown) dropdown_ = w->index;  // opens on press
    else if (w->kind == Kind::Dial) dragging_ = w->index;
    else if (w->kind == Kind::Scroll) dragging_ = 2 + w->index;
    if (w->kind != Kind::Field) audio_.play(sounds_[kDown], -8);
}

void LobbyMenu::release(float x, float y) {
    if (!is_open()) return;
    const auto all = widgets();
    const Widget* w = at(x / scale_, y / scale_, all);
    const auto was = std::exchange(pressed_, {Kind::None, 0});
    if (!w) return;
    if (w->kind == Kind::Item && dropdown_ >= 0) {
        choice_[dropdown_] = w->index;
        dropdown_ = -1;
    } else if (was == std::pair{w->kind, w->index} && w->kind != Kind::Field && w->kind != Kind::Dropdown) {
        audio_.play(sounds_[kUp], -8);
        activate(*w);
    }
}

void LobbyMenu::start_join() {
    std::string target = target_;
    std::erase(target, ' ');
    if (target.empty()) return;
    // six letters and digits are a lobby code
    const bool code = target.size() == 6 && std::all_of(target.begin(), target.end(),
                                                        [](unsigned char c) { return std::isalnum(c); });
    const std::size_t slash = target.find('/');  // address/CODE for a private lobby
    if (code) join_ = JoinRequest{"", target};
    else if (slash != std::string::npos) join_ = JoinRequest{target.substr(0, slash), target.substr(slash + 1)};
    else join_ = JoinRequest{target, ""};
}

void LobbyMenu::activate(const Widget& w) {
    switch (w.kind) {
        case Kind::Close: close(); break;
        case Kind::Tags: screen_ = Screen::Tags; break;
        case Kind::Tag: tags_ ^= 1u << w.index; break;
        case Kind::Confirm: screen_ = Screen::Create; break;
        case Kind::Create: {
            LobbyConfig config;
            config.host_name = name_;
            config.lobby_name = lobby_name_;
            config.type = LobbyType(choice_[0]);
            config.cap = choice_[1] + 1;
            config.auto_accept = choice_[2] == 0;
            config.tags = tags_;
            config.time = choice_[3];
            config.scary = choice_[4] == 1;
            host_ = config;
            break;
        }
        case Kind::Sort: sort_ = (sort_ + 1) % 3, ++shuffle_; break;
        case Kind::ShowFilters: filters_shown_ = !filters_shown_, scroll_[1] = 0; break;
        case Kind::HideFull: hide_full_ = !hide_full_; break;
        case Kind::MustMatch: must_match_ = !must_match_; break;
        case Kind::ShowNames: show_names_ = !show_names_; break;
        case Kind::Filter:
            // mature and modded ask first (_on_filter_mature_pressed)
            if (w.index >= 6 && !(filter_tags_ >> w.index & 1)) {
                pending_filter_ = w.index;
                warnings_ = {w.index == 6
                                 ? "By enabling this you accept that lobbies shown may contain adult topics."
                                 : "By enabling this you accept that lobbies shown may not work properly on your device."};
                screen_ = Screen::Warning;
            } else {
                filter_tags_ ^= 1u << w.index;
            }
            break;
        case Kind::Lobby:
            if (w.index < int(session_.listings().size())) {
                const LobbyListing& l = session_.listings()[w.index];
                warnings_ = warnings_for(l.tags, l.cap);
                waiting_ = l.address;
                if (warnings_.empty()) join_ = JoinRequest{waiting_, ""};
                else screen_ = Screen::Warning;
            }
            break;
        case Kind::Accept:
            if (!warnings_.empty()) warnings_.erase(warnings_.begin());
            if (warnings_.empty()) {
                if (pending_filter_ >= 0) filter_tags_ |= 1u << std::exchange(pending_filter_, -1);
                else join_ = JoinRequest{waiting_, ""};
                screen_ = Screen::Join;
            }
            break;
        case Kind::Decline:
            warnings_.clear();
            pending_filter_ = -1;
            screen_ = Screen::Join;
            break;
        case Kind::Join: start_join(); break;
        case Kind::Named: take_name(); break;
        case Kind::Refresh: refresh(); break;
        case Kind::Ok:
            cancel_ = true;
            close();
            break;
        default: break;
    }
}

void LobbyMenu::wheel(float steps) {
    if (screen_ != Screen::Join) return;
    for (int which = 0; which < 2; ++which) {
        const Rect view = scroll_view(which);
        if (!view.grown(16, 16).contains(mouse_x_, mouse_y_)) continue;
        scroll_[which] = std::clamp(scroll_[which] - steps * view.h / 8, 0.0f,
                                    std::max(0.0f, content_height(which) - view.h));
    }
}

void LobbyMenu::refresh() {
    searching_ = 1.2f;
    scroll_[0] = 0;
    ++shuffle_;
    session_.discover();
}

// _lobby_list_returned and the string filters Steam applies before it
std::vector<int> LobbyMenu::listed() const {
    std::vector<int> out;
    if (searching_ > 0) return out;
    const auto& all = session_.listings();
    const int most = max_players_ >= 31 ? 99 : max_players_ + 1;
    for (int i = 0; i < int(all.size()); ++i) {
        const LobbyListing& l = all[i];
        if (must_match_ ? l.tags != filter_tags_ : (l.tags & ~filter_tags_) != 0) continue;
        if (l.count < min_players_ + 1 || l.count > most) continue;
        if (hide_full_ && l.count >= l.cap) continue;
        out.push_back(i);
    }
    auto order = [&](int i) {
        if (sort_ == 0) return -long(all[i].count);
        if (sort_ == 1) return long(all[i].count);
        return long((std::uint64_t(all[i].id) * 2654435761u ^ shuffle_ * 40503u) % 100003);
    };
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) { return order(a) < order(b); });
    return out;
}

// the part of each scrolled panel that shows
Rect LobbyMenu::scroll_view(int scroller) const {
    const Rect p = panel();
    const float top = p.y + 0.18f * p.h + 16, height = 0.82f * p.h - 32;
    const Rect box = scroller == 0 ? Rect{p.x + 0.28f * p.w + 16, top, 0.72f * p.w - 32, height}
                                   : Rect{p.x + 16, top, 0.3f * p.w - 32, height};
    return box.inset(16);
}

float LobbyMenu::content_height(int scroller) const {
    if (scroller == 1) return filters_shown_ ? 342 + 274 + 8 + 34 : scroll_view(1).h;
    const int n = int(listed().size());
    return n ? n * 76.0f - 8 : 0;
}

void LobbyMenu::browser_widgets(std::vector<Widget>& out) const {
    const Rect p = panel();
    out.push_back({Kind::Close, 0, {p.x + 0.979167f * p.w, p.y - 17, 42, 42}});
    // code_join: a label, the box and the button, shared 4 : 1.5 : 1.5
    const Rect row{p.x + 32, p.y + 0.0661726f * p.h + 26, p.w - 64, 38};
    out.push_back({Kind::Field, 2, {row.x + 0.569853f * row.w, row.y, 0.209559f * row.w, row.h}});
    out.push_back({Kind::Join, 0, {row.x + 0.790441f * row.w, row.y, 0.209559f * row.w, row.h}});

    const Rect view = scroll_view(1);
    const bool bar = content_height(1) > view.h;
    const float x = view.x + 10, w = view.w - 20 - (bar ? 12 : 0), y = view.y - scroll_[1];
    auto add = [&](Kind kind, int index, Rect r) { out.push_back({kind, index, r, view}); };
    // the dials sit on a track between two 12 unit separators
    for (int i = 0; i < 2; ++i) add(Kind::Dial, i, {x + 16 + 229 / 32.0f * dial_x_[i], y + 42, 39.35f, 84});
    add(Kind::Sort, 0, {x, y + 196, w, 34});
    add(Kind::ShowFilters, 0, {x, y + 300, w, 34});
    if (filters_shown_) {
        const float half = std::floor((w - 10) / 2);
        for (int i = 0; i < 8; ++i)
            add(Kind::Filter, i, {x + (i % 2) * (half + 10), y + 342 + (i / 2) * 38, half, 34});
        add(Kind::HideFull, 0, {x, y + 342 + 164, w, 34});
        add(Kind::MustMatch, 0, {x, y + 342 + 202, w, 34});
        add(Kind::ShowNames, 0, {x, y + 342 + 240, w, 34});
    }
    add(Kind::Refresh, 0, {x, y + content_height(1) - 34, w, 34});
    if (bar) out.push_back({Kind::Scroll, 1, {view.x + view.w - 12, view.y, 12, view.h}});

    const Rect list = scroll_view(0);
    const std::vector<int> rows = listed();
    const bool more = content_height(0) > list.h;
    const float lw = list.w - (more ? 12 : 0);
    for (int n = 0; n < int(rows.size()); ++n) {
        const Rect r{list.x, list.y + n * 76 - scroll_[0], lw, 68};
        if (r.y + r.h < list.y || r.y > list.y + list.h) continue;
        // server_button's right hand box
        const bool request = session_.listings()[rows[n]].request;
        const float free = r.w - 32 - (request ? 30 : 20);
        const float button = std::floor(free * 0.45f / (request ? 2.2f : 1.95f));
        out.push_back({Kind::Lobby, rows[n], {r.x + r.w - 16 - button, r.y + 16, button, r.h - 32}, list});
    }
    if (more) out.push_back({Kind::Scroll, 0, {list.x + list.w - 12, list.y, 12, list.h}});
}

void LobbyMenu::draw_browser(std::vector<Quad>& out) {
    const Rect p = panel();
    const auto quad = [&](Rect r, Color color, float radius) { out.push_back(box_quad(r, scale_, color, radius)); };
    const auto image = [&](TextureId id, Rect r) { out.push_back(box_quad(id, r, scale_)); };
    const float line = std::floor(font_->height());
    const auto clip = [&](std::size_t from, Rect v) {
        for (std::size_t i = from; i < out.size(); ++i)
            out[i].clip_x = v.x * scale_, out[i].clip_y = v.y * scale_, out[i].clip_w = v.w * scale_,
            out[i].clip_h = v.h * scale_;
    };

    quad(p, kCream, 32);
    image(knot_, {std::floor(p.x + p.w / 2 - 256), std::floor(p.y + 27 - 32), 512, 64});
    text(out, "Join Game", p.x + 0.014f * p.w, p.y + 8, kGreen);
    const Rect code{p.x + 16, p.y + 0.0661726f * p.h + 16, p.w - 32, 0.1400014f * p.h - 32};
    quad(code, kTan, 32);
    text(out, "Join Game from Code or IP", code.x + 16, code.y + 10 + (38 - line) / 2, kGreen);
    for (int i = 0; i < 2; ++i) quad(scroll_view(i).grown(16, 16), kTan, 32);

    const auto all = widgets();
    auto lit = [&](const Widget& w) { return hovered_ == std::pair{w.kind, w.index} && pressed_ != hovered_; };
    auto down = [&](const Widget& w) { return hovered_ == std::pair{w.kind, w.index} && pressed_ == hovered_; };
    auto button = [&](const Widget& w, const std::string& label) {
        quad(w.rect.grown(lit(w) ? 3 : 2, lit(w) ? 1 : 0), lit(w) ? kOlive : kGreen, 12);
        centred(out, label, w.rect, down(w) ? kTan : kCream);
    };
    auto check = [&](const Widget& w, const std::string& label, bool on, bool red) {
        const Color normal = red ? kMature : kGreen, bright = red ? kMatureLit : kOlive;
        quad(w.rect.grown(lit(w) ? 3 : 2, lit(w) ? 1 : 0), lit(w) ? bright : normal, 12);
        image(on ? checked_ : unchecked_, {w.rect.x, w.rect.y + std::floor((w.rect.h - 24) / 2), 24, 24});
        text(out, label, w.rect.x + 25, w.rect.y + std::floor((w.rect.h - line) / 2), on ? kTan : kCream);
    };

    // the filters
    {
        const Rect view = scroll_view(1);
        const std::size_t first = out.size();
        const float x = view.x + 10, w = view.w - 20 - (content_height(1) > view.h ? 12 : 0), y = view.y - scroll_[1];
        centred(out, "Search Filters", {x, y, w, 34}, kGreen);
        centred(out, "Sort", {x, y + 154, w, 34}, kGreen);
        centred(out, "Filters", {x, y + 258, w, 34}, kGreen);
        const float track = x + 16;
        image(dial_bg_, {track, y + 42, 229, 84});
        const float from = (float(min_players_) / 32 + 0.05f) * 229;
        const float to = (float(max_players_) / 32 + 0.05f) * 229 + 229;
        image(dial_bar_, {track + from, y + 42, to - 229 - from, 84});
        for (const Widget& wi : all) {
            switch (wi.kind) {
                case Kind::Dial: {
                    const float grow = dragging_ == wi.index ? 1.1f : 1.0f;
                    const Rect r = wi.rect.grown(wi.rect.w * (grow - 1) / 2, wi.rect.h * (grow - 1) / 2);
                    const float side = std::min(r.w, r.h);
                    image(dial_block_, {r.x, r.y + (r.h - side) / 2, side, side});
                    const int value = wi.index == 0 ? min_players_ : max_players_;
                    centred(out, wi.index == 1 && value == 31 ? "ANY" : std::to_string(value + 1), r, kCream);
                    break;
                }
                case Kind::Sort:
                    button(wi, sort_ == 0 ? "Players: High to Low" : sort_ == 1 ? "Players: Low to High" : "Random");
                    break;
                case Kind::ShowFilters: button(wi, filters_shown_ ? "Hide Filters" : "Show Filters"); break;
                case Kind::Filter: {
                    const char* names[]{"Talkative", "Quiet", "Grinding", "Chill", "Silly", "Hardcore", "Mature", "Modded"};
                    check(wi, names[wi.index], filter_tags_ >> wi.index & 1, wi.index >= 6);
                    break;
                }
                case Kind::HideFull: check(wi, "Hide Full", hide_full_, false); break;
                case Kind::MustMatch: check(wi, "Must Match", must_match_, false); break;
                case Kind::ShowNames: check(wi, "Show Names", show_names_, false); break;
                case Kind::Refresh: button(wi, "REFRESH"); break;
                default: break;
            }
        }
        const std::string count = std::to_string(min_players_ + 1) + " - " +
                                  (max_players_ == 31 ? "ANY" : std::to_string(max_players_ + 1)) + " Players";
        centred(out, count, {track, y + 42 + 84 + 12 - line, 229, line}, kGreen);
        clip(first, view);
    }

    // the list
    const std::vector<int> rows = listed();
    {
        const Rect view = scroll_view(0);
        const std::size_t first = out.size();
        const float lw = view.w - (content_height(0) > view.h ? 12 : 0);
        if (rows.empty() && searching_ <= 0) text(out, "No Servers Found :(", view.x, view.y, kGreen);
        for (int n = 0; n < int(rows.size()); ++n) {
            const LobbyListing& l = session_.listings()[rows[n]];
            const Rect r{view.x, view.y + n * 76 - scroll_[0], lw, 68};
            if (r.y + r.h < view.y || r.y > view.y + view.h) continue;
            quad(r, kCream, 32);
            std::string name = l.host_name + "'s Lobby";
            if (show_names_ && !l.lobby_name.empty()) name = l.lobby_name;
            std::erase(name, '[');
            std::erase(name, ']');
            if (name.size() > 40) name = name.substr(0, 40) + "... ";
            text(out, name, r.x + 16, r.y + 6, kBrown);
            // the tags, in their own colours
            float tx = r.x + 16;
            const float ty = r.y + 40;
            auto small = [&](const std::string& s, Color color) {
                tiny_font_->draw(out, s, std::round(tx * scale_), std::round(ty * scale_), color);
                tx += tiny_font_->width(s);
            };
            const char* names[]{"Talkative", "Quiet", "Grinding", "Chill", "Silly", "Hardcore", "Mature (18+)", "Modded"};
            const unsigned tags = l.tags | (l.cap > 12 ? 1u << 7 : 0);
            bool any = false;
            for (int i = 0; i < 8; ++i) {
                if (!(tags >> i & 1)) continue;
                if (any) small(", ", kTan);
                small(names[i], i >= 6 ? kMature : kTan);
                any = true;
            }
            if (!any) small("(No Tags)", kTan);

            const Widget* join = nullptr;
            for (const Widget& w : all)
                if (w.kind == Kind::Lobby && w.index == rows[n]) join = &w;
            if (!join) continue;
            const bool off = l.count >= l.cap || !l.same_version;
            const std::string label = !l.same_version ? "Outdated" : l.request ? "Ask to Join" : "Join";
            if (off) centred(out, label, join->rect, kTan);
            else button(*join, font_->width(label) > join->rect.w ? "Ask" : label);
            float right = join->rect.x - 10;
            if (l.request) {
                const float free = r.w - 62, wide = std::floor(free * 0.25f / 2.2f);
                const float tall = std::min(36.0f, wide * 50 / 90);
                right -= wide;
                image(request_icon_, {right + (wide - tall * 1.8f) / 2, r.y + 16 + (36 - tall) / 2, tall * 1.8f, tall});
                right -= 10;
            }
            const std::string count = std::to_string(l.count) + "/" + std::to_string(l.cap);
            text(out, count, right - font_->width(count), r.y + (r.h - line) / 2, kGreen);
        }
        clip(first, view);
        if (searching_ > 0) {
            // 6 degrees a physics tick
            const Rect box = view.grown(16, 16);
            const float turn = time_ * 6.0f * 60 * 3.14159265f / 180, cx = box.x + box.w / 2, cy = box.y + box.h / 2;
            const float s = std::sin(turn), c = std::cos(turn);
            out.push_back(box_quad(spinner_, {cx - 51 * c + 51 * s, cy - 51 * s - 51 * c, 102, 102}, scale_));
            out.back().angle = turn;
            out.back().smooth = true;
        }
    }

    for (const Widget& w : all) {
        if (w.kind == Kind::Close) button(w, "X");
        else if (w.kind == Kind::Join) button(w, "Join Lobby");
        else if (w.kind == Kind::Scroll) {
            const Rect view = scroll_view(w.index);
            const float tall = content_height(w.index);
            quad(w.rect, kInk, 4);
            quad({w.rect.x, view.y + view.h * scroll_[w.index] / tall, 12, view.h * view.h / tall}, kGreen, 4);
        } else if (w.kind == Kind::Field) {
            const bool focused = field_ == Field(w.index + 1), ours = w.index == 1;
            quad(w.rect, ours ? kField : kGreen, ours ? 16 : 32);
            std::string s = field_text(Field(w.index + 1));
            Color color = ours ? kBrown : kCream;
            if (s.empty() && !focused) s = ours ? "Player" : "Code Here  ", color.a = 0.6f;
            while (!s.empty() && font_->width(s) > w.rect.w - 24) s.erase(s.begin());
            const float x = ours ? w.rect.x + 8 : w.rect.x + std::floor((w.rect.w - font_->width(s)) / 2);
            text(out, s, x, w.rect.y + std::floor((w.rect.h - line) / 2), color);
            if (focused && std::fmod(time_, 1.0f) < 0.5f)
                quad({x + font_->width(s) + 2, w.rect.y + 5, 2, w.rect.h - 10}, color, 0);
        }
    }

    // the tooltips of main_menu.tscn and server_button.tscn
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        const Widget& w = *it;
        if (!w.rect.contains(mouse_x_, mouse_y_) || (w.clip.w != 0 && !w.clip.contains(mouse_x_, mouse_y_))) continue;
        std::string head, body;
        const char* tag[]{"Talkative", "Quiet", "Grinding", "Chill", "Silly", "Hardcore", "Mature", "Modded"};
        switch (w.kind) {
            case Kind::Join:
                head = "Join Lobby from Code or IP", body = "Enter a lobby code to search this network, or a server's IP (with :port if you know it).";
                break;
            case Kind::Sort: head = "List Sort", body = "Click to swap between how the lobby list is sorted."; break;
            case Kind::ShowFilters:
                head = "Toggle Filters", body = "Open the lobby filter menu for additional search parameters.";
                break;
            case Kind::Filter:
                head = (w.index >= 6 ? std::string("Bonus Filter: ") : std::string("Filter: ")) + tag[w.index];
                body = std::string(w.index >= 6 ? "Must accept a brief popup to toggle this on. " : "") +
                       "Allows lobbies with the tag "" + tag[w.index] + "" to appear.";
                break;
            case Kind::HideFull: head = "Hide Full", body = "Hides lobbies that are at their allowed capacity."; break;
            case Kind::MustMatch:
                head = "Must Match Tags", body = "Only shows lobbies with exactly all the selected and unselected tags.";
                break;
            case Kind::ShowNames:
                head = "Toggle Names",
                body = "Swaps lobby names between a generic generated name and a user-created custom name.";
                break;
            case Kind::Lobby:
                if (session_.listings()[w.index].request)
                    head = "Ask to Join Lobby",
                    body = "This lobby has REQUESTS turned on, thus when joining you'll have to wait until they allow "
                           "you to enter!";
                else head = "Join Lobby", body = "Attempt to join this lobby!";
                break;
            default: continue;
        }
        draw_tooltip(out, *font_, head, body, mouse_x_, mouse_y_, width_, height_, scale_);
        break;
    }
}

std::string& LobbyMenu::field_text(Field field) {
    return field == Field::LobbyName    ? lobby_name_
           : field == Field::PlayerName ? name_
           : field == Field::NewName    ? typed_
                                        : target_;
}

void LobbyMenu::text_input(const char* utf8) {
    if (!wants_text()) return;
    std::string& s = field_text(field_);
    const std::size_t limit = field_ == Field::LobbyName ? 40 : field_ == Field::PlayerName || field_ == Field::NewName ? 24 : 64;
    for (const char* c = utf8; *c && s.size() < limit; ++c)
        if (*c >= 32 && *c < 127) s += *c;  // the fonts are ASCII only
}

void LobbyMenu::key(int code, bool control, const char* clipboard) {
    if (!is_open()) return;
    if (code == SDLK_ESCAPE) {
        if (dropdown_ >= 0) dropdown_ = -1;
        else if (screen_ == Screen::Tags) screen_ = Screen::Create;
        else if (screen_ == Screen::Warning) warnings_.clear(), screen_ = Screen::Join;
        else if (screen_ != Screen::Message) close();
        return;
    }
    if (!wants_text()) return;
    std::string& s = field_text(field_);
    if (code == SDLK_BACKSPACE && !s.empty()) s.pop_back();
    if (control && code == SDLK_V && clipboard) text_input(clipboard);
    if (code == SDLK_RETURN || code == SDLK_KP_ENTER) {
        if (field_ == Field::NewName) return take_name();
        if (field_ == Field::Target) start_join();
        field_ = Field::None;
    }
}

void LobbyMenu::text(std::vector<Quad>& out, const std::string& s, float x, float y, Color color) const {
    font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), color);
}

void LobbyMenu::centred(std::vector<Quad>& out, const std::string& s, Rect r, Color color) const {
    text(out, s, r.x + std::floor((r.w - font_->width(s)) / 2),
         r.y + std::floor((r.h - std::floor(font_->height())) / 2), color);
}

void LobbyMenu::draw(std::vector<Quad>& out) {
    if (!is_open()) return;
    const Color dim = rgb(kInk.r, kInk.g, kInk.b, 0.431373f);
    out.push_back(box_quad({0, 0, width_, height_}, scale_, dim));

    // the tag picker sits over the create game window, dimming it again
    const Screen screen = screen_;
    if (screen == Screen::Tags) {
        screen_ = Screen::Create;
        const auto hovered = std::exchange(hovered_, {Kind::None, 0});
        std::vector<Quad> below;
        const float mouse = std::exchange(mouse_x_, -1e6f);  // no tooltips from underneath
        draw(below);
        mouse_x_ = mouse;
        out.insert(out.end(), below.begin() + 1, below.end());
        hovered_ = hovered;
        screen_ = screen;
        out.push_back(box_quad({0, 0, width_, height_}, scale_, dim));
    }

    if (screen == Screen::Join) {
        draw_browser(out);
        return;
    }
    const Rect p = panel();
    const Rect inner{p.x + 24, p.y + 64, p.w - 48, p.h - 88};
    const Rect box = inner.inset(16);
    out.push_back(box_quad(p, scale_, kCream, 32));
    if (screen != Screen::Message && screen != Screen::Warning) out.push_back(box_quad(inner, scale_, kTan, 32));

    if (screen == Screen::Name)
        centred(out, "What should people call you?", {p.x, p.y, p.w, 71}, kGreen);
    if (screen == Screen::Create) {
        const Rect sep{p.x, p.y + 0.0380659f * p.h + 3.48f, p.w, 32.4f};
        out.push_back(box_quad(knot_, {std::floor(sep.x + sep.w / 2 - 256), std::floor(sep.y + sep.h / 2 - 32), 512, 64},
                               scale_));
        text(out, "Create Game", p.x + 0.014f * p.w, p.y + 15.3f, kGreen);
    }
    if (screen == Screen::Create) {
        const char* labels[]{"Lobby Display Name: ", "Type: ", "Max Players: ", "Request To Join: ", "Time: ", "Night: ", "Social Tags: "};
        for (int i = 0; i < 7; ++i) text(out, labels[i], box.x, box.y + i * 45 - 1, kGreen);
    } else if (screen == Screen::Tags) {
        centred(out, "Select \"Social Tags\" for your lobby. ", {p.x, p.y, p.w, 71}, kGreen);
    } else if (screen == Screen::Message) {
        centred(out, message_, {p.x, p.y + 16, p.w, p.h - 110}, kGreen);
    } else if (screen == Screen::Warning && !warnings_.empty()) {
        std::vector<std::string> lines{""};
        for (std::size_t from = 0; from < warnings_[0].size();) {
            const std::size_t end = std::min(warnings_[0].find(' ', from), warnings_[0].size());
            const std::string word = warnings_[0].substr(from, end - from);
            const std::string longer = lines.back().empty() ? word : lines.back() + " " + word;
            if (!lines.back().empty() && font_->width(longer) > p.w - 64) lines.push_back(word);
            else lines.back() = longer;
            from = end + 1;
        }
        const float step = std::floor(font_->height()) + 4;
        float y = p.y + (p.h - 90 - step * float(lines.size())) / 2;
        for (const std::string& line : lines) centred(out, line, {p.x, y, p.w, step}, kGreen), y += step;
    }

    const auto all = widgets();
    bool popup = false;
    for (const Widget& w : all) {
        const std::pair me{w.kind, w.index};
        const bool hover = hovered_ == me, down = pressed_ == me && hover, lit = hover && !down;
        const Rect r = w.rect;
        auto box_of = [&](Color normal, Color bright) {
            out.push_back(box_quad(r.grown(lit ? 3 : 2, lit ? 1 : 0), scale_, lit ? bright : normal, 12));
        };
        const Color font = down ? kTan : kCream;
        switch (w.kind) {
            case Kind::Close: box_of(kGreen, kOlive); centred(out, "X", r, font); break;
            case Kind::Create: box_of(kGreen, kOlive); centred(out, "Create Game", r, font); break;
            case Kind::Confirm: box_of(kGreen, kOlive); centred(out, "Confirm Tags", r, font); break;
            case Kind::Accept: box_of(kGreen, kOlive); centred(out, "Accept", r, font); break;
            case Kind::Decline: box_of(kGreen, kOlive); centred(out, "Cancel", r, font); break;
            case Kind::Ok: box_of(kGreen, kOlive); centred(out, button_, r, font); break;
            case Kind::Named: box_of(kGreen, kOlive); centred(out, "That's me", r, font); break;
            case Kind::Tags: {
                box_of(kGreen, kOlive);
                int count = 0;
                for (int i = 0; i < 8; ++i) count += tags_ >> i & 1;
                centred(out, std::to_string(count) + (screen == Screen::Create && count ? " Tag(s) Selected" : " Tags Selected"),
                        r, font);
                break;
            }
            case Kind::Dropdown:
                box_of(kGreen, kOlive);
                text(out, item_text(w.index, choice_[w.index]), r.x, r.y, kCream);
                out.push_back(box_quad(arrow_, {r.x + r.w - 14, r.y + std::floor((r.h - 12) / 2), 12, 12}, scale_));
                out.back().smooth = true;
                break;
            case Kind::Item: {
                if (!popup) {
                    const int across = columns(dropdown_);
                    const float h = float((kItems[dropdown_] + across - 1) / across) * r.h, wide = r.w * float(across);
                    out.push_back(box_quad({r.x - 2, r.y - 6, wide + 4, h + 6}, scale_, kGreen, 16));
                    out.push_back(box_quad({r.x - 2, r.y - 6, wide + 4, 22}, scale_, kGreen));
                    popup = true;
                }
                if (hover) out.push_back(box_quad({r.x - 2, r.y - 2, r.w + 4, r.h + 2}, scale_, kOlive, 16));
                text(out, item_text(dropdown_, w.index), r.x + 4, r.y + 3, kCream);
                break;
            }
            case Kind::Field: {
                out.push_back(box_quad(r, scale_, kField, 16));
                std::string s = field_text(Field(w.index + 1));
                const bool focused = field_ == Field(w.index + 1);
                Color color = kBrown;
                if (s.empty() && !focused) {
                    s = w.index == 0 ? lobby_placeholder() : w.index == 2 ? "ABC123 or IP address"
                        : w.index == 3 ? "your name" : "Player";
                    color.a = 0.6f;
                }
                while (!s.empty() && font_->width(s) > r.w - 12) s.erase(s.begin());
                text(out, s, r.x, r.y - 1, color);
                if (focused && std::fmod(time_, 1.0f) < 0.5f)
                    out.push_back(box_quad({r.x + (s.empty() ? 0 : font_->width(s)) + 2, r.y + 4, 2, r.h - 8}, scale_, kBrown));
                break;
            }
            case Kind::Tag: {
                const bool red = w.index >= 6, on = tags_ >> w.index & 1;
                box_of(red ? kMature : kGreen, red ? kMatureLit : kOlive);
                out.push_back(box_quad(on ? checked_ : unchecked_, {r.x, r.y + std::floor((r.h - 24) / 2), 24, 24}, scale_));
                centred(out, kTagNames[w.index], {r.x + 24, r.y, r.w - 24, r.h}, on ? kTan : kCream);
                break;
            }
            default: break;  // the browser's
        }
    }

    if (screen != Screen::Create || dropdown_ >= 0) return;
    for (int i = 0; i < 7; ++i) {
        const float control = box.x + box.w - std::floor((box.w - 4) * (i == 0 ? 12.5f / 16.5f : i == 1 ? 0.39f / 1.55f : 1 / 3.94f));
        if (Rect{box.x, box.y + i * 45, control - 4 - box.x, 33}.contains(mouse_x_, mouse_y_))
            draw_tooltip(out, *font_, kRowTips[i].header, kRowTips[i].body, mouse_x_, mouse_y_, width_, height_, scale_);
    }
}

}  // namespace chicago
