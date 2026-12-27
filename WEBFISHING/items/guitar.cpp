#include "items/guitar.hpp"

#include <filesystem>
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "hud/ui.hpp"

namespace chicago {

namespace {

// where the original's controls sit on a 1920x1080 screen
Rect fret_button(int string, int fret) {
    constexpr int kTops[16]{73, 134, 195, 257, 318, 380, 441, 503, 564, 625, 687, 748, 810, 871, 933, 994};
    return {331.0f + float(string) * 33, float(kTops[fret]), 29, 49};
}
Rect capo(int fret) { return {536, 76 + float(fret) * 61.45f, 26, 42}; }
Rect shape_button(int i) { return {62 + float(i % 3) * 73, 212 + float(i / 3) * 68, 65, 56}; }
Rect page_tab(int i) { return {51 + float(i) * 38, 168, 38, 44}; }
Rect string_area(int i) { return {1442 + float(i) * 50, 270, 32, 539}; }
constexpr Rect kExit{1728, 993, 163, 64};

}  // namespace

Guitar::Guitar(Renderer& renderer, Audio& audio, const std::string& game_dir)
    : renderer_(renderer), audio_(audio), game_(game_dir) {
    // player.tscn guitar_sounds: one recording a string, every fret 7.38 s on
    constexpr const char* kNames[]{"e", "a", "d", "g", "b", "ee"};
    for (int i = 0; i < 6; ++i) {
        const std::string packed = game_ + ".chicago_export/guitar/" + kNames[i] + ".wav";
        sounds_[std::size_t(i)] = audio_.load(std::filesystem::exists(packed)
                                                  ? packed
                                                  : game_ + "Sounds/Guitar/guitar_fix_" + kNames[i] + "_string.ogg");
    }
}

void Guitar::open(const Variant& player) {
    if (!screen_) {
        screen_ = renderer_.load_png(game_ + ".chicago_export/bags/guitar.png");
        marker_ = renderer_.load_png(game_ + "Assets/Textures/Guitar/marker.png");
        string_ = renderer_.load_png(game_ + "Assets/Textures/Guitar/string.png");
    }
    shapes_ = {};
    if (const Variant* saved = player.find("guitar_shapes"))
        for (std::size_t p = 0; p < 6 && p < saved->items().size(); ++p)
            for (std::size_t s = 0; s < 9 && s < saved->items()[p].items().size(); ++s)
                for (std::size_t i = 0; i < 6 && i < saved->items()[p].items()[s].items().size(); ++i)
                    shapes_[p][s][i] = int(std::clamp<std::int64_t>(saved->items()[p].items()[s].items()[i].as_int(), -1, 15));
    open_ = true, held_ = false, age_ = 0, page_ = 0;
    inside_ = {};
    select_shape(0, false);
}

void Guitar::close(Variant& player) {
    if (!open_) return;
    open_ = false;
    Variant pages = Variant::array();
    for (const auto& page : shapes_) {
        Variant shapes = Variant::array();
        for (const auto& shape : page) {
            Variant strings = Variant::array();
            for (const int f : shape) strings.items().emplace_back(f);
            shapes.items().push_back(strings);
        }
        pages.items().push_back(shapes);
    }
    player.set("guitar_shapes", pages);
}

void Guitar::fret(int string, int to, bool overwrite) {
    // pressing the fret already held lets the string go silent
    if (frets_[std::size_t(string)] == to && !overwrite) to = -1;
    frets_[std::size_t(string)] = to;
    shapes_[std::size_t(page_)][std::size_t(shape_)][std::size_t(string)] = to;
}

// guitar_string_sound.gd: each fret is a 7.38 s stretch of the string's recording
void Guitar::sing(int string, int f, float from, float volume) {
    // past the stretch's first moment means it was hammered on
    const bool hammered = from > float(f + 1) * 7.38f + 0.02f;
    ++played_;
    log_.push_back(unsigned(string) | unsigned(f) << 3 | unsigned(hammered) << 7 |
                   unsigned(std::clamp(volume, 0.0f, 1.0f) * 255) << 8);
    if (log_.size() > 8) log_.erase(log_.begin());
    sung_[std::size_t(string)] = f + 1;
    wobble_[std::size_t(string)] = 9;
    const float end = float(f + 2) * 7.38f - 0.01f;
    audio_.play_part(sounds_[std::size_t(string)], from, end - from, 20 * std::log10(volume * 0.32f), Audio::kGuitar,
                     string);
}

std::string Guitar::recent() const {
    std::string out;
    for (const unsigned code : log_) {
        char text[5];
        std::snprintf(text, sizeof text, "%04x", code & 0xffffu);
        out += text;
    }
    return out;
}

void Guitar::hear(unsigned code, int voice, float volume_db, float pitch, float pan) {
    const int string = int(code & 7), f = int(code >> 3 & 15);
    if (string >= 6) return;
    const float start = float(f + 1) * 7.38f, from = start + (code & 128 ? 0.4f : 0.01f);
    const float volume = std::max(float(code >> 8 & 255) / 255, 0.05f);
    audio_.play_part(sounds_[std::size_t(string)], from, float(f + 2) * 7.38f - 0.01f - from,
                     20 * std::log10(volume * 0.32f) + volume_db, Audio::kGuitar, voice + string, pitch, pan);
}

void Guitar::pluck(int string, float softness) {
    const int f = frets_[std::size_t(string)];
    if (f < 0) return;
    ++plucks_;
    sing(string, f, float(f + 1) * 7.38f + 0.01f, std::max(1.0f - softness, 0.05f));
}

// hammered on: the new note carries on from where the old one had got to
void Guitar::hammer(int string) {
    const int f = frets_[std::size_t(string)], was = sung_[std::size_t(string)];
    if (f < 0 || was == f + 1) return;
    const float start = float(f + 1) * 7.38f, at = audio_.position(string);
    const float from = at < 0 ? start + 0.01f
                              : std::clamp(at + float(f + 1 - was) * 7.38f - 0.51f, start, start + 7.37f);
    ++plucks_;
    sing(string, f, from, 1);
}

void Guitar::select_shape(int shape, bool hammered) {
    shape_ = shape;
    for (int i = 0; i < 6; ++i) fret(i, shapes_[std::size_t(page_)][std::size_t(shape)][std::size_t(i)], true);
    // sprint held: the new notes are hammered on
    for (int i = 0; hammered && i < 6; ++i) hammer(i);
}

bool Guitar::event(const SDL_Event& event, float x, float y) {
    if (!open_) return false;
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        const bool sneak = event.key.mod & SDL_KMOD_CTRL, sprint = event.key.mod & SDL_KMOD_SHIFT;
        constexpr SDL_Scancode kStrings[]{SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E,
                                          SDL_SCANCODE_R, SDL_SCANCODE_T, SDL_SCANCODE_Y};
        for (int i = 0; i < 6; ++i)
            if (event.key.scancode == kStrings[i]) pluck(i, 0);
        const int digit = int(event.key.scancode) - int(SDL_SCANCODE_1);
        if (digit >= 0 && digit < 9) {
            if (!sneak) select_shape(digit, sprint);
            else if (digit < 6) page_ = digit, select_shape(shape_, sprint);
        }
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        held_ = true;
        inside_ = {};
        last_x_ = x, last_y_ = y;
        if (kExit.contains(x, y)) return true;
        for (int s = 0; s < 6; ++s)
            for (int f = 0; f < 16; ++f)
                if (fret_button(s, f).contains(x, y)) fret(s, f, false);
        for (int f = 0; f < 16; ++f)
            if (capo(f).contains(x, y))
                for (int s = 0; s < 6; ++s) fret(s, f, true);
        for (int i = 0; i < 9; ++i)
            if (shape_button(i).contains(x, y)) select_shape(i, SDL_GetModState() & SDL_KMOD_SHIFT);
        for (int i = 0; i < 6; ++i)
            if (page_tab(i).contains(x, y)) page_ = i, select_shape(shape_, SDL_GetModState() & SDL_KMOD_SHIFT);
        for (int i = 0; i < 6; ++i)
            if (string_area(i).contains(x, y))
                inside_[std::size_t(i)] = true,
                pluck(i, std::min(std::abs(y - (string_area(i).y + string_area(i).h / 2)) / 200, 0.9f));
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
        held_ = false;
    } else if (event.type == SDL_EVENT_MOUSE_MOTION && held_ && (event.motion.state & SDL_BUTTON_LMASK)) {
        // string.gd: step along the drag, so a fast sweep misses nothing
        const float dx = x - last_x_, dy = y - last_y_;
        const int steps = int(std::hypot(dx, dy) / 2) + 1;
        for (int i = 0; i < 6; ++i) {
            const Rect r = string_area(i);
            bool now = false;
            float at = y;
            for (int k = 1; k <= steps; ++k) {
                const float px = last_x_ + dx * float(k) / float(steps), py = last_y_ + dy * float(k) / float(steps);
                if (r.contains(px, py)) now = true, at = py;
            }
            if (now && !inside_[std::size_t(i)]) pluck(i, std::min(std::abs(at - (r.y + r.h / 2)) / 200, 0.9f));
            inside_[std::size_t(i)] = r.contains(x, y);
        }
        last_x_ = x, last_y_ = y;
    }
    return false;
}

