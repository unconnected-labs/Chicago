// the pause menu
#include "hud/game_ui_internal.hpp"

namespace chicago {

// --- pause menu ---------------------------------------------------------

PauseMenu::PauseMenu(Renderer& renderer, Audio& audio, const std::string& game_dir)
    : renderer_(renderer), audio_(audio), game_(game_dir),
      tree_(renderer.load_png(game_dir + "Assets/Textures/UI/lamdev.png")),
      sounds_{audio.load(game_dir + "Sounds/ui_swish.ogg"), audio.load(game_dir + "Sounds/button_down.ogg"),
              audio.load(game_dir + "Sounds/button_up.ogg")} {}

void PauseMenu::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    const std::string font = game_ + "Assets/Themes/accid___.ttf";
    button_font_ = std::make_unique<Font>(renderer_, font, 34, 0, scale);
    label_font_ = std::make_unique<Font>(renderer_, font, 28, 2, scale);  // main_font.tres
}

void PauseMenu::open(bool online, const std::string& code, unsigned port) {
    port_ = port;
    online_ = online;
    code_ = code;
    code_shown_ = false;
    hovered_ = pressed_ = -1;
    fade_ = 0;
    ratio_.fill(1);
}

// a VBoxContainer at 38-62% by 28-72%
std::vector<PauseMenu::Placed> PauseMenu::layout(float width, float height) const {
    const float x = 0.38f * width, top = 0.28f * height, w = 0.24f * width, h = 0.44f * height;
    std::vector<int> items{kResume};
    if (online_ && !code_.empty()) items.push_back(code_shown_ ? kCode : kShowCode);
    if (online_) items.push_back(kInvite);
    for (const int i : {kSpawn, kSettings, kSeparator, kSave, kQuit, kDesktop}) items.push_back(i);

    constexpr float kGap = 4, kMin = 52, kSeparatorHeight = 20;
    std::vector<bool> stretched(items.size());
    float available = h - kGap * float(items.size() - 1);
    for (std::size_t i = 0; i < items.size(); ++i) {
        stretched[i] = items[i] != kSeparator;
        if (!stretched[i]) available -= kSeparatorHeight;
    }
    // those whose share would be under their minimum keep the minimum
    float total = 0;
    for (bool again = true; again;) {
        again = false;
        total = 0;
        for (std::size_t i = 0; i < items.size(); ++i)
            if (stretched[i]) total += ratio_[std::size_t(items[i])];
        for (std::size_t i = 0; i < items.size() && !again; ++i)
            if (stretched[i] && available * ratio_[std::size_t(items[i])] / total < kMin)
                stretched[i] = false, available -= kMin, again = true;
    }
    std::vector<Placed> out;
    float y = top, error = 0, used = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        float size = items[i] == kSeparator ? kSeparatorHeight : kMin;
        if (stretched[i]) {
            const float share = available * ratio_[std::size_t(items[i])] / total;
            size = std::floor(share);
            error += share - size;
            if (error >= 1) size += 1, error -= 1;
        }
        used += size + (i ? kGap : 0);
        out.push_back({items[i], {x, y, w, size}});
        y += size + kGap;
    }
    const float centred = std::floor(std::max(h - used, 0.0f) / 2);
    for (Placed& p : out) p.rect.y += centred;
    // the code and its copy button share their row, 1 to 0.3
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i].item != kCode) continue;
        const Rect row = out[i].rect;
        const float left = (row.w - 4) / 1.3f;
        out[i].rect.w = left;
        out.insert(out.begin() + std::ptrdiff_t(i) + 1, {kCopy, {row.x + left + 4, row.y, row.w - 4 - left, row.h}});
        break;
    }
    return out;
}

void PauseMenu::motion(float px, float py, float width, float height) {
    int now = -1;
    for (const Placed& p : layout(width, height))
        if (p.item != kSeparator && p.item != kCode && p.rect.contains(px, py)) now = p.item;
    if (now != hovered_ && now >= 0) audio_.play(sounds_[0], -8);
    hovered_ = now;
}

void PauseMenu::press(bool down) {
    if (down && hovered_ >= 0) pressed_ = hovered_, audio_.play(sounds_[1], -8);
}

