#include "hud/speech.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "hud/ui.hpp"

namespace chicago {

namespace {

// speech_bubble.gd _ready
std::string wrap(const std::string& text) {
    std::vector<std::string> words;
    std::size_t from = 0;
    for (std::size_t at; (at = text.find(' ', from)) != std::string::npos; from = at + 1)
        words.push_back(text.substr(from, at - from));
    words.push_back(text.substr(from));
    std::string out;
    int count = 0;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const bool end = i + 1 == words.size();
        std::string word = words[i];
        if (count + int(word.size()) > 35) {
            const int at = std::clamp(count + int(word.size()) - 35, 0, int(word.size()));
            word.insert(std::size_t(at), "-\n");
            count = 0;
        }
        out += word;
        if (!end) out += " ";
        count += int(word.size());
        if (count > 30 && !end) out += "\n", count = 0;
    }
    return out;
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> out{""};
    for (const char c : text)
        if (c == '\n') out.emplace_back();
        else out.back() += c;
    return out;
}

}  // namespace

Speech::Speech(Renderer& renderer, std::string game_dir) : renderer_(renderer), game_(std::move(game_dir)) {}

void Speech::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    const std::string themes = game_ + "Assets/Themes/";
    // rasterised at twice the label's own size: they grow as the camera nears
    name_ = std::make_unique<Font>(renderer_, themes + "coolvetica rg.otf", 40, 4, scale);
    title_ = std::make_unique<Font>(renderer_, themes + "coolvetica rg.otf", 36, 4, scale);
    bubble_ = std::make_unique<Font>(renderer_, themes + "accid___.ttf", 72, 0, scale);
    rank_ = std::make_unique<Font>(renderer_, themes + "coolvetica rg it.otf", 96, 8, scale);
    if (!arrow_) arrow_ = renderer_.load_png(game_ + "Assets/Textures/UI/bubble_arrow.png");
}

void Speech::say(std::uint64_t who, const std::string& text, double speed) {
    if (text.empty()) return;
    Bubble b;
    b.text = wrap(text);
    b.every = std::max(float(speed) / 100, 1.0f / 60);
    b.wait = b.every;
    // a face typed as letters is shown, not read out
    constexpr const char* kFaces[]{":(", ":[", "D:", ";_;", ";~;", ":C", ":c", ":)", ":D", ":]", "xD", "xd", ">:(",
        "D:<", ">:[", ":/", ":|", ":3", ":3c", ">:3c", ">:3", "O.o", ":o", ":O", ":P", ":p", "XD", "D;", ";D", "T_T"};
    b.quiet.assign(b.text.size(), false);
    for (std::size_t at = 0; at < b.text.size();) {
        const std::size_t end = std::min(b.text.find_first_of(" \n", at), b.text.size());
        const std::string word = b.text.substr(at, end - at);
        for (const char* face : kFaces)
            if (word == face)
                for (std::size_t i = at; i < end; ++i) b.quiet[i] = true;
        at = end + 1;
    }
    std::vector<Bubble>& bubbles = speakers_[who].bubbles;
    bubbles.push_back(std::move(b));
    if (std::count_if(bubbles.begin(), bubbles.end(), [](const Bubble& o) { return !o.rank; }) > 4)
        bubbles.erase(std::find_if(bubbles.begin(), bubbles.end(), [](const Bubble& o) { return !o.rank; }));
}

void Speech::voice(std::uint64_t who, bool new_syllable) {
    Speaker& s = speakers_[who];
    if (new_syllable) s.mouth = s.mouth == 1 ? 2 : 1, s.mouth_frames = 10;
    else if (s.mouth) s.mouth_frames = std::max(s.mouth_frames, 4);  // a drawn out one stays open
}

void Speech::rank_up(std::uint64_t who) {
    Bubble b;
    b.text = "RANK UP!";
    b.rank = true;
    speakers_[who].bubbles.push_back(std::move(b));
}

std::vector<std::pair<std::uint64_t, char>> Speech::step() {
    std::vector<std::pair<std::uint64_t, char>> said;
    for (auto& [who, s] : speakers_) {
        for (Bubble& b : s.bubbles) {
            if (b.rank) {
                // level_bubble.gd: a letter each tenth of a second for five
                if (++b.ticks % 6 == 0) {
                    if (b.ticks < 300) ++b.shown;
                    else if (b.shown > 0) --b.shown;
                }
                continue;
            }
            if ((b.wait -= 1.0f / 60) > 0) continue;
            ++b.shown;
            if (b.shown <= int(b.text.size())) {
                const char letter = b.text[std::size_t(b.shown - 1)];
                if (std::isalpha(static_cast<unsigned char>(letter)) && !b.quiet[std::size_t(b.shown - 1)]) {
                    said.emplace_back(who, char(std::toupper(static_cast<unsigned char>(letter))));
                    // player_face.gd _talk: one of three mouths
                    s.mouth = int((turn_ += 7) % 3), s.mouth_frames = 15;
                }
                b.wait += b.every;
            } else {
                b.wait += 0.06f;
            }
            ++b.ticks;
        }
        std::erase_if(s.bubbles, [](const Bubble& b) {
            return b.rank ? b.ticks >= 300 && b.shown <= 0 : b.ticks >= std::max(b.text.size() * 2.5, 52.0);
        });
        if (s.mouth_frames > 0 && --s.mouth_frames == 0) s.mouth = 0;
    }
    return said;
}