void Guitar::step() {
    ++age_;
    for (float& w : wobble_) w += (0 - w) * 0.12f;
}

int Guitar::strummed() {
    const int n = plucks_;
    plucks_ = 0;
    return n;
}

void Guitar::draw(std::vector<Quad>& out, float scale) {
    if (!open_) return;
    if (scale != scale_) {
        scale_ = scale;
        font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
    }
    // "intro": it slides in from the left in half a second
    const float t = std::min(float(age_) / 30, 1.0f);
    const float slide = -1920 * (1 - t * t * (3 - 2 * t));
    auto image = [&](TextureId texture, Rect r) {
        r.x += slide;
        out.push_back(box_quad(texture, r, scale));
    };
    auto box = [&](Rect r, Color c, float radius) {
        r.x += slide;
        out.push_back(box_quad(r, scale, c, radius));
    };
    image(screen_, {0, 0, 1920, 1080});
    const Color cream{1, 0.933333f, 0.835294f, 1};
    // the page and shape in use, in thier "disabled" style
    const Color tan{0.831373f, 0.662745f, 0.447059f, 1}, brown{0.415686f, 0.266667f, 0.12549f, 1};
    auto number = [&](int n, Rect r, Color c) {
        const std::string text = std::to_string(n);
        font_->draw(out, text, std::round((r.x + slide + (r.w - font_->width(text)) / 2) * scale),
                    std::round((r.y + (r.h - font_->height()) / 2) * scale), c);
    };
    const Rect tab = page_tab(page_);
    box({tab.x + 1, tab.y, tab.w - 1, 36}, tan, 18);
    box({tab.x + 1, tab.y + 18, tab.w - 1, 26}, tan, 0);
    number(page_ + 1, {tab.x, tab.y, tab.w, 34}, cream);
    const Rect chosen = shape_button(shape_);
    box(chosen, brown, 16);
    number(shape_ + 1, chosen, tan);
    // each fretted note, named (fret_button.gd)
    constexpr const char* kNotes[]{"E", "F", "F#", "G", "G#", "A", "A#", "B", "C", "C#", "D", "D#"};
    constexpr int kOpen[]{0, 5, 10, 3, 7, 0};
    for (int s = 0; s < 6; ++s) {
        const int f = frets_[std::size_t(s)];
        if (f < 0) continue;
        const Rect b = fret_button(s, f);
        const float cx = b.x + b.w / 2, cy = b.y + b.h / 2;
        image(marker_, {cx - 20, cy - 20, 40, 40});
        const std::string note = kNotes[(kOpen[s] + f) % 12];
        font_->draw(out, note, std::round((cx + slide - font_->width(note) / 2) * scale),
                    std::round((cy - font_->height() / 2) * scale), cream);
    }
    // string.tscn: two halves, 16 wide, which guitar_string.tres pulls apart in the middle after a
    // pluck
    constexpr float kInset[]{0.08f, 0.03f, 0, 0, 0.03f, 0.08f};
    for (int i = 0; i < 6; ++i) {
        const Rect r = string_area(i);
        const float pull = std::sin(float(age_) * 1.33f) * wobble_[std::size_t(i)];
        const float top = r.y + r.h * kInset[i], half = r.h * (1 - 2 * kInset[i]) / 2;
        const float left = r.x + 8, length = std::hypot(pull, half);
        image(string_, {left, top, 16, length});
        out.back().angle = -std::atan2(pull, half);
        image(string_, {left + pull, top + half, 16, length});
        out.back().angle = std::atan2(pull, half);
        out.back().v0 = 1, out.back().v1 = 0;
    }
}

}  // namespace chicago
