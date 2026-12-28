// Shops
#include "hud/game_ui_internal.hpp"
#include "game/game_internal.hpp"

namespace chicago {

// --- shop ---------------------------------------------------------------

namespace {

struct BaitInfo { const char *id, *name, *icon; };
// PlayerData.BAIT_DATA
constexpr BaitInfo kBaits[]{{"worms", "Worms", "2"},       {"cricket", "Crickets", "3"},
                            {"leech", "Leeches", "4"},      {"minnow", "Minnows", "5"},
                            {"squid", "Squid", "6"},        {"nautilus", "Nautiluses", "7"},
                            {"gildedworm", "Gilded Worm", "25"}};

std::int64_t whole(const Variant* v, std::int64_t otherwise = 0) { return v ? v->as_int() : otherwise; }

}  // namespace

ShopScreen::ShopScreen(Renderer& renderer, Audio& audio, const std::string& game_dir)
    : renderer_(renderer), audio_(audio), game_(game_dir) {
    bell_ = audio.load(game_dir + "Sounds/store_bell.ogg");
    cash_sound_[0] = audio.load(game_dir + "Sounds/cash1.ogg");
    cash_sound_[1] = audio.load(game_dir + "Sounds/cash2.ogg");
}

TextureId ShopScreen::texture(const std::string& path) {
    auto found = textures_.find(path);
    if (found == textures_.end()) found = textures_.emplace(path, renderer_.load_png(game_ + path)).first;
    return found->second;
}

void ShopScreen::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
        small_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/coolvetica condensed rg.otf", 22, 0, scale);
}

bool ShopScreen::open(const std::string& id, const Variant& player) {
    setup_ = load_shop(game_, id);
    if (setup_.empty()) return false;
    shown_ = true;
    pressed_ = false;
    alpha_ = 0;
    scroll_ = 0;
    cash_ = float(whole(player.find("money")));
    line_ = setup_.greet.empty() ? std::string() : setup_.greet[random_() % setup_.greet.size()];
    voice_ = setup_.voice.empty() ? -1 : audio_.load(game_ + setup_.voice);
    typed_ = type_timer_ = 0;
    floats_.clear();
    audio_.play(bell_, -16);
    return true;
}

void ShopScreen::scroll(int rows) {
    scroll_ = std::clamp(scroll_ + float(rows) * 130, 0.0f, std::max(tall_ - (694 - cut()), 0.0f));
}

// _slot_used: the clerk answers, and the word floats off the mouse
void ShopScreen::used(const std::string& floating) {
    if (!setup_.thanks.empty()) line_ = setup_.thanks[random_() % setup_.thanks.size()];
    typed_ = type_timer_ = 0;
    audio_.play(cash_sound_[random_() % 2], -6);
    if (!floating.empty()) floats_.push_back({floating, mouse_x_, mouse_y_, 0});
}