int Speech::mouth(std::uint64_t who) const {
    const auto found = speakers_.find(who);
    return found == speakers_.end() ? 0 : found->second.mouth;
}

void Speech::draw(std::vector<Quad>& out, std::uint64_t who, const std::string& name, const std::string& title,
                  float x, float y, float px) {
    if (!name_) return;
    const float k = px / 120;  // the label's viewport: 120 pixels a unit
    const std::size_t first = out.size();
    // laid out about (0, 0), the bottom middle of the viewport, then placed
    auto write = [&](const Font& font, const std::string& text, float top, Color color, bool outlined) {
        const float left = -font.width(text) / 4;
        const std::size_t from = out.size();
        const Color ink{0.0627451f, 0.109804f, 0.192157f, 1};
        if (outlined)
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    if (dx || dy) font.draw(out, text, float(dx) * 4, float(dy) * 4, ink);
        font.draw(out, text, 0, 0, color);
        for (std::size_t i = from; i < out.size(); ++i) {
            out[i].x = out[i].x / scale_ / 2 + left;
            out[i].y = out[i].y / scale_ / 2 + top;
            out[i].w /= scale_ * 2;
            out[i].h /= scale_ * 2;
        }
    };
    const Color cream{1, 0.933333f, 0.835294f, 1};
    write(*title_, title, -23, {0.835294f, 0.666667f, 0.45098f, 1}, true);
    write(*name_, name, -51, cream, true);

    const auto found = speakers_.find(who);
    if (found != speakers_.end()) {
        // speech_bubble.tscn: the VBox stacks the words alone, 4 apart
        const float line = bubble_->height() / 2 + 3;  // label's line_spacing
        std::vector<std::pair<const Bubble*, float>> stack;  // with their tops
        float bottom = -96;  // bubble_box, newest lowest
        for (auto b = found->second.bubbles.rbegin(); b != found->second.bubbles.rend(); ++b) {
            const float top = bottom - (b->rank ? rank_->height() / 2 : float(lines_of(b->text).size()) * line - 3);
            stack.emplace_back(&*b, top);
            bottom = top - 4;
        }
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {  // newest drawn over
            const auto [b, top] = *it;
            if (b->rank) {
                const float left = -rank_->width(b->text) / 4, age = float(b->ticks) / 60;
                for (std::size_t i = 0; i < b->text.size() && int(i) < b->shown; ++i) {
                    if (b->text[i] == ' ') continue;
                    const float pen = i == 0 ? 0 : (rank_->width(b->text.substr(0, i)) + 8) / 2;
                    // RichTextLabel's [wave amp=50 freq=5], in its 512 wide box
                    const float lift = std::sin(5 * age + (256 + left + pen) / 50) * 5;
                    const std::string letter(1, b->text[i]);
                    auto glyph = [&](float dx, float dy, Color color) {
                        const std::size_t from = out.size();
                        rank_->draw(out, letter, dx, dy, color);
                        for (std::size_t q = from; q < out.size(); ++q) {
                            out[q].x = out[q].x / scale_ / 2 + left + pen;
                            out[q].y = out[q].y / scale_ / 2 + top + lift;
                            out[q].w /= scale_ * 2;
                            out[q].h /= scale_ * 2;
                        }
                    };
                    for (int k = 0; k < 16; ++k)  // the outline, four pixels round
                        glyph(std::cos(float(k) * 0.3926991f) * 8 * scale_, std::sin(float(k) * 0.3926991f) * 8 * scale_, cream);
                    glyph(0, 0, {1, 0, 0.192157f, 1});
                }
                continue;
            }
            const std::vector<std::string> lines = lines_of(b->text);
            const float h = float(lines.size()) * line - 3;
            float w = 0;
            for (const std::string& l : lines) w = std::max(w, bubble_->width(l) / 2);
            const Rect body{-w / 2 - 24, top - 8, w + 48, h + 16};
            // Panel2: a shadow that has all but faded out past the cream
            out.push_back(box_quad(body.grown(8, 8), 1, {0.06f, 0.11f, 0.19f, 0.04f}, 40));
            out.push_back(box_quad(body.grown(4, 4), 1, {0.06f, 0.11f, 0.19f, 0.07f}, 36));
            out.push_back(box_quad(body, 1, cream, std::min(32.0f, body.h / 2)));
            int left = b->shown;
            for (std::size_t i = 0; i < lines.size() && left > 0; ++i) {
                // each line stays where it will be once complete
                const std::string part = lines[i].substr(0, std::size_t(left));
                const float shift = -bubble_->width(lines[i]) / 4 + bubble_->width(part) / 4;
                const std::size_t from = out.size();
                write(*bubble_, part, top + float(i) * line, {0.415686f, 0.266667f, 0.12549f, 1}, false);
                for (std::size_t q = from; q < out.size(); ++q) out[q].x += shift;
                left -= int(lines[i].size()) + 1;
            }
            // the tail hangs from under the words, over the panel's lower edge
            out.push_back(box_quad(arrow_, {-64, top + h, 128, 128}, 1));
        }
    }
    for (std::size_t i = first; i < out.size(); ++i) {
        Quad& q = out[i];
        q.world = true;  // a label in the 3D view: as coarse as the rest of it
        q.x = (x + q.x * k) * scale_;
        // the viewport's bottom edge is 0.197 units under the anchor
        q.y = (y + 0.197f * px + q.y * k) * scale_;
        q.w *= k * scale_, q.h *= k * scale_;
        q.radius *= k * scale_;
    }
}

}  // namespace chicago
