#include "items/scratch.hpp"
#include "fishing/odds.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "render/text.hpp"
#include "hud/ui.hpp"

namespace chicago {
namespace {

constexpr const char* kWords[51]{
    "ZRO", "ONE", "TWO", "THR", "FOR", "FIV", "SIX", "SVN", "EGT", "NIN", "TEN", "LVN", "TLV", "TTN", "FTN", "FFN", "SXT",
    "STN", "ETT", "NTN", "TWY", "TON", "TWT", "TWR", "TWF", "TWV", "TWX", "TWS", "TWE", "TWI", "TRY", "TRO", "TRT", "TRR",
    "TFU", "TRV", "TRX", "TRS", "TRE", "TRI", "FTY", "FTO", "FTT", "FTR", "FTF", "FTV", "FTX", "FTS", "FTE", "FTI", "FFY"};

constexpr Color kPrint{0.0196078f, 0.0431373f, 0.0823529f, 1};
constexpr Color kWon{0.643137f, 0.666667f, 0.223529f, 1};  // #a4aa39

// the CLOSE button's anchors on the scren
Rect close_button(float w, float h) {
    return {w * 0.668229f, h * 0.851852f, w * (0.778125f - 0.668229f), h * (0.933333f - 0.851852f)};
}

}  // namespace

ScratchTicket::ScratchTicket(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {}
ScratchTicket::~ScratchTicket() = default;

void ScratchTicket::open(int type, const std::vector<TicketSpot>& list, std::mt19937& random) {
    if (!tiles_) {
        const std::string art = game_ + "Assets/Textures/UI/Scratchoff/";
        for (int i = 0; i < 3; ++i) paper_[std::size_t(i)] = renderer_.load_png(art + "bg" + std::to_string(i + 1) + ".png");
        tiles_ = renderer_.load_png(art + "tiles.png");
        star_ = renderer_.load_png(game_ + "Assets/Textures/UI/Fishing3Minigame/star.png");
    }
    random_.seed(random());
    type_ = std::clamp(type, 0, 2);
    covered_.fill(true);
    spots_.clear(), stars_.clear(), events_.clear();
    age_ = scratching_ = pay_in_ = next_ = 0;
    open_ = true, held_ = have_last_ = done_ = won_ = closable_ = false;
    noise_ = -80, level_ = -50;
    std::size_t at = 0;
    auto next = [&] { return at < list.size() ? list[at++] : TicketSpot{}; };
    for (const float x : {0.0f, -64.0f, -128.0f, 64.0f, 128.0f}) spots_.push_back({x, -45, next().number, 0, true, false, false});
    for (const float x : {0.0f, -92.0f, -184.0f, 92.0f, 184.0f})
        for (const float y : {35.0f, 125.0f, 215.0f, 305.0f}) {
            const TicketSpot spot = next();
            spots_.push_back({x, y, spot.number, spot.prize, false, false, false});
        }
}

// the "intro" animaton: up from below at half a second, settled at 0.8
void ScratchTicket::node(float screen_w, float screen_h, float& x, float& y, float& angle) const {
    const float t = float(age_) / 60;
    auto ease = [](float a, float b, float u) { return a + (b - a) * u * u * (3 - 2 * u); };
    const float u = std::clamp(t / 0.5f, 0.0f, 1.0f), v = std::clamp((t - 0.5f) / 0.3f, 0.0f, 1.0f);
    const float py = t < 0.5f ? ease(1800, 520, u) : ease(520, 540, v);
    const float turn = t < 0.5f ? ease(31.9f, -2.7f, u) : ease(-2.7f, 0, v);
    x = screen_w / 2, y = py + (screen_h - 1080) / 2;  // the middle of the screen
    angle = turn * 3.14159265f / 180;
}

void ScratchTicket::press(bool down, float x, float y, float screen_w, float screen_h) {
    mouse_x_ = x, mouse_y_ = y;
    held_ = down;
    if (down && closable_ && close_button(screen_w, screen_h).contains(x, y)) {
        open_ = false, noise_ = -80;
        events_.push_back({Event::Closed, 0, won_});
    }
}

void ScratchTicket::scratch(int gx, int gy, int from_x, int from_y) {
    const float dx = float(from_x - gx), dy = float(from_y - gy), far = std::hypot(dx, dy);
    const int steps = 1 + int(std::floor(far / 3));
    for (int s = 0; s < steps; ++s) {
        const float px = float(gx) + (far > 0 ? dx / far : 0) * float(s * 3);
        const float py = float(gy) + (far > 0 ? dy / far : 0) * float(s * 3);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                // cells run from (-32, -12)
                const int cx = int(px + float(i)) + 32, cy = int(py + float(j)) + 12;
                if (cx < 0 || cy < 0 || cx >= kColumns || cy >= kRows) continue;
                bool& cell = covered_[std::size_t(cy * kColumns + cx)];
                if (cell) scratching_ = 5;
                cell = false;
            }
    }
}

bool ScratchTicket::bare(const Spot& s) const {
    // the area: 53 by 22, half a unit left and three up of the number
    const float left = s.x - 27, right = s.x + 26, top = s.y - 14, bottom = s.y + 8;
    // the original wants every last fleck
    int all = 0, under = 0;
    for (int cy = 0; cy < kRows; ++cy)
        for (int cx = 0; cx < kColumns; ++cx) {
            const float x = float((cx - 32) * 8), y = float((cy - 12) * 8);
            if (x >= right || x + 8 <= left || y >= bottom || y + 8 <= top) continue;
            ++all, under += covered_[std::size_t(cy * kColumns + cx)];
        }
    return under * 7 <= all;
}

void ScratchTicket::step(float screen_w, float screen_h) {
    if (!open_) return;
    ++age_;
    float nx = 0, ny = 0, angle = 0;
    node(screen_w, screen_h, nx, ny, angle);
    const int gx = int(std::floor((mouse_x_ - nx) / 8)), gy = int(std::floor((mouse_y_ - ny) / 8));
    if (held_) {
        if (have_last_) scratch(gx, gy, last_x_, last_y_), last_x_ = gx, last_y_ = gy;
    } else {
        last_x_ = gx, last_y_ = gy, have_last_ = true;
    }
    if (scratching_ > 0) --scratching_;
    level_ += (20 * std::log10(scratching_ > 0 ? 0.2f : 0.01f) - level_) * 0.2f;
    noise_ = level_ > -30 ? level_ : -80;

    if (!done_) {
        int shown = 0;
        for (Spot& s : spots_) {
            if (!s.scratched && scratching_ > 0) s.scratched = bare(s);
            shown += s.scratched;
        }
        if (shown == int(spots_.size())) done_ = true, next_ = 0, pay_in_ = 0;
    } else if (!closable_ && --pay_in_ <= 0) {
        // one winner after another, 0.4 s apart
        for (; next_ < int(spots_.size()); ++next_) {
            Spot& s = spots_[std::size_t(next_)];
            if (s.winning || std::none_of(spots_.begin(), spots_.end(), [&](const Spot& w) {
                    return w.winning && w.number == s.number;
                }))
                continue;
            s.paid = true, won_ = true, pay_in_ = 24, ++next_;
            events_.push_back({Event::Win, s.prize, true});
            std::uniform_real_distribution<float> u(0, 1);
            for (int i = 0; i < 10; ++i) {
                const float a = std::atan2(-1.0f, 0.4f) + (u(random_) * 2 - 1) * 82.38f * 3.14159265f / 180;
                const float speed = 209.36f * (1 - 0.55f * u(random_));
                stars_.push_back({s.x, s.y, std::cos(a) * speed, std::sin(a) * speed, 0, 0,
                                  210.67f * (1 - 0.91f * u(random_))});
            }
            return;
        }
        if (!won_) events_.push_back({Event::Lose, 0, false});
        else events_.push_back({Event::Jingle, 0, true});
        closable_ = true;
    }
    for (Star& s : stars_) {  // speed_scale 2
        const float dt = 2.0f / 60;
        s.age += dt, s.vy += 98 * dt, s.x += s.vx * dt, s.y += s.vy * dt, s.angle += s.turn * dt * 3.14159265f / 180;
    }
    std::erase_if(stars_, [](const Star& s) { return s.age >= 3; });
}

void ScratchTicket::draw(std::vector<Quad>& out, float screen_w, float screen_h, float scale) {
    if (!open_) return;
    if (!font_ || scale != scale_) {
        scale_ = scale;
        font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
        small_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 20, 2, scale);
    }
    float nx = 0, ny = 0, angle = 0;
    node(screen_w, screen_h, nx, ny, angle);
    const std::size_t first = out.size();
    out.push_back(box_quad(paper_[std::size_t(type_)], {nx - 384, ny - 436, 768, 872}, scale));
    auto write = [&](const Font& font, const std::string& text, float cx, float cy, Color color) {
        font.draw(out, text, (nx + cx - font.width(text) / 2) * scale, (ny + cy - font.height() / 2) * scale, color);
    };
    for (const Spot& s : spots_) {
        const Color ink = s.paid ? kWon : kPrint;
        write(*font_, std::to_string(s.number), s.x, s.y - 23, ink);
        write(*small_, kWords[s.number], s.x, s.y - 4, ink);
        if (!s.winning)
            write(*font_, "$" + std::to_string(s.prize) + (s.prize < 1000 ? ".00" : ""), s.x, s.y + 14, ink);
    }
    for (const Star& s : stars_) {
        const float t = s.age / 3, size = 84 * (t < 0.312f ? 1 : std::max(0.0f, 1 - (t - 0.312f) / 0.485f));
        const float c = std::cos(s.angle), n = std::sin(s.angle), half = size / 2;
        Quad q = box_quad(star_, {nx + s.x - half * (c - n), ny + s.y - half * (n + c), size, size}, scale);
        q.angle = s.angle;
        out.push_back(q);
    }
    for (int cy = 0; cy < kRows; ++cy)
        for (int cx = 0; cx < kColumns; ++cx) {
            if (!covered_[std::size_t(cy * kColumns + cx)]) continue;
            Quad q = box_quad(tiles_, {nx + float((cx - 32) * 8), ny + float((cy - 12) * 8), 8, 8}, scale);
            q.u = 0.5f, q.v1 = 0.5f;
            out.push_back(q);
        }
    if (angle != 0) {
        const float px = nx * scale, py = ny * scale, c = std::cos(angle), n = std::sin(angle);
        for (std::size_t i = first; i < out.size(); ++i) {
            const float dx = out[i].x - px, dy = out[i].y - py;
            out[i].x = px + dx * c - dy * n, out[i].y = py + dx * n + dy * c;
            out[i].angle += angle;
        }
    }
    if (closable_) {
        const Rect r = close_button(screen_w, screen_h);
        const bool over = r.contains(mouse_x_, mouse_y_);
        out.push_back(box_quad(r, scale, over ? Color{0.643137f, 0.666667f, 0.223529f, 1}
                                              : Color{0.352941f, 0.458824f, 0.353f, 1}, 10));
        font_->draw(out, "CLOSE", (r.x + (r.w - font_->width("CLOSE")) / 2) * scale,
                    (r.y + (r.h - font_->height()) / 2) * scale, {1, 0.933333f, 0.835294f, 1});
    }
}

}  // namespace chicago
