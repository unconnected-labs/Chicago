#include "app/loading.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {

constexpr const char* kTips[]{
    "Fish tend to like it if you've moved your bobber recently!",
    "It's Fishing: [color=#d5aa73]On The Web![/color]",
    "im aware its not technically 'on the web', but 'OnlineConnectionFishing' doesnt quite have the same ring",
    "The bigger and rarer the Fish- the more it sells for!",
    "You can invest your money on new [color=#d5aa73]Bait[/color] types and upgrades to get bigger and better Fish!",
    "Be sure to keep your [color=#d5aa73]Bait[/color] stocked! Can't catch any Fish without bait!",
    "the [color=#d5aa73]void[/color] does not exist.",
    "Pressing [color=#d5aa73]Jump[/color] while in the air makes you [color=#d5aa73]Dive[/color] forward!",
    "Fish tend to be more active where it's raining!",
    "You can store a single fish in the [color=#d5aa73]Aquarium[/color] for all other [color=#d5aa73]WEBFISHERS[/color] to see!",
    "You can [color=#d5aa73]Right Click[/color] an item in your inventory to [color=#d5aa73]Favorite[/color] it- preventing it from being sold!",
    "You can press the [color=#d5aa73]1-5 Number Keys[/color] to put an item onto your hotbar!",
    "You can [color=#d5aa73]Sneak[/color] by holding your [color=#d5aa73]Sneak[/color] key (by default, [color=#d5aa73]CTRL[/color])! [color=#d5aa73]Sneak[/color]ing does nothing. Yeah.",
    "Fish can roll.",
    "Be sure to swap up what [color=#d5aa73]Lure[/color] you're using to fit the type of fish you're trying to catch!",
    "Check in on your [color=#d5aa73]Questboard[/color] to get rewards for completing [color=#d5aa73]Quests[/color]!",
    "[color=#d5aa73]Ripples[/color] have a guaranteed Fish catch in them, as well as having a higher chance of rewarding higher quality Fish!",
    "I've heard shooting stars are quite common to see around [color=#d5aa73]Pawprint Point[/color]...",
    "Be sure to get some drinks from the [color=#d5aa73]Vending Machine[/color]!",
    "[color=#d5aa73]Pawprint Point[/color]: Come for the Fishing, stay for the Gambling!",
    "[color=#d5aa73]WEBFISHING![/color] We-B-Fishing!",
    "Pro Fishing Tip: [color=#d5aa73]Hydrate![/color]",
    "If you delete your save files you will lose your progress!",
    "you can love a fish but a fish can never love you back",
    "Use [color=#d5aa73]Super Bounce Brew[/color] to explore areas that might seem unreachable, like behind walls!",
    "God I Love Fishing!",
    "Despite the name, this game is [color=#d5aa73]100% spider free[/color].",
    "ti- ...wait what did anyone else just see that?",
    "[color=#d5aa73]Noun[/color], The pointed or rounded end or extremity of something slender or tapering.",
    "if you ignore it, maybe it will go away",
    "Size doesn't matter! Unless...",
    "Uninstalling this game will delete it!",
    "You can change the level of pixelization in the game options, to your preference!",
    "run.",
    "Click as fast as you can to break down [color=#d5aa73]barriers[/color] while fishing!",
    "Many of the face sprites and cosmetics were made by wonderful and talented artists, which you can see in the credits!",
};

}  // namespace

void Loading::show(const std::string& label) {
    shown_ = true;
    label_ = label;
    time_ = tip_time_ = 0;
    changed_ = true;
    new_tip();
}

void Loading::new_tip() {
    std::size_t at = 0;
    do at = random_() % std::size(kTips);
    while (std::find(used_.begin(), used_.end(), at) != used_.end());
    used_.push_back(at);
    if (used_.size() > 10) used_.clear();
    tip_ = std::string("TIP: ") + kTips[at];
}