// the categories one under another, as shop.gd's _add_category stacks them
std::vector<ShopScreen::Heading> ShopScreen::headings(const Variant& player, const GameData& game,
                                                      std::vector<Button>* out) const {
    std::vector<Heading> heads;
    const std::int64_t money = whole(player.find("money")), loan = whole(player.find("loan_level"));
    float y = 212 - scroll_;
    for (const ShopSetup::Category& c : setup_.categories) {
        const bool locked = c.loan_lock > loan;
        heads.push_back({locked ? "LOCKED" : c.title, y, y + 48});
        y += 112;
        int n = 0;
        auto place = [&](Button b) {
            b.rect = {232 + float(n % 8) * 107, y + float(n / 8) * 130, 92, 92};
            ++n;
            if (out) out->push_back(std::move(b));
        };
        if (c.restock) {
            const std::int64_t most = std::max<std::int64_t>(whole(player.find("max_bait"), 5), 1);
            const Variant* unlocked = player.find("bait_unlocked");
            const Variant* stock = player.find("bait_inv");
            for (const BaitInfo& bait : kBaits) {
                if (!unlocked || !unlocked->contains(bait.id)) continue;
                const std::int64_t have = whole(stock ? stock->find(bait.id) : nullptr);
                Button b{What::Bait, {}};
                b.cost = restock_cost(bait.id, have, most);
                b.bait = bait.id;
                b.icon = std::string("Assets/Textures/UI/bait_icons") + bait.icon + ".png";
                b.name = std::string(bait.name) + " Bait Restock";
                b.price = "$" + std::to_string(b.cost);
                b.disabled = b.cost > money;
                b.body = std::string("refills ") + bait.name + " bait." +
                         (b.cost <= 0 ? std::string()
                          : b.disabled ? "\nCosts $" + std::to_string(b.cost) + ". Cannot Afford."
                                       : "\nCosts $" + std::to_string(b.cost));
                place(std::move(b));
            }
        }
        if (c.sell) {
            const Variant* inventory = player.find("inventory");
            const std::vector<std::int64_t> refs = sellable(player, game);
            for (std::size_t i = 0; i < refs.size() && i < 15 && inventory; ++i) {
                for (const Variant& entry : inventory->items()) {
                    if (whole(entry.find("ref")) != refs[i]) continue;
                    const Variant* id = entry.find("id");
                    const auto found = id ? game.items.find(id->as_string()) : game.items.end();
                    if (found == game.items.end()) break;
                    Button b{What::Item, {}};
                    b.cost = item_worth(game, entry);
                    b.ref = refs[i];
                    b.icon = found->second.icon;
                    b.price = "$" + std::to_string(b.cost);
                    const std::int64_t quality = std::clamp<std::int64_t>(whole(entry.find("quality")), 0, 5);
                    b.name = item_label(entry, found->second.name, found->second.uses_size, found->second.average_size);
                    b.quality = int(quality);
                    b.body = found->second.description;
                    // button_sell.gd gets the same line as anything bought: what its worth
                    if (b.cost > 0) b.body += "\nCosts $" + std::to_string(b.cost);
                    place(std::move(b));
                    break;
                }
            }
            // "sell all" shares the heading's line
            if (out) out->push_back({What::SellAll, {936, heads.back().label + 19.2f, 176, 33.6f}});
        }
        for (const ShopSetup::Entry& e : c.entries) {
            const Offer o = offer(e, player, game);
            Button b{What::Buy, {}};
            b.entry = &e;
            b.cost = o.cost;
            b.icon = o.icon;
            b.name = o.name;
            b.body = o.desc;
            b.price = o.price;
            b.tint = o.tint;
            b.disabled = o.owned || o.locked || locked;
            if (b.disabled) b.tint.r *= 0.6f, b.tint.g *= 0.6f, b.tint.b *= 0.6f;
            place(std::move(b));
        }
        float tall = n > 0 ? float((n + 7) / 8) * 130 - 22 : 0;
        if (const Variant* quests = c.quests ? player.find("quests") : nullptr) {
            // those ready to claim come first
            for (const bool ready : {true, false})
                for (const auto& [id, q] : quests->pairs()) {
                    if ((whole(q.find("progress")) >= whole(q.find("goal_amt"))) != ready) continue;
                    if (out) {
                        Button b{What::Quest, {232, y + tall, 880, 72}};
                        b.ref = id.as_int();
                        b.disabled = !ready;
                        out->push_back(std::move(b));
                    }
                    tall += 88;  // 72 high, 16 apart
                }
        }
        if (c.camp) {
            if (out) {
                Button b{What::Camp, {232, y, 880, 120}};
                b.disabled = camp(player).tier > 2 || money < camp(player).pay;
                out->push_back(std::move(b));
            }
            tall = 130;
        }
        y += tall;
    }
    const_cast<ShopScreen*>(this)->tall_ = y + scroll_ - 190;
    return heads;
}

std::vector<ShopScreen::Button> ShopScreen::buttons(const Variant& player, const GameData& game) const {
    std::vector<Button> out{{What::Close, thumbs_ ? Rect{1112, 124, 80, 80} : Rect{1135, 147, 34, 34}}};
    headings(player, game, &out);
    // what the panel's edges cut off entirely is not there
    std::erase_if(out, [this](const Button& b) {
        return b.what != What::Close && (b.rect.y + b.rect.h < 186 || b.rect.y > 884 - cut());
    });
    return out;
}

