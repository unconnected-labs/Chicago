// positions and sizes are those of options_menu.tscn in the orignal's 1920x1080 "2d, expand" units,
// checked against Godot 3.5.2's control rects
#include "menus/options_menu.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "audio/voice.hpp"

namespace chicago {
namespace {

constexpr float kSeparation = 4;
constexpr Color kInactive = rgb(0.6f, 0.5f, 0.4f);  // modulate of the other tabs

struct ChoiceText {
    const char* label;
    std::vector<const char*> items;
    const char* header;  // tooltip on the label, if any
    const char* body;
};

const ChoiceText& choice_text(int choice) {
    static const std::array<ChoiceText, kChoiceCount> all{{
        {"Display Resolution: ", {}, nullptr, nullptr},
        {"Fullscreen: ", {"Windowed", "Windowed Borderless", "Fullscreen"}, nullptr, nullptr},
        {"Vsync: ", {"Vsync Disabled", "VSync Enabled"}, nullptr, nullptr},
        {"Resizable Window: ", {"Disabled", "Enabled"}, nullptr, nullptr},
        {"FPS Limit: ", {"30", "60", "120", "Unlimited"}, nullptr, nullptr},
        {"Water Quality: ", {"Low Quality", "High Quality"}, nullptr, nullptr},
        {"View Distance:", {"Unlimited", "Medium", "Low", "Scary"}, nullptr, nullptr},
        {"Pixelization: ",
         {"No Pixelization", "Default Pixelization", "Extreme Pixelization", "WTF Pixelization"}, nullptr, nullptr},
        {"Reel Bars: ", {"Stepped", "Smooth"}, "Reel Bars",
         "How the bars of the fishing minigame move. Stepped is the original. Looks only."},
        {"Griefable: ", {"Allowed", "Disallowed"}, "Griefable",
         "Allows or Disallows being affected, punched, or knocked around by other players."},
        {"Toggle Sprint: ", {"Disabled", "Enabled"}, "Sprint Toggle",
         " Permanantly toggles sprint when pressing the sprint key, instead of on-hold."},
        {"Disable Chalk: ", {"Show Chalk", "Hide Chalk"}, "Disable Chalk", "Hides all Chalk drawing zones."},
        {"Chat Filter: ", {"Filter Off", "Filter On"}, "Chat Filter",
         "Adds a rudimentary chat filter to the game, preventing some words from appearing in the chat or in bubbles."},
        {"Catch Bell: ", {"Bell Off", "Bell On"}, "Catch Bell", "Makes a brief ringing sound upon catching a fish."},
        {"Close Mailbox: ", {"Mail Active", "Mail In-Active"}, "Close Mailbox",
         "Automatically denies all letters when they enter your inbox."},
        {"Autoclick: ", {"Disabled", "Active"}, "Autoclick",
         "[The game is NOT intended to be played with this active.]\nAn accessibility feature which rapidly "
         "destroys the barriers automatically during the fishing minigame. "},
        {"Alternate Font: ", {"Default Font", "Alternate Font"}, "Alternate Font",
         "Swap all fonts in the game to an alternate font. \n(Note: Non-English characters are still not supported "
         "100% fully.)"},
        {"Invert Mouse: ", {"No Invert", "X Invert", "Y Invert", "XY Invert"}, nullptr, nullptr},
        {"Voice Chat: ", {"Disabled", "Enabled"}, "Voice Chat",
         "Talk and be heard in a lobby. Disabled, your microphone is never opened and no one is heard."},
        {"Voice Input: ", {"Push to Talk", "Open Mic"}, "Voice Input",
         "Push to Talk sends your voice only while its key or the mic button is held. Open Mic sends it whenever you make a sound."},
        {"Hear Voices: ", {"Nearby", "Everyone"}, "Hear Voices",
         "Nearby: voices fade with distance. Everyone: the whole area is as loud as standing beside you."},
        {"Discord Status: ", {"Hidden", "Shown"}, "Discord Status",
         "Shows on your Discord profile that you are playing, and whether you are at the menu, fishing, or fishing in the "
         "rain. Hidden, the game never talks to Discord."},
        {"Microphone: ", {}, "Microphone",  // its items are whats plugged in
         "The microphone voice chat listens to. Default follows your system's choice."},
        {"Gyro Look: ", {"Disabled", "Enabled"}, "Gyro Look",
         "Controllers with a gyroscope move your head as you tilt and turn them. Click the left stick to swap to your hips."},
    }};
    return all[choice];
}

int item_count(int choice) {
    return choice == kResolution ? int(kResolutions.size()) : int(choice_text(choice).items.size());
}

std::string item_text(int choice, int item) {
    if (choice != kResolution) return choice_text(choice).items[item];
    return std::to_string(kResolutions[item].w) + "x" + std::to_string(kResolutions[item].h);
}

constexpr std::array<const char*, kSliderCount> kSliderLabels{
    "Master Volume: ", "Sound Effect Volume: ", "Music Volume: ", "Instrument Volume: ", "Look Sensitivity: ", "Voice Volume: "};
constexpr const char* kAltFishingBody = "Alternate button for use during the Fishing Minigame.";
constexpr const char* kCredits[]{
    "Credits:", "", "Some Fish/Face Sprites: @zucchinifuzz",
    "Some Fish/Graphic Tshirt Designs/Models: @mungeons", "Some Fish/Face Sprites: @aboxartist",
    "Some Face Sprites: @applescruffart", "Some Face Sprites: @roawayart", "Some Graphic T Designs: @roonefox",
    "External Support: @skuise", "Player Voice: @monostb", "Additional Music Tracks: Floombo",
    "Royalty Free Boombox Music: Kevin MacLeod (incompetech.com) ",
    "(Licensed under Creative Commons: By Attribution 3.0 License)", "Everything Else: west, AKA lamedev",
    "@westthewerst"};
constexpr std::array<const char*, 3> kTabNames{"Main", "Controls", "Misc"};

// godots default OptionButton arrow (Godot Engine, MIT licence), just the alpha
constexpr std::uint8_t kArrow[144]{
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 96, 96, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 43, 244, 244, 43, 0, 0, 0, 0,
    0, 0, 0, 11, 213, 255, 255, 213, 11, 0, 0, 0,
    0, 0, 0, 159, 255, 255, 255, 255, 159, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 159, 255, 255, 255, 255, 159, 0, 0, 0,
    0, 0, 0, 11, 213, 255, 255, 213, 11, 0, 0, 0,
    0, 0, 0, 0, 43, 244, 244, 43, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 96, 96, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

enum Sound { kSwish, kDown, kUp };

Color modulate(Color a, Color b) { return {a.r * b.r, a.g * b.g, a.b * b.b, a.a * b.a}; }

}  // namespace

OptionsMenu::OptionsMenu(Renderer& renderer, Audio& audio, const std::string& game_dir, Options& saved,
                         std::function<void()> on_apply)
    : renderer_(renderer), audio_(audio), game_(game_dir), saved_(saved), selected_(saved),
      on_apply_(std::move(on_apply)), grabber_(renderer.load_png(game_dir + "Assets/Textures/UI/scrollbar.png")) {
    std::array<std::uint8_t, 144 * 4> arrow;
    for (int i = 0; i < 144; ++i) {
        arrow[i * 4] = arrow[i * 4 + 1] = arrow[i * 4 + 2] = 224;
        arrow[i * 4 + 3] = kArrow[i];
    }
    arrow_ = renderer.load_rgba(arrow.data(), 12, 12);
    sounds_ = {audio.load(game_ + "Sounds/ui_swish.ogg"), audio.load(game_ + "Sounds/button_down.ogg"),
               audio.load(game_ + "Sounds/button_up.ogg")};
    select_saved();
}

void OptionsMenu::resize(float scale, float pixels_w, float pixels_h) {
    const bool alt = saved_.choice[kAltFont] == 1;
    if (!font_ || scale != scale_ || alt != alt_font_) {
        font_.reset();
        font_ = std::make_unique<Font>(renderer_,
                                       game_ + (alt ? "Assets/Themes/unifont-16.0.01.otf" : "Assets/Themes/accid___.ttf"),
                                       28, alt ? -2 : 2, scale);
        alt_font_ = alt;
    }
    scale_ = scale;
    width_ = pixels_w / scale;
    height_ = pixels_h / scale;
    clamp_scroll();
}

// _set_selections_to_save: unapplied choices are dropped
void OptionsMenu::select_saved() {
    selected_ = saved_;
    const auto mic = std::find(mics_.begin(), mics_.end(), saved_.mic);
    selected_.choice[kMicrophone] = mic == mics_.end() ? 0 : int(mic - mics_.begin());
    for (int i = 0; i < kKeyCount; ++i)
        if (saved_.keys[i] != bindings()[i].key) remap_.queued[i] = saved_.keys[i];
    remap_.apply();
}

void OptionsMenu::open() {
    // whats plugged in right now, and the saved one even if its not, so applying keeps it
    mics_ = {""};
    for (const std::string& name : VoiceChat::microphones()) mics_.push_back(name);
    if (std::find(mics_.begin(), mics_.end(), saved_.mic) == mics_.end()) mics_.push_back(saved_.mic);
    select_saved();
    open_ = true;
    tab_ = 0;
    dropdown_ = -1;
    hovered_ = pressed_ = {};
}

int OptionsMenu::choices_of(int choice) const {
    if (choice == kMicrophone) return int(mics_.size());
    return thumbs_ && choice == kFpsLimit ? 2 : item_count(choice);
}

std::string OptionsMenu::label_of(int choice, int item) const {
    if (choice != kMicrophone) return item_text(choice, item);
    std::string name = item >= 0 && item < int(mics_.size()) ? mics_[std::size_t(item)] : "";
    if (name.empty()) return "Default";
    // device names run long, cut to what the button holds
    const Layout l = layout();
    for (const Line& line : l.lines)
        if (line.type == Row::Choice && line.id == kMicrophone && font_) {
            const float room = control_rect(l, line).w - 24;
            if (font_->width(name) <= room) break;
            while (!name.empty() && font_->width(name + "...") > room) name.pop_back();
            name += "...";
        }
    return name;
}

OptionsMenu::Layout OptionsMenu::layout() const {
    Layout l;
    l.panel = {0.3f * width_, 0.2f * height_, 0.4f * width_, 0.6f * height_};
    l.view = l.panel.inset(32);
    if (tab_ == 1) l.view.h = 0.964f * l.panel.h - 64;

    const float f = font_ ? font_->height() : 33.6f, row = std::floor(f);
    float y = 0;
    bool first = true;
    auto add = [&](Row type, int id, float h) {
        if (!first) y += kSeparation;
        first = false;
        l.lines.push_back({type, id, y, h});
        y += h;
    };
    const float slider_row = row - 6 + 32;
    if (tab_ == 0) {
        add(Row::Name, 0, row);
        add(Row::Gap, 0, 16);
        for (int c = thumbs_ ? kFpsLimit : kResolution; c <= kReelBars; ++c) add(Row::Choice, c, row);
        add(Row::Gap, 0, 16);
        add(Row::Heading, 0, row);
        for (int s = kMainVolume; s <= kInstrumentVolume; ++s) add(Row::Slider, s, slider_row);
        add(Row::Gap, 0, 16);
        for (int c = kVoice; c <= kVoiceReach; ++c) {
            add(Row::Choice, c, row);
#ifndef __ANDROID__
            if (c == kVoiceMode) add(Row::Choice, kMicrophone, row);
#endif
        }
        add(Row::Slider, kVoiceVolume, slider_row);
        add(Row::Gap, 0, 16);
        add(Row::Heading, 1, row);
        for (int c = kPunchable; c <= kAltFont; ++c)
            if (!thumbs_ || c != kSprintToggle) add(Row::Choice, c, row);  // no sprint key to toggle
#ifndef __ANDROID__
        add(Row::Choice, kDiscord, row);
#endif
        add(Row::Gap, 0, 48);
    } else if (tab_ == 1) {
        add(Row::Slider, kSensitivity, slider_row);
        add(Row::Choice, kInvert, row);
        add(Row::Choice, kGyro, row);
        if (!thumbs_) {
            add(Row::Gap, 0, 16);
            add(Row::Heading, 2, row);
            for (int k = 0; k < kKeyCount; ++k) add(Row::Key, k, row);
        }
    } else {
        const int count = int(std::size(kCredits));
        add(Row::Text, 0, count * f + (count - 1) * 3);
    }
    l.content = y;
    return l;
}

float OptionsMenu::max_scroll(const Layout& l) const { return std::max(0.0f, l.content - l.view.h); }

void OptionsMenu::clamp_scroll() {
    const Layout l = layout();
    scroll_[tab_] = std::clamp(scroll_[tab_], 0.0f, max_scroll(l));
}

// a row of the VBoxContainer: separators of 6 either side, 4 apart
Rect OptionsMenu::line_rect(const Layout& l, const Line& line) const {
    const float bar = l.content > l.view.h ? 12.0f : 0.0f;
    return {l.view.x + 10, l.view.y + line.y - std::floor(scroll_[tab_]), l.view.w - bar - 20, line.h};
}

// the widget on the right of a row
Rect OptionsMenu::control_rect(const Layout& l, const Line& line) const {
    const Rect r = line_rect(l, line);
    const float shared = r.w - kSeparation;
    const float stretch = line.type == Row::Choice ? 0.75f : line.type == Row::Key ? 0.35f : 1.0f;
    const float label = std::floor(shared / (1 + stretch));
    Rect out{r.x + label + kSeparation, r.y, r.w - label - kSeparation, line.h};
    if (line.type == Row::Slider) out = {out.x, r.y + line.h - 32, out.w, 32};
    return out;
}

Rect OptionsMenu::tab_rect(const Layout& l, int tab) const {
    constexpr float left[]{0, 0.161458f, 0.322917f}, right[]{0.161736f, 0.323194f, 0.484653f};
    const Rect p = l.panel;
    return {p.x + left[tab] * p.w, p.y - 0.06f * p.h, (right[tab] - left[tab]) * p.w, 121 * p.h / 648};
}

Rect OptionsMenu::close_rect(const Layout& l) const {
    const Rect p = l.panel;
    return {p.x + 0.898438f * p.w, p.y - 0.0493827f * p.h, (1.03507f - 0.898438f) * p.w,
            (0.0319382f + 0.0493827f) * p.h};
}

Rect OptionsMenu::reset_rect(const Layout& l) const {
    const Rect p = l.panel;
    const float x = p.x + 0.307292f * p.w, w = (1.03117f - 0.307292f) * p.w;
    return {x, p.y + 0.927469f * p.h, std::floor((w - 13) / 2.49f), (1.0404f - 0.927469f) * p.h};
}

Rect OptionsMenu::apply_rect(const Layout& l) const {
    const Rect r = reset_rect(l);
    const float right = l.panel.x + 1.03117f * l.panel.w;
    return {r.x + r.w + 13, r.y, std::floor(right - r.x - r.w - 13), r.h};
}

Rect OptionsMenu::confirm_panel() const { return {0.35f * width_, 0.35f * height_, 0.3f * width_, 0.3f * height_}; }

Rect OptionsMenu::confirm_button(int index) const {
    const Rect p = confirm_panel();
    const float x = p.x + 0.2f * p.w, w = 0.6f * p.w, first = std::floor((w - 24) / 2);
    const float y = p.y + 0.72f * p.h, h = 0.1f * p.h;
    return index == 0 ? Rect{x, y, first, h} : Rect{x + first + 24, y, std::ceil(w - 24 - first), h};
}

// below its button, moved up if it would leave the screen
Rect OptionsMenu::popup_rect(const Layout& l) const {
    const float item = std::floor(font_->height()) + 4;
    for (const Line& line : l.lines) {
        if (line.type != Row::Choice || line.id != dropdown_) continue;
        const Rect button = control_rect(l, line);
        const float h = choices_of(dropdown_) * item;
        const float y = std::max(0.0f, std::min(button.y + font_->height(), height_ - h));
        return {button.x, y, button.w, h};
    }
    return {};
}

Rect OptionsMenu::item_rect(const Layout& l, int item) const {
    const Rect p = popup_rect(l);
    const float h = std::floor(font_->height()) + 4;
    return {p.x, p.y + item * h, p.w, h};
}

Rect OptionsMenu::scroll_grabber(const Layout& l) const {
    const float top = l.view.h * scroll_[tab_] / l.content, h = l.view.h * l.view.h / l.content;
    return {l.view.x + l.view.w - 12, l.view.y + top, 12, h};
}

OptionsMenu::Hit OptionsMenu::hit(float x, float y) const {
    const Layout l = layout();
    if (confirming_) {
        if (confirm_button(0).contains(x, y)) return {Kind::Deny};
        if (confirm_button(1).contains(x, y)) return {Kind::Confirm};
        return {};
    }
    if (dropdown_ >= 0) {
        for (int i = 0; i < choices_of(dropdown_); ++i)
            if (item_rect(l, i).contains(x, y)) return {Kind::Item, i};
        return {};
    }
    if (reset_rect(l).contains(x, y)) return {Kind::Reset};
    if (apply_rect(l).contains(x, y)) return {Kind::Apply};
    if (close_rect(l).contains(x, y)) return {Kind::Close};
    if (l.content > l.view.h && Rect{l.view.x + l.view.w - 12, l.view.y, 12, l.view.h}.contains(x, y))
        return {Kind::Scrollbar};
    if (l.view.contains(x, y))
        for (const Line& line : l.lines) {
            if (line.type != Row::Choice && line.type != Row::Slider && line.type != Row::Key && line.type != Row::Name)
                continue;
            if (!control_rect(l, line).contains(x, y)) continue;
            const Kind kind = line.type == Row::Name     ? Kind::Name
                              : line.type == Row::Choice ? Kind::Dropdown
                              : line.type == Row::Slider ? Kind::Slider : Kind::Key;
            return {kind, line.id};
        }
    // the tab buttons reach behind the window, which covers their lower part
    for (int i = 0; i < kTabs; ++i) {
        const Rect t = tab_rect(l, i);
        if (t.contains(x, y) && y < l.panel.y + 16) return {Kind::Tab, i};
    }
    return {};
}

void OptionsMenu::slide(float x) {
    const Layout l = layout();
    for (const Line& line : l.lines) {
        if (line.type != Row::Slider || line.id != pressed_.index) continue;
        const Rect r = control_rect(l, line);
        const int low = slider_min(Slider(line.id)), high = slider_max(Slider(line.id));
        const float ratio = std::clamp((x - r.x - 16) / (r.w - 32), 0.0f, 1.0f);
        selected_.slider[line.id] = low + int(std::lround(ratio * (high - low)));
    }
}

void OptionsMenu::update(float dt, float mouse_x, float mouse_y, bool mouse_down) {
    if (!open_) return;
    mouse_x_ = mouse_x / scale_;
    mouse_y_ = mouse_y / scale_;
    if (confirming_) {
        for (second_ += dt; second_ >= 1 && confirming_; second_ -= 1)
            if (--countdown_ <= -1) deny();
    }
    if (mouse_down && pressed_.kind == Kind::Slider) slide(mouse_x_);
    if (mouse_down && pressed_.kind == Kind::Scrollbar) {
        const Layout l = layout();
        scroll_[tab_] = (mouse_y_ - drag_offset_ - l.view.y) * l.content / l.view.h;
        clamp_scroll();
    }
    if (!mouse_down) pressed_ = {};
    const Hit now = hit(mouse_x_, mouse_y_);
    if (now != hovered_) {
        hovered_ = now;
        // the nodes with ui_generic_button.gd
        const bool scripted = now.kind == Kind::Tab || now.kind == Kind::Close || now.kind == Kind::Reset ||
                              now.kind == Kind::Apply || now.kind == Kind::Slider ||
                              (now.kind == Kind::Dropdown && now.index != kInvert);
        if (scripted) audio_.play(sounds_[kSwish], -8);
    }
}

void OptionsMenu::press(float x, float y) {
    if (!open_) return;
    mouse_x_ = x / scale_;
    mouse_y_ = y / scale_;
    const Hit on = hit(mouse_x_, mouse_y_);
    if (on.kind == Kind::Name && !confirming_ && dropdown_ < 0) {
        naming_ = true;
        return;
    }
    end_naming();
    if (dropdown_ >= 0) {
        if (on.kind == Kind::Item) pressed_ = on;
        else dropdown_ = -1;  // a click outside only closes it
        return;
    }
    pressed_ = on;
    const bool clicks = on.kind == Kind::Tab || on.kind == Kind::Close || on.kind == Kind::Reset ||
                        on.kind == Kind::Apply || (on.kind == Kind::Dropdown && on.index != kInvert);
    if (clicks) audio_.play(sounds_[kDown], -8);
    if (on.kind == Kind::Dropdown) dropdown_ = on.index;  // opens on press
    if (on.kind == Kind::Slider) slide(mouse_x_);
    if (on.kind == Kind::Scrollbar) {
        const Layout l = layout();
        const Rect grabber = scroll_grabber(l);
        if (mouse_y_ >= grabber.y && mouse_y_ < grabber.y + grabber.h) {
            drag_offset_ = mouse_y_ - grabber.y;
        } else {
            scroll_[tab_] += mouse_y_ < grabber.y ? -l.view.h : l.view.h;  // a page
            clamp_scroll();
            pressed_ = {};
        }
    }
}

void OptionsMenu::release(float x, float y) {
    if (!open_) return;
    mouse_x_ = x / scale_;
    mouse_y_ = y / scale_;
    const Hit on = hit(mouse_x_, mouse_y_);
    if (dropdown_ >= 0) {
        // either a click on an item, or a drag from the button onto one
        if (on.kind == Kind::Item) {
            selected_.choice[dropdown_] = on.index;
            dropdown_ = -1;
        }
        pressed_ = {};
        return;
    }
    const bool clicks = pressed_.kind == Kind::Tab || pressed_.kind == Kind::Close ||
                        pressed_.kind == Kind::Reset || pressed_.kind == Kind::Apply;
    if (clicks) audio_.play(sounds_[kUp], -8);
    const Hit was = pressed_;
    pressed_ = {};
    if (was == on) activate(on);
}

void OptionsMenu::activate(Hit on) {
    switch (on.kind) {
        case Kind::Tab: tab_ = on.index; clamp_scroll(); break;
        case Kind::Close: end_naming(), open_ = false; break;
        case Kind::Reset: reset(); break;
        case Kind::Apply: apply(false); break;
        case Kind::Key: remap_.press(on.index); break;
        case Kind::Deny: deny(); break;
        case Kind::Confirm: confirming_ = false; break;
        default: break;
    }
}

void OptionsMenu::wheel(float x, float y, float steps) {
    if (!open_ || confirming_ || steps == 0) return;
    const Hit on = hit(x / scale_, y / scale_);
    if (dropdown_ >= 0) return;
    if (on.kind == Kind::Slider) {
        const int low = slider_min(Slider(on.index)), high = slider_max(Slider(on.index));
        int& value = selected_.slider[on.index];
        value = std::clamp(value + (steps > 0 ? 1 : -1), low, high);
        return;
    }
    const Layout l = layout();
    if (!l.view.contains(x / scale_, y / scale_)) return;
    scroll_[tab_] -= steps * l.view.h / 8;
    clamp_scroll();
}

void OptionsMenu::end_naming() {
    if (!naming_) return;
    naming_ = false;
    if (name_ && name_->empty()) *name_ = "Player";
    if (renamed_) renamed_();
}

void OptionsMenu::text_input(const char* utf8) {
    if (!wants_text() || !name_) return;
    for (const char* c = utf8; *c && name_->size() < 24; ++c)
        if (*c >= 32 && *c < 127) *name_ += *c;  // the fonts are ASCII only
}

void OptionsMenu::edit_key(int code) {
    if (!wants_text() || !name_) return;
    if (code == SDLK_BACKSPACE && !name_->empty()) name_->pop_back();
    if (code == SDLK_RETURN || code == SDLK_KP_ENTER || code == SDLK_ESCAPE) end_naming();
}

void OptionsMenu::key(int scancode) {
    if (open_ && !confirming_) remap_.key(scancode);
}

void OptionsMenu::back() {
    if (!open_ || confirming_) return;
    if (dropdown_ >= 0) dropdown_ = -1;
    else end_naming(), open_ = false;
}

void OptionsMenu::reset() {
    const Options defaults;
    selected_.choice = defaults.choice;
    selected_.slider = defaults.slider;
    remap_.reset();
}

// _apply_selections
void OptionsMenu::apply(bool denied) {
    const int resolution = selected_.choice[kResolution];
    if (saved_.choice[kResolution] != resolution) {
        old_resolution_ = saved_.choice[kResolution];
        saved_.choice[kResolution] = resolution;
        confirming_ = true;
        countdown_ = 19;
        second_ = 0;
    }
    remap_.apply();
    saved_.choice = selected_.choice;
    saved_.slider = selected_.slider;
    if (denied) saved_.choice[kResolution] = old_resolution_;
    saved_.keys = remap_.set;
    saved_.mic = mics_[std::size_t(std::clamp(selected_.choice[kMicrophone], 0, int(mics_.size()) - 1))];
    on_apply_();
}

void OptionsMenu::deny() {
    if (!confirming_) return;
    confirming_ = false;
    apply(true);
    selected_.choice[kResolution] = old_resolution_;
}

void OptionsMenu::text(std::vector<Quad>& out, const Font& font, const std::string& s, float x, float y,
                       Color color) const {
    font.draw(out, s, x * scale_, y * scale_, color);
}

void OptionsMenu::centred(std::vector<Quad>& out, const std::string& s, Rect r, Color color) const {
    text(out, *font_, s, r.x + std::floor((r.w - font_->width(s)) / 2), r.y + std::floor((r.h - std::floor(font_->height())) / 2),
         color);
}

void OptionsMenu::button(std::vector<Quad>& out, Rect r, Hit me, const std::string& label, bool toggled) const {
    const bool hover = hovered_ == me, down = toggled || (pressed_ == me && hover);
    const bool lit = hover && !down;
    out.push_back(box_quad(r.grown(lit ? 3 : 2, lit ? 1 : 0), scale_, lit ? kOlive : kGreen, 12));
    if (!label.empty()) centred(out, label, r, down ? kTan : kCream);
}

void OptionsMenu::draw(std::vector<Quad>& out) {
    if (!open_) return;
    const Layout l = layout();
    const float f = font_->height(), row = std::floor(f);
    out.push_back(box_quad({0, 0, width_, height_}, scale_, rgb(kInk.r, kInk.g, kInk.b, 0.313726f)));

    // tabs sit behind the window
    for (int i = 0; i < kTabs; ++i) {
        const Rect t = tab_rect(l, i);
        const Color shade = i == tab_ ? Color{} : kInactive;
        out.push_back(box_quad(t, scale_, modulate(kCream, shade), 32));
        text(out, *font_, kTabNames[i], t.x + std::floor((t.w - font_->width(kTabNames[i])) / 2), t.y,
             modulate(kGreen, shade));
    }
    out.push_back(box_quad(l.panel, scale_, kCream, 32));
    out.push_back(box_quad(l.panel.inset(16), scale_, kTan, 32));

    const std::size_t content_start = out.size();
    for (const Line& line : l.lines) {
        const Rect r = line_rect(l, line);
        if (r.y + r.h < l.view.y - 40 || r.y > l.view.y + l.view.h) {
            if (line.type != Row::Text) continue;
        }
        // labels are centred in their row and, a fraction taller, start a unit above it
        const float label_y = r.y + std::floor((r.h - row) / 2) - 1;
        switch (line.type) {
            case Row::Choice: {
                text(out, *font_, thumbs_ && line.id == kInvert ? "Invert Look: " : choice_text(line.id).label, r.x, label_y, kGreen);
                const Rect c = control_rect(l, line);
                const Hit me{Kind::Dropdown, line.id};
                button(out, c, me, "");
                text(out, *font_, label_of(line.id, thumbs_ && line.id == kFpsLimit && selected_.choice[line.id] > 1 ? 0
                                        : selected_.choice[line.id]), c.x, c.y, kCream);
                out.push_back(box_quad(arrow_, {c.x + c.w - 14, c.y + std::floor((c.h - 12) / 2), 12, 12}, scale_));
                out.back().smooth = true;
                break;
            }
            case Row::Slider: {
                text(out, *font_, kSliderLabels[line.id], r.x, label_y, kGreen);
                const Rect c = control_rect(l, line);
                const std::string value = std::to_string(selected_.slider[line.id]) +
                                          (line.id == kSensitivity ? "" : "%");
                text(out, *font_, value, c.x + c.w - font_->width(value), r.y - 1, kGreen);
                out.push_back(box_quad({c.x, c.y + 13, c.w, 6}, scale_, kInk, 8));
                const int low = slider_min(Slider(line.id)), high = slider_max(Slider(line.id));
                const float ratio = float(selected_.slider[line.id] - low) / float(high - low);
                out.push_back(box_quad(grabber_, {c.x + ratio * (c.w - 32), c.y, 32, 32}, scale_));
                out.back().smooth = true;
                break;
            }
            case Row::Key: {
                text(out, *font_, bindings()[line.id].label, r.x, label_y, kGreen);
                const bool waiting = remap_.waiting == line.id;
                button(out, control_rect(l, line), {Kind::Key, line.id},
                       waiting ? ". . ." : key_name(remap_.shown(line.id)), waiting);
                break;
            }
            case Row::Heading: {
                constexpr const char* headings[]{"Audio Settings", "Safety / Accessibility", "Input Remapping"};
                text(out, *font_, headings[line.id], r.x, r.y - 1, kGreen);
                break;
            }
            case Row::Name: {
                text(out, *font_, "Display Name: ", r.x, label_y, kGreen);
                const Rect c = control_rect(l, line);
                out.push_back(box_quad(c, scale_, rgb(0.737255f, 0.580392f, 0.376471f), 16));
                const std::string shown = name_ ? *name_ : std::string();
                text(out, *font_, shown, c.x + 4, c.y, kBrown);
                if (naming_)
                    out.push_back(box_quad({c.x + 6 + font_->width(shown), c.y + 4, 2, c.h - 8}, scale_, kBrown));
                break;
            }
            case Row::Text:
                for (std::size_t i = 0; i < std::size(kCredits); ++i)
                    text(out, *font_, kCredits[i], r.x, r.y + i * (row + 3), kGreen);
                break;
            case Row::Gap: break;
        }
    }
    if (l.content > l.view.h) {
        out.push_back(box_quad({l.view.x + l.view.w - 12, l.view.y, 12, l.view.h}, scale_, kInk, 4));
        const bool lit = hovered_.kind == Kind::Scrollbar || pressed_.kind == Kind::Scrollbar;
        out.push_back(box_quad(scroll_grabber(l), scale_, lit ? kOlive : kGreen, lit ? 12 : 4));
    }
    // the ScrollContainer clips its children
    const Quad clip = box_quad(Renderer::kWhite, l.view, scale_);
    for (std::size_t i = content_start; i < out.size(); ++i) {
        out[i].clip_x = clip.x;
        out[i].clip_y = clip.y;
        out[i].clip_w = clip.w;
        out[i].clip_h = clip.h;
    }

    button(out, close_rect(l), {Kind::Close}, "Close");
    button(out, reset_rect(l), {Kind::Reset}, "Reset To Default");
    button(out, apply_rect(l), {Kind::Apply}, "Confirm and Apply Changes");

    if (dropdown_ >= 0) {
        const Rect p = popup_rect(l);
        Quad panel = box_quad({p.x - 2, p.y - 6, p.w + 4, p.h + 6}, scale_, kGreen, 16);
        // only the bottom corners are round
        out.push_back(panel);
        out.push_back(box_quad({p.x - 2, p.y - 6, p.w + 4, 22}, scale_, kGreen));
        for (int i = 0; i < choices_of(dropdown_); ++i) {
            const Rect item = item_rect(l, i);
            if (hovered_ == Hit{Kind::Item, i})
                out.push_back(box_quad({item.x - 2, item.y - 2, item.w + 4, item.h + 2}, scale_, kOlive, 16));
            text(out, *font_, label_of(dropdown_, i), item.x + 4, item.y + 3, kCream);
        }
    }

    // tooltips on the labels that have a TooltipNode
    if (!confirming_ && dropdown_ < 0 && l.view.contains(mouse_x_, mouse_y_)) {
        for (const Line& line : l.lines) {
            const char* header = nullptr;
            const char* body = nullptr;
            if (line.type == Row::Choice) {
                header = choice_text(line.id).header;
                body = choice_text(line.id).body;
            } else if (line.type == Row::Key && std::string(bindings()[line.id].action) == "alt_primary") {
                header = "Alt Fishing Bind";
                body = kAltFishingBody;
            }
            if (!header) continue;
            Rect label = line_rect(l, line);
            label.w = control_rect(l, line).x - kSeparation - label.x;
            if (label.contains(mouse_x_, mouse_y_))
                draw_tooltip(out, *font_, header, body, mouse_x_, mouse_y_, width_, height_, scale_);
        }
    }

    if (confirming_) {
        out.push_back(box_quad({0, 0, width_, height_}, scale_, rgb(kInk.r, kInk.g, kInk.b, 0.313726f)));
        const Rect p = confirm_panel();
        out.push_back(box_quad(p, scale_, kCream, 32));
        const std::string lines[]{"Confirm Resolution Changes?", std::to_string(countdown_)};
        const float top = p.y + std::floor((0.75f * p.h - (2 * row + 3)) / 2);
        for (int i = 0; i < 2; ++i)
            text(out, *font_, lines[i], p.x + std::floor((p.w - font_->width(lines[i])) / 2), top + i * (row + 3),
                 kGreen);
        button(out, confirm_button(0), {Kind::Deny}, "DENY");
        button(out, confirm_button(1), {Kind::Confirm}, "CONFIRM");
    }
}

bool OptionsMenu::show(const std::string& state) {
    open();
    if (state == "main") return true;
    if (state == "main_bottom") scroll_[0] = 1e6f;
    else if (state == "controls") tab_ = 1;
    else if (state == "controls_bottom") { tab_ = 1; scroll_[1] = 1e6f; }
    else if (state == "misc") tab_ = 2;
    else if (state == "dropdown") dropdown_ = kResolution;
    else if (state == "confirm") { confirming_ = true; countdown_ = 19; }
    else return false;
    clamp_scroll();
    return true;
}

bool OptionsMenu::locate(Part part, int index, float& x, float& y) const {
    const Layout l = layout();
    Rect r{};
    switch (part) {
        case Part::Tab: r = tab_rect(l, index); r.h = l.panel.y - r.y; break;
        case Part::Close: r = close_rect(l); break;
        case Part::Reset: r = reset_rect(l); break;
        case Part::Apply: r = apply_rect(l); break;
        case Part::Deny: r = confirm_button(0); break;
        case Part::Confirm: r = confirm_button(1); break;
        case Part::DropdownItem:
            if (dropdown_ < 0) return false;
            r = item_rect(l, index);
            break;
        case Part::Dropdown:
        case Part::SliderTrack:
        case Part::KeyButton: {
            const Row row = part == Part::Dropdown ? Row::Choice : part == Part::KeyButton ? Row::Key : Row::Slider;
            for (const Line& line : l.lines)
                if (line.type == row && line.id == index) r = control_rect(l, line);
            if (r.w == 0 || r.y + r.h / 2 < l.view.y || r.y + r.h / 2 >= l.view.y + l.view.h) return false;
            break;
        }
    }
    x = (r.x + r.w / 2) * scale_;
    y = (r.y + r.h / 2) * scale_;
    return true;
}

}  // namespace chicago