void Loading::update(float dt) {
    if (!shown_) return;
    time_ += dt;
    tip_time_ += dt;
    // every 6 s: a second to fade out, the new tip, a second to fade in
    if (tip_time_ >= 7 && !changed_) changed_ = true, new_tip();
    if (tip_time_ >= 12) tip_time_ -= 6, changed_ = false;
}

void Loading::draw(std::vector<Quad>& out, float scale, float width, float height, bool cancel, float mouse_x,
                   float mouse_y, bool held) {
    if (!shown_) return;
    if (scale != scale_) {
        scale_ = scale;
        font_.reset();
        font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
    }
    out.push_back({Renderer::kWhite, 0, 0, width, height, kInk});
    const float line = std::floor(font_->height()) * scale;
    // the tip's lines: words, each with its own colour
    struct Word { std::string text; bool tan; float width; bool spaced; };
    std::vector<std::vector<Word>> lines{{}};
    bool tan = false, spaced = false;  // spaced: a space came before this run
    float used = 0;
    std::string word;
    // a space between two letters is its advance and the theme's extra spacing on both sides
    const float space = (font_->width("a a") - font_->width("aa")) * scale, most = 480 * scale;
    auto flush = [&] {
        if (word.empty()) return;
        const float w = font_->width(word) * scale;
        if (spaced && used + space + w > most && !lines.back().empty()) lines.emplace_back(), used = 0;
        if (lines.back().empty()) spaced = false;
        used += (spaced ? space : 0) + w;
        lines.back().push_back({word, tan, w, spaced});
        word.clear();
        spaced = false;
    };
    for (std::size_t i = 0; i < tip_.size(); ++i) {
        if (tip_.compare(i, 7, "[color=") == 0) flush(), tan = true, i = tip_.find(']', i);
        else if (tip_.compare(i, 8, "[/color]") == 0) flush(), tan = false, i += 7;
        else if (tip_[i] == ' ') flush(), spaced = true;
        else word += tip_[i];
    }
    flush();
    const float tall = line * float(lines.size() + 1) + 50 * scale;
    float y = std::floor((height - tall) / 2);
    const std::string head = label_ + std::string(std::size_t(int(time_ / 0.5f) % 4), '.');
    font_->draw(out, head, std::floor((width - font_->width(head) * scale) / 2), y, kCream);
    y += line + 50 * scale;
    const float phase = tip_time_ - 6;
    const float alpha = tip_time_ < 6 ? 1.0f : phase < 1 ? 1 - phase : std::min(phase - 1, 1.0f);
    for (const auto& words : lines) {
        float total = 0;
        for (const Word& w : words) total += w.width + (w.spaced ? space : 0);
        float x = std::floor((width - total) / 2);
        for (const Word& w : words) {
            Color c = w.tan ? kTan : kCream;
            c.a = alpha;
            x += w.spaced ? space : 0;
            font_->draw(out, w.text, std::round(x), std::round(y), c);
            x += w.width;
        }
        y += line;
    }
    cancel_ = {0, 0, 0, 0};
    if (cancel) {
        // loading_menu.tscn: accross the middle 16%, down at the foot
        cancel_ = {0.42f * width, 0.94f * height - 34 * scale, 0.16f * width, 0.006f * height + 34 * scale};
        const bool over = cancel_.contains(mouse_x, mouse_y), down = over && held, lit = over && !held;
        const float wide = (lit ? 3 : 2) * scale, tall = (lit ? 1 : 0) * scale;
        out.push_back({Renderer::kWhite, cancel_.x - wide, cancel_.y - tall, cancel_.w + 2 * wide, cancel_.h + 2 * tall,
                       lit ? Color{0.611765f, 0.568627f, 0.290196f, 1} : kGreen});
        out.back().radius = 12 * scale;
        font_->draw(out, "CANCEL", std::round(cancel_.x + (cancel_.w - font_->width("CANCEL") * scale) / 2),
                    std::round(cancel_.y + (cancel_.h - line) / 2), down ? kTan : kCream);
    }
}

}  // namespace chicago