bool ShopScreen::release(Variant& player, const GameData& game) {
    if (!std::exchange(pressed_, false) || !shown_) return false;
    for (const Button& b : buttons(player, game)) {
        if (!b.rect.contains(mouse_x_, mouse_y_) || b.disabled) continue;
        if (b.what != What::Close && (mouse_y_ < 186 || mouse_y_ > 884 - cut())) continue;  // cut off
        switch (b.what) {
        case What::Close: close(); return false;
        case What::SellAll: {
            int earned = 0;
            const int sold = sell_all(player, game, earned);
            notice_ = "sold all " + std::to_string(sold) + " item(s) for $" + std::to_string(earned);
            if (sold) audio_.play(cash_sound_[random_() % 2], -6);
            return sold > 0;
        }
        case What::Bait:
            if (Variant* stock = player.find("bait_inv")) {
                stock->set(b.bait.c_str(), whole(player.find("max_bait"), 5));
                player.set("money", whole(player.find("money")) - b.cost);
                if (const Variant* chosen = player.find("bait_selected"); !chosen || chosen->as_string().empty())
                    player.set("bait_selected", Variant(b.bait));
                notice_ = b.name.substr(0, b.name.size() - 8) + " refilled!";  // "... bait refilled!"
                used("purchased!");
                return true;
            }
            return false;
        case What::Item:
            sell_one(player, game, b.ref);
            used("sold!");
            return true;
        case What::Buy:
            if (!b.entry) return false;
            notice_ = buy(*b.entry, player, game);
            used("purchased!");
            return true;
        case What::Quest: {
            const std::string said = claim_quest(player, game, b.ref);
            if (said.empty()) return false;
            used("quest claimed!");
            return true;
        }
        case What::Camp:
            if (!pay_camp(player, game)) return false;
            used("paid!");
            return true;
        }
    }
    return false;
}

void ShopScreen::step() {
    alpha_ += ((shown_ ? 1.0f : 0.0f) - alpha_) * 0.2f;
    if (++type_timer_ >= 3 && typed_ < int(line_.size())) {
        type_timer_ = 0;  // every 0.05 s, a syllable for all but dots
        const char letter = line_[std::size_t(typed_++)];
        if (shown_ && letter != '.' && letter != ' ' && letter != ',') audio_.play(voice_, 0);
    }
    for (Float& f : floats_) f.y -= 0.4f, ++f.age;
    std::erase_if(floats_, [](const Float& f) { return f.age >= 70; });
}

