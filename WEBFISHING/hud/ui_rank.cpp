// the rank up: the badge popup, the ranks' names, and the turning badge
#include "game/game_internal.hpp"
#include "hud/game_ui_internal.hpp"

namespace chicago {

// playerdata.gd BADGE_LEVEL_DATA: a new badge every five ranks
std::string rank_title(int level) {
    constexpr const char* kRanks[]{"SCOUT", "TENDERFOOT", "SECOND CLASS SCOUT", "FIRST CLASS SCOUT", "STAR SCOUT",
                                   "LIFE SCOUT", "EAGLE SCOUT", "SURVIVAL EXPERT", "PACK LEADER", "HEADMASTER",
                                   "VOYAGER"};
    constexpr const char* kSteps[]{"", " II", " III", " IV", " V"};
    if (level < 50) return std::string(kRanks[level / 5]) + kSteps[level < 5 ? level - 1 : level % 5];
    // past the orignal's last name the numeral just goes on
    int n = level - 49;
    std::string numeral;
    for (const auto& [worth, sign] : {std::pair{50, "L"}, {40, "XL"}, {10, "X"}, {9, "IX"}, {5, "V"}, {4, "IV"}, {1, "I"}})
        for (; n >= worth; n -= worth) numeral += sign;
    return std::string(kRanks[10]) + (level == 50 ? std::string() : " " + numeral);
}

std::string rank_badge(int level) {
    return "Assets/Textures/UI/RankBadges/rank_badges" + std::to_string(std::min(level / 5 + 1, 11)) + ".png";
}

// _get_xp_goal
int xp_goal(int level) {
    return 100 + (level - 1) * 50 + int(std::floor(level * level * 0.15 * 75 / 50 + 0.5)) * 50;
}

// item_display.gd, unique: a card turning, seen at 30 degrees of view
void turning_card(std::vector<Quad>& out, TextureId picture, Rect r, float degrees, float scale) {
    const float yaw = (std::fmod(degrees + 180, 360.0f) - 180) * 3.14159265f / 180;
    const float c = std::cos(yaw), s = std::sin(yaw), grow = 64 * 0.267949f * 1.5f;  // texture * tan(15) * inset
    const float wide = r.w + grow, tall = r.h + grow, far = 1.866025f, v = far + 0.5f;
    constexpr int kColumns = 48;
    for (int i = 0; i < kColumns && std::abs(c) > 0.02f; ++i) {
        const float left = float(i) / kColumns - 0.5f, right = float(i + 1) / kColumns - 0.5f;
        const float depth = c * far - s * (left + right) / 2;
        if ((c * far - s * left) * (c * far) <= 0 || (c * far - s * right) * (c * far) <= 0) continue;
        auto across = [&](float x) { return v * c * (c * x + s * far) / (c * far - s * x) - v * s + 0.5f; };
        const float u0 = across(left), u1 = across(right);
        const float half = std::min(0.5f, 0.5f * std::abs(depth) / (v * std::abs(c)));
        if (std::max(u0, u1) <= 0 || std::min(u0, u1) >= 1 || half <= 0) continue;
        // cut off at the pic's edges, not squashed into them
        float from = 0, to = 1;
        if (std::abs(u1 - u0) > 1e-6f) {
            const float a = -u0 / (u1 - u0), b = (1 - u0) / (u1 - u0);
            from = std::max(from, std::min(a, b)), to = std::min(to, std::max(a, b));
        }
        if (to <= from) continue;
        const float column = wide / kColumns;
        Quad q = box_quad(picture, {r.x + r.w / 2 + left * wide + from * column, r.y + r.h / 2 - half * tall,
                                    (to - from) * column, 2 * half * tall}, scale);
        q.u0 = std::clamp(u0 + (u1 - u0) * from, 0.0f, 1.0f), q.u = std::clamp(u0 + (u1 - u0) * to, 0.0f, 1.0f);
        out.push_back(q);
    }
}

RankPopup::RankPopup(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {}

void RankPopup::set_level(int level) {
    level_ = std::clamp(level, 1, kMaxLevel);
    goal_ = xp_goal(level_);
}

// badge_popup.gd _add_xp
void RankPopup::add(int amount, int level, int xp) {
    if (!lowered_) {
        time_ = 0;
        xp_ = old_ = xp;
        set_level(level);
        wait_ = 40;
    }
    lowered_ = true;
    left_ += amount;
}

// badge_popup.gd _physics_process, and its AnimationPlayer
void RankPopup::step() {
    time_ = std::clamp(time_ + (lowered_ ? 1.0f : -1.0f) / 60, 0.0f, 0.7f);
    phase_ += 1;
    spin_ += 0.45f;
    wave_ = std::sin(phase_ / 60 * 15) * shake_;
    shake_ *= 0.9f;
    if (wait_ > 0) {
        --wait_;
    } else if (left_ > 0) {
        const int amount = std::min(left_, left_ > 100 ? 8 : 1);
        left_ -= amount;
        xp_ += amount;
        if (left_ <= 0) wait_ = 40;
    } else {
        lowered_ = false;
    }
    if (lowered_ && xp_ >= goal_ && level_ < kMaxLevel) {
        set_level(level_ + 1);
        xp_ = old_ = 0;
        shake_ = 25;
    }
}

void RankPopup::draw(std::vector<Quad>& out, float width, float height, float scale) {
    if (!lowered_ && time_ <= 0) return;
    if (scale != scale_) {
        scale_ = scale;
        font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
    }
    const std::string badge = rank_badge(level_);
    auto found = badges_.find(badge);
    if (found == badges_.end()) found = badges_.emplace(badge, renderer_.load_png(game_ + badge)).first;

    // the "anim" tracks: the whole thing drops in, the panel swings
    constexpr float kDropAt[]{0, 0.3f, 0.5f, 0.6f};
    constexpr float kDrop[][5]{{-300, -0.25f, 0, 0.25f, 0},
                               {58.0572f, -0.25f, 0, 0.0664561f, 1.11633f},
                               {-15, -0.101516f, 14.6202f, 0.0684136f, 3.05449f},
                               {0, -0.0404522f, -8.80841f, 0.25f, 0}};
    constexpr float kSwingAt[]{0, 0.3f, 0.6f, 0.7f};
    constexpr float kSwing[][5]{{-5, -0.25f, 0, 0.25f, 0}, {2.5f, -0.25f, 0, 0.25f, 0},
                                {0.5f, -0.25f, 0, 0.25f, 0}, {0, -0.25f, 0, 0.25f, 0}};
    const float drop = bezier_track(kDropAt, kDrop, 4, time_);
    const float turn = bezier_track(kSwingAt, kSwing, 4, time_) * 3.14159265f / 180;

    const Rect panel{0.25f * width, 0.02f * height + drop + wave_, 0.5f * width + 40, 0.08f * height};
    auto part = [&](float left, float top, float right, float bottom) {
        return Rect{panel.x + left * panel.w, panel.y + top * panel.h, (right - left) * panel.w,
                    (bottom - top) * panel.h};
    };
    const std::size_t first = out.size();
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale, c, radius)); };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale), std::round(y * scale), c);
    };
    box(panel.grown(4, 4), rgb(0.352941f, 0.458824f, 0.352941f), 32);
    const Rect bar = part(0.2f, 0.5f, 0.98f, 0.875f);
    auto fill = [&](int value, Color c) {
        if (value > 0) box({bar.x - 2, bar.y, bar.w * std::min(float(value) / float(goal_), 1.0f) + 4, bar.h}, c, 12);
    };
    box(bar.grown(2, 0), rgb(0.415686f, 0.266667f, 0.12549f), 12);
    fill(xp_, rgb(0.643137f, 0.666667f, 0.223529f));  // what is coming in
    fill(old_, rgb(0.352941f, 0.458824f, 0.352941f));  // what was had

    const Color tan = rgb(0.835294f, 0.666667f, 0.45098f), cream = rgb(1, 0.933333f, 0.835294f);
    const Rect top = part(0.2f, 0.1f, 0.98f, 0.5f), count = part(0.2f, 0.481768f, 0.98f, 0.881768f);
    write(rank_title(level_), top.x, top.y, tan);
    const std::string rank = "RANK " + std::to_string(level_);
    write(rank, top.x + top.w - font_->width(rank), top.y, tan);
    const std::string total = std::to_string(xp_) + "/" + std::to_string(goal_);
    write(total, count.x + (count.w - font_->width(total)) / 2, count.y, cream);
    write("+" + std::to_string(left_), count.x, panel.y + 1.0255f * panel.h, cream);
    // the panel swings about (500, 60) of itself
    const float px = (panel.x + 500) * scale, py = (panel.y + 60) * scale, co = std::cos(turn), si = std::sin(turn);
    for (std::size_t i = first; i < out.size(); ++i) {
        Quad& q = out[i];
        const float x = q.x - px, y = q.y - py;  // a quad turns about its corner
        q.x = px + x * co - y * si;
        q.y = py + x * si + y * co;
        q.angle += turn;
    }
    turning_card(out, found->second,
                 {0.270833f * width, 0.0037037f * height + drop, 0.0648f * width, 0.11515f * height}, spin_, scale);
}

}  // namespace chicago