PauseMenu::Action PauseMenu::release() {
    const int was = std::exchange(pressed_, -1);
    if (was < 0) return Action::None;
    audio_.play(sounds_[2], -8);
    if (was != hovered_) return Action::None;
    switch (was) {
    case kResume: return Action::Resume;
    case kShowCode: code_shown_ = true; return Action::None;
    case kCopy: SDL_SetClipboardText(code_.c_str()); return Action::None;
    case kInvite: return Action::Invite;
    case kSpawn: return Action::Spawn;
    case kSettings: return Action::Settings;
    case kSave: return Action::Save;
    case kQuit: return Action::Quit;
    case kDesktop: return Action::QuitDesktop;
    default: return Action::None;
    }
}

bool PauseMenu::button_center(Action action, float width, float height, float& x, float& y) const {
    const int wanted = action == Action::Resume ? kResume : action == Action::Spawn ? kSpawn
                       : action == Action::Settings ? kSettings : action == Action::Save ? kSave
                       : action == Action::Quit ? kQuit : action == Action::QuitDesktop ? kDesktop
                       : action == Action::Invite ? kInvite : -1;
    for (const Placed& p : layout(width, height))
        if (p.item == wanted) {
            x = p.rect.x + p.rect.w / 2, y = p.rect.y + p.rect.h / 2;
            return true;
        }
    return false;
}

void PauseMenu::step() {
    for (std::size_t i = 0; i < ratio_.size(); ++i)
        ratio_[i] += ((int(i) == hovered_ ? 1.0f : 0.5f) - ratio_[i]) * 0.1f;
    fade_ += (0.2f - fade_) * 0.06f;
}

void PauseMenu::draw(std::vector<Quad>& out, float width, float height, float scale) const {
    // fade_bg: the cream glow rising from the bottom
    Quad glow = box_quad(Renderer::kWhite, {0, 0, width, height}, scale);
    glow.tint = {1, 1, 1, fade_};
    glow.gradient = true;
    out.push_back(glow);

    static constexpr const char* kLabels[]{"Resume", "Show Lobby Code", "Invite Friends", "Return to Spawn",
                                           "Settings", "", "Save Game", "Save and Quit To Main Menu",
                                           "Save and Quit To Desktop", "", "Copy"};
    auto centred = [&](const Font& font, const std::string& s, Rect r, float below, Color color) {
        font.draw(out, s, std::round((r.x + (r.w - font.width(s)) / 2) * scale),
                  std::round((r.y + (r.h - below - font.height()) / 2) * scale), color);
    };
    for (const Placed& p : layout(width, height)) {
        if (p.item == kSeparator) continue;
        if (p.item == kCode) {
            out.push_back(box_quad(p.rect, scale, kCream, 32));
            centred(*label_font_, port_ ? code_ + "  port " + std::to_string(port_) : code_, p.rect, 0, kBrown);
            continue;
        }
        const bool hover = hovered_ == p.item, down = pressed_ == p.item && hover;
        float expand_x = 2, expand_y = 0, top = 0, bottom = 4;
        Color fill = kCream, border = kBrown, font = kBrown;
        if (down) fill = kBrown, border = kDarkBrown, font = kCream, top = 4, bottom = 0;
        else if (hover) fill = kTan, font = kCream, bottom = 6, expand_x = 3, expand_y = 1;
        Quad box = box_quad(Renderer::kWhite, p.rect.grown(expand_x, expand_y), scale);
        box.tint = fill;
        box.radius = 20 * scale;
        box.border = border;
        box.border_top = top * scale;
        box.border_bottom = bottom * scale;
        out.push_back(box);
        centred(*button_font_, kLabels[p.item], p.rect, 4, font);
    }
    out.push_back(box_quad(tree_, {width - 16 - 42, height - 16 - 42, 42, 42}, scale));
    const std::string version = "lamedeveloper v1.12";
    label_font_->draw(out, version, std::round((width - 16 - 42 - 4 - label_font_->width(version)) * scale),
                      std::round((height - 16 - 42 + (42 - label_font_->height()) / 2) * scale), kCream);
}

}  // namespace chicago