void ShopScreen::draw(std::vector<Quad>& out, const Variant& player, const GameData& game, float width,
                      float height) {
    if (alpha_ <= 0.02f) return;
    const std::size_t first = out.size();
    cash_ += (float(whole(player.find("money"))) - cash_) * 0.2f;
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), c);
    };
    auto centred = [&](const std::string& s, Rect r, Color c) {
        write(s, r.x + (r.w - font_->width(s)) / 2, r.y + (r.h - font_->height()) / 2, c);
    };
    auto image = [&](const std::string& path, Rect r) { out.push_back(box_quad(texture(path), r, scale_)); };

    box({192, 162, 960, 756 - cut()}, kCream, 32);
    box({208, 178, 928, 724 - cut()}, kPanel, 32);
    const std::string knot = "Assets/Textures/UI/knot_sep.png";
    const std::size_t scrolled = out.size();
    for (const Heading& h : headings(player, game, nullptr)) {
        if (h.knot + 64 >= 186 && h.knot <= 884 - cut()) image(knot, {416, h.knot, 512, 64});
        if (h.label + 64 >= 186 && h.label <= 884 - cut()) write(h.text, 232, h.label + (64 - font_->height()) / 2, kCream);
    }

    const Button* hovered = nullptr;
    std::string rewards_tip;  // the quest under the mouse
    int cards = 0;
    const std::vector<Button> all = buttons(player, game);
    for (const Button& b : all) {
        const bool over = shown_ && b.rect.contains(mouse_x_, mouse_y_) &&
                          (b.what == What::Close || (mouse_y_ >= 186 && mouse_y_ <= 884 - cut()));
        if (over) hovered = &b;
        if (b.what == What::Close) {
            continue;  // drawn after the clip
        } else if (b.what == What::Quest) {
            const Variant* quests = player.find("quests");
            if (!quests) continue;
            for (const auto& [id, q] : quests->pairs()) {
                if (id.as_int() != b.ref) continue;
                auto string = [&](const char* key) { const Variant* v = q.find(key); return v ? v->as_string() : std::string(); };
                const Variant* hidden_value = q.find("hidden");
                const bool hidden = hidden_value && hidden_value->as_int() != 0;
                const std::int64_t progress = whole(q.find("progress")), goal = whole(q.find("goal_amt"), 1);
                const Rect r = b.rect;
                const std::int64_t tier = whole(q.find("tier"));
                const bool claim = progress >= goal;
                const float pulse = 0.6f + 0.4f * std::sin(float(SDL_GetTicks()) * 0.006f);
                if (claim) box(r.grown(8, 8), {kGreen.r, kGreen.g, kGreen.b, pulse}, 32);
                // secondary.tres, every other one a shade down (self_modulate)
                const bool alt = cards++ % 2 != 0;
                const Color fill = alt ? Color{kCream.r * 0.969f, kCream.g * 0.933f, kCream.b * 0.882f, 1} : kCream;
                box(r.grown(2, 2), over ? kGreen : fill, 32);
                if (over) box(r.inset(2), fill, 28);
                std::string icon = hidden ? "Assets/Textures/questionmark2.png" : string("icon");
                if (icon.starts_with("res://")) icon = icon.substr(6);
                // the one animated quest pic (frame 0 of void_fish_animated.tres)
                if (icon.ends_with("void_fish_animated.tres")) icon = "Assets/Textures/Creatures/VoidFish/voidfish1.png";
                if (icon.ends_with(".png")) image(icon, {r.x + 69, r.y, 72, 72});
                const std::string title = hidden ? "Catch ???" : string("title");
                small_->draw(out, title, std::round((r.x + 215) * scale_), std::round((r.y + 2) * scale_), kBrown);
                // the bar
                const Rect bar{r.x + 217.3f, r.y + 31.3f, 416.4f, 34.1f};
                box(bar.grown(2, 0), kBrown, 12);
                const float done = std::clamp(float(progress) / float(std::max<std::int64_t>(goal, 1)), 0.0f, 1.0f);
                if (done > 0) box(Rect{bar.x, bar.y, std::max(bar.w * done, 24.0f), bar.h}.grown(2, 0), kGreen, 12);
                centred(claim ? "CLAIM REWARD!" : std::to_string(progress) + "/" + std::to_string(goal), bar,
                        {kCream.r, kCream.g, kCream.b, claim ? pulse : 1.0f});
                // the tier, on its own green disc over the corner
                const Rect badge{r.x - 11.7f, r.y - 6.3f, 42.2f, 32.9f};
                box(badge, kGreen, 16);
                centred(std::to_string(tier + 1), badge, kCream);
                auto amount = [&](const char* key) {
                    const Variant* v = q.find(key);
                    return std::to_string(std::llround(v ? v->as_real() : 0.0));
                };
                // the pay, and beside it whatever else comes with it
                const Variant* rewards = q.find("rewards");
                std::string reward = rewards && std::int64_t(rewards->items().size()) > tier
                                         ? rewards->items()[std::size_t(tier)].as_string() : std::string();
                std::string also, picture;
                Color tint{1, 1, 1, 1};
                if (reward.starts_with("$")) {
                    if (const auto item = game.items.find(reward.substr(1)); item != game.items.end())
                        also = item->second.name + " item", picture = item->second.icon;
                } else if (!reward.empty()) {
                    if (reward.starts_with("*")) reward.erase(0, 1);
                    if (const auto worn = game.cosmetics.find(reward); worn != game.cosmetics.end())
                        also = worn->second.name + " cosmetic", picture = worn->second.icon, tint = worn->second.main_color;
                }
                if (picture.starts_with("res://")) picture = picture.substr(6);
                const Rect cash{r.x + (also.empty() ? 768.7f : 677.6f), r.y + 29.7f, 100, 32.9f};
                box(cash, kGreen, 16);
                centred("$" + amount("gold_reward"), cash, kCream);
                if (!also.empty()) {
                    const Rect extra{r.x + 781.6f, r.y + 29.7f, 87, 32.9f};
                    box(extra, kGreen, 16);
                    if (!picture.empty()) {
                        image(picture, {extra.x + (extra.w - extra.h) / 2, extra.y, extra.h, extra.h});
                        out.back().tint = tint;
                    }
                }
                if (over) rewards_tip = "$" + amount("gold_reward") + "\n" + amount("xp_reward") + "xp" +
                                        (also.empty() ? "" : "\n" + also);
                break;
            }
        } else if (b.what == What::Camp) {
            const Camp c = camp(player);
            box(b.rect, kCream, 24);
            write("CAMP TIER: " + std::to_string(c.tier + 1), b.rect.x + 20, b.rect.y + 14, kBrown);
            const Rect bar{b.rect.x + 20, b.rect.y + 60, b.rect.w - 40, 40};
            box(bar, kBrown, 12);
            const float done = c.tier >= 3 ? 1.0f : float(c.total - c.left) / float(c.total);
            if (done > 0.02f) box({bar.x, bar.y, bar.w * done, bar.h}, kGreen, 12);
            centred(c.tier >= 3 ? "MAX LEVEL" : "$" + std::to_string(c.left) + " REMAINING", bar, kCream);
            const Rect pay{b.rect.x + b.rect.w - 220, b.rect.y + 10, 200, 40};
            box(pay, b.disabled ? kBrown : over ? kOlive : kGreen, 12);
            centred(c.tier >= 3 ? "MAXED" : "Pay $" + std::to_string(c.pay), pay, kCream);
        } else if (b.what == What::SellAll) {
            box(b.rect.grown(2, 0), over ? kOlive : kGreen, 12);
            centred("sell all", b.rect, kCream);
        } else {
            // secondary.tres: a cream tile, green-edged under the mouse
            Quad tile = box_quad(b.rect.grown(2, 2), scale_, b.disabled ? kBrown : kCream, 32);
            out.push_back(tile);
            if (over && !b.disabled) {
                box(b.rect.grown(2, 2), kGreen, 32);
                box(b.rect.inset(2), kCream, 28);
            }
            if (!b.icon.empty()) {
                // Godot's expand_icon keeps the pic's shape: a mouth is wide
                Rect r = over && !b.disabled ? b.rect.inset(4) : b.rect;
                int wide = 0, tall = 0;
                png_size(game_ + b.icon, wide, tall);
                if (wide > tall && tall > 0) {
                    const float h = r.h * float(tall) / float(wide);
                    r.y += (r.h - h) / 2, r.h = h;
                }
                image(b.icon, r);
                out.back().tint = b.tint;
            }
            const std::string price = b.price;
            const float wide = std::max(62.0f, font_->width(price));
            const Rect tag{b.rect.x + 46, b.rect.y + 72, wide, 36};
            box(tag.grown(4, 0), kGreen, 18);
            centred(price, tag, kCream);
        }
    }

    for (std::size_t i = scrolled; i < out.size(); ++i)
        out[i].clip_x = 208 * scale_, out[i].clip_y = 186 * scale_, out[i].clip_w = 928 * scale_, out[i].clip_h = (698 - cut()) * scale_;
    for (const Button& b : all)
        if (b.what == What::Close) {
            if (thumbs_) {
                close_button(out, b.rect, scale_, b.rect.contains(mouse_x_, mouse_y_));
                continue;
            }
            box(b.rect, b.rect.contains(mouse_x_, mouse_y_) ? kOlive : kGreen, 12);
            centred("x", b.rect, kCream);
        }
    box({965.2f, 190, 158, 34}, kGreen, 17);
    {
        // nine digits, the leading zeros faded
        const std::string money = std::to_string(std::max<long>(std::lround(cash_), 0));
        const std::string zeros(money.size() < 9 ? 9 - money.size() : 0, '0');
        float x = 1111.2f - font_->width("$ " + zeros + money);
        const float y = 190 + (34 - font_->height()) / 2;
        write("$ ", x, y, kCream);
        x += font_->width("$ ");
        write(zeros, x, y, kPanel);
        write(money, x + font_->width(zeros), y, kCream);
    }
    // main.tres VScrollBar, only when there is more than fits
    if (const float most = tall_ - (694 - cut()); most > 0) {
        const Rect bar{1122, 232, 12, 640 - cut()};
        const float grab = std::max(bar.h * (698 - cut()) / (698 - cut() + most), 24.0f);
        const bool near = bar.grown(8, 0).contains(mouse_x_, mouse_y_);
        if (pressed_ && near) scroll_ = std::clamp((mouse_y_ - bar.y - grab / 2) / (bar.h - grab) * most, 0.0f, most);
        box(bar, kInk, 4);
        box({bar.x, bar.y + (bar.h - grab) * std::min(scroll_, most) / most, bar.w, grab}, near ? kOlive : kGreen, 4);
    }
    {
        // shop.tscn's pulsing hints
        auto hint = [&](const char* label, float y) {
            const Rect r{546, y, 307, 43};
            box(r.grown(5, 5), kGreen, 24);
            box(r, kCream, 20);
            centred(label, r, kGreen);
        };
        if (scroll_ > 0) hint("Scroll up for more!", 236);
        if (scroll_ < tall_ - (704 - cut())) hint("Scroll down for more!", 873 - cut());
    }
    {
        const std::size_t count = setup_.categories.size() && setup_.categories.back().sell ? sellable(player, game).size() : 0;
        if (count > 15)
            for (const Button& b : all)
                if (b.what == What::SellAll && b.rect.y + 260 < 880 - cut()) {
                    write("and " + std::to_string(count - 15) + " more...", 232 + 7 * 107, b.rect.y + 210, kCream);
                    break;
                }
    }

    // the shop's name on a tilted tag
    {
        constexpr float kTilt = -2.7f * 3.14159265f / 180;
        const Rect tag{90.29f, 103.64f, 215, 76};
        const std::size_t start = out.size();
        box(tag, kGreen, 32);
        centred(setup_.title, tag, kCream);
        const float ox = tag.x * scale_, oy = tag.y * scale_, c = std::cos(kTilt), s = std::sin(kTilt);
        for (std::size_t i = start; i < out.size(); ++i) {
            const float dx = out[i].x - ox, dy = out[i].y - oy;
            out[i].x = ox + dx * c - dy * s;
            out[i].y = oy + dx * s + dy * c;
            out[i].angle = kTilt;
        }
    }
    // the clerk
    if (!line_.empty()) {
        box({1200, 766.8f - cut(), 623.7f, 151.1f}, kCream, 32);
        image("Assets/Textures/UI/dialogue_arrow.png", {1231, 710 - cut(), 64, 64});
        write(line_.substr(0, std::size_t(typed_)), 1216, 782.8f - cut(), kBrown);
    }

    for (const Float& f : floats_) write(f.text, f.x, f.y, rgb(0.643137f, 0.666667f, 0.223529f));

    for (std::size_t i = first; i < out.size(); ++i) out[i].tint.a *= alpha_, out[i].border.a *= alpha_;
    if (!rewards_tip.empty())
        draw_tooltip(out, *font_, "Quest Rewards:", rewards_tip, mouse_x_, mouse_y_, width / scale_, height / scale_,
                     scale_, {}, 0, 0);
    if (hovered && (hovered->what == What::Bait || hovered->what == What::Item || hovered->what == What::Buy))
        draw_tooltip(out, *font_, hovered->name, hovered->body, mouse_x_, mouse_y_, width / scale_, height / scale_,
                     scale_, {}, hovered->quality, texture("Assets/Textures/UI/stars.png"));
}

}  // namespace chicago
