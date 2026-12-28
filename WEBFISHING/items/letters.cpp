#include "items/letters.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {
namespace {

constexpr Color kPaperCream{1, 0.933f, 0.835f, 1}, kPaperTan{0.835f, 0.667f, 0.451f, 1}, kPaperBrown{0.737f, 0.576f, 0.369f, 1},
    kPaperDark{0.545f, 0.388f, 0.227f, 1}, kPaperGreen{0.353f, 0.459f, 0.353f, 1}, kPaperHover{0.611765f, 0.568627f, 0.290196f, 1},
    kPaperField{0.737255f, 0.580392f, 0.376471f, 1}, kPaperText{0.415686f, 0.266667f, 0.12549f, 1},
    kPaperInk{0.415686f, 0.266667f, 0.12549f, 1};
// playerdata.gd LETTER_CLOSINGS
constexpr const char* kClosings[]{"From, ",      "With Love, ",       "Best Regards, ", "Talk Soon, ",
                                  "Watch out, ", "I'm approaching. ", ":3, "};
constexpr const char* kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string encode(const std::string& in) {
    std::string out;
    unsigned held = 0;
    int bits = 0;
    for (const unsigned char c : in) {
        held = (held << 8) | c, bits += 8;
        while (bits >= 6) out += kDigits[(held >> (bits -= 6)) & 63];
    }
    if (bits > 0) out += kDigits[(held << (6 - bits)) & 63];
    while (out.size() % 4) out += '=';
    return out;
}

// older letters were kept as plain text: give those back as they are
std::string decode(const std::string& in) {
    if (in.empty() || in.size() % 4) return in;
    std::string out;
    unsigned held = 0;
    int bits = 0;
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '=' && i + 2 >= in.size()) break;
        const char* found = std::char_traits<char>::find(kDigits, 64, in[i]);
        if (!found) return in;
        held = (held << 6) | unsigned(found - kDigits), bits += 6;
        if (bits >= 8) out += char((held >> (bits -= 8)) & 255);
    }
    return out;
}

// at most `length` bytes, never ending inside a UTF-8 character
std::string cut(std::string text, std::size_t length) {
    if (text.size() <= length) return text;
    while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80) --length;
    text.resize(length);
    return text;
}

std::string text_of(const Variant* v) { return v && v->type() == Variant::kString ? v->as_string() : std::string(); }
std::int64_t number_of(const Variant* v) { return v ? v->as_int() : 0; }

const Variant* find_letter(const Variant& player, std::int64_t id) {
    if (const Variant* mail = player.find("inbound_mail"))
        for (const Variant& letter : mail->items())
            if (number_of(letter.find("letter_id")) == id) return &letter;
    return nullptr;
}

void drop_letter(Variant& player, std::int64_t id) {
    if (Variant* mail = player.find("inbound_mail"))
        std::erase_if(mail->items(), [&](const Variant& l) { return number_of(l.find("letter_id")) == id; });
}

std::vector<std::string> wrap(const Font& font, const std::string& text, float width) {
    std::vector<std::string> lines{""};
    std::string word;
    auto place = [&] {
        if (!lines.back().empty() && font.width(lines.back() + word) > width) lines.emplace_back();
        for (const char c : word) {
            if (font.width(lines.back() + c) > width) lines.emplace_back();
            lines.back() += c;
        }
        word.clear();
    };
    for (const char c : text) {
        if (c == '\n') {
            place(), lines.emplace_back();
            continue;
        }
        word += c;
        if (c == ' ') place();
    }
    place();
    return lines;
}

// the bag's tabs node, and the inbox within it (margins 8, 16, -8, -8)
Rect inbox_of(float width, float height) {
    const float w = width - 24, h = height - 24;
    const Rect tabs = Rect{12 + 0.2f * w, 12 + 0.3f * h, 0.6f * w, 0.6f * h}.inset(12);
    return {tabs.x + 8, tabs.y + 16, tabs.w - 16, tabs.h - 24};
}
// the ScrollContainer in its panel: entries of 48, 7 apart
Rect list_of(float width, float height) {
    const Rect t = inbox_of(width, height);
    return Rect{t.x, t.y + 0.18f * t.h, t.w, 0.82f * t.h}.inset(10);
}
int rows_shown(float width, float height) { return std::max(int((list_of(width, height).h + 7) / 55), 1); }
// both letter scenes anchor their paper from 0.24 to 0.76
Rect paper_of(float width, float height) { return {0.24f * width, 0.24f * height, 0.52f * width, 0.52f * height}; }
Rect gifts_of(float width, float height) { return {0.2f * width, 0.2f * height, 0.6f * width, 0.6f * height}; }
int gift_rows(float width, float height) { return std::max(int((gifts_of(width, height).h - 160 + 24) / 114), 1); }

}  // namespace

Letters::Letters(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {}

void Letters::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
}

TextureId Letters::texture(const std::string& path) {
    auto found = textures_.find(path);
    if (found == textures_.end()) found = textures_.emplace(path, renderer_.load_png(game_ + path)).first;
    return found->second;
}

// item_select.gd: not what cannot be given up, nor what is locked
std::vector<int> Letters::giftable(const Variant& player, const GameData& game) {
    std::vector<int> out;
    const Variant* inventory = player.find("inventory");
    const Variant* locked = player.find("locked_refs");
    for (std::size_t i = 0; inventory && i < inventory->items().size(); ++i) {
        const Variant& entry = inventory->items()[i];
        const auto item = game.items.find(text_of(entry.find("id")));
        if (item == game.items.end() || item->second.unselectable) continue;
        const std::int64_t ref = number_of(entry.find("ref"));
        if (locked && std::any_of(locked->items().begin(), locked->items().end(),
                                  [&](const Variant& v) { return v.as_int() == ref; }))
            continue;
        out.push_back(int(i));
    }
    return out;
}

// everything is placed as the four scenes anchor it
std::vector<Letters::Button> Letters::buttons(const Variant& player, const GameData& game, float width,
                                              float height) const {
    std::vector<Button> out;
    auto add = [&](const char* kind, int index, Rect r, std::string text) {
        out.push_back({kind, index, r, std::move(text)});
    };
    auto wide = [&](const std::string& t) { return font_ ? font_->width(t) : 90.0f; };
    const Rect paper = paper_of(width, height);
    if (page_ == Page::List) {
        const Rect t = inbox_of(width, height);
        add("create", 0, {t.x, t.y + 0.02f * t.h, t.w - 0.2f, 0.08f * t.h + 0.045f}, "CREATE LETTER");
        const Variant* mail = player.find("inbound_mail");
        const int count = mail ? int(mail->items().size()) : 0;
        const Rect list = list_of(width, height);
        for (int i = scroll_; i < std::min(count, scroll_ + rows_shown(width, height)); ++i) {
            const Variant& letter = mail->items()[std::size_t(i)];
            const float y = list.y + float(i - scroll_) * 55;
            // HBoxContainer: 0.65 to 0.98 across, 14 apart, shared 1 to 0.35
            const float bx = list.x + 0.65f * list.w + 0.96f, bw = 0.33f * list.w - 1.2f;
            const float small = std::max((bw - 14) * 0.35f / 1.35f,
                                         number_of(letter.find("letter_id")) == doomed_ ? wide("Are you sure?") + 8 : 0.0f);
            add("view", i, {bx, y + 4, bw - 14 - small, 40}, "view");
            add("delete", i, {bx + bw - small, y + 4, small, 40},
                number_of(letter.find("letter_id")) == doomed_ ? "Are you sure?" : "DELETE");
        }
    } else if (page_ == Page::Write) {
        // a VBox inset 12, 4 apart, the body takes what is left
        const Rect in = paper.inset(12);
        const float foot = in.y + in.h - 34, row = foot - 4 - 64, top = in.y + 144;
        add("subject", 0, {in.x, in.y, in.w, 34}, "");
        add("to", 0, {in.x, in.y + 38, in.w, 34}, "");
        add("body", 0, {in.x, top, in.w, row - 4 - top}, "");
        const std::string me = people_.empty() ? std::string("NAME") : people_.front().name;
        const float name = wide(me), spare = in.w - 2 * 12 - name, closing = spare * 0.7f / 3.2f;
        add("closing", 0, {in.x + in.w - name - 12 - closing, row, closing, 64}, "");
        // cancel, space, add gifts, Send: 0.5, 2.5, 0.6 and 0.78
        const float share = (in.w - 3 * 12) / 4.38f;
        const std::string gifts =
            gifts_.empty() ? "Add Gifts" : "Add Gifts (" + std::to_string(gifts_.size()) + ")";
        const float send = share * 0.78f, more = std::max(share * 0.6f, wide(gifts) + 8);
        add("cancel", 0, {in.x, foot, share * 0.5f, 34}, "Cancel");
        add("gifts", 0, {in.x + in.w - send - 12 - more, foot, more, 34}, gifts);
        add("send", 0, {in.x + in.w - send, foot, send, 34}, "Send Letter!");
        if (open_ != 0) {
            // the dropdown's list, under its buton
            const Rect from = out[std::size_t(open_ == 1 ? 1 : 3)].rect;
            const int count = open_ == 1 ? int(people_.size()) - 1 : 7;  // not yourself
            const float w = std::max(from.w, 220.0f);
            for (int i = 0; i < count; ++i)
                add("pick", i, {from.x, from.y + from.h + 4 + float(i) * 34, w, 34},
                    open_ == 1 ? people_[std::size_t(i) + 1].name : std::string(kClosings[i]));
        }
    } else if (page_ == Page::Gifts) {
        // item_select.tscn: the middle 60%, ten 90 px items accross
        const Rect box = gifts_of(width, height);
        const std::vector<int> choices = giftable(player, game);
        const int rows = gift_rows(width, height);
        for (int at = 0; at < 10 * rows && scroll_ * 10 + at < int(choices.size()); ++at) {
            const int i = choices[std::size_t(scroll_ * 10 + at)];
            add("item", i, {box.x + 24 + float(at % 10) * 114 * (box.w - 48) / 1116,
                            box.y + 76 + float(at / 10) * 114, 90, 90}, "");
        }
        const float y = box.y + 0.937f * box.h - 30, h = 0.028f * box.h + 34;
        add("nothing", 0, {box.x + box.w / 2 - 144, y, 128, h}, "CANCEL");
        add("done", 0, {box.x + box.w / 2 + 16, y, 128, h}, "CONFIRM");
    } else {
        // three buttons along the foot, a long space after the first
        const float y = paper.y + 0.9f * paper.h, h = 0.1f * paper.h - 16;
        const float share = (paper.w - 32 - 3 * 16) / 5.34f;
        add("close", 0, {paper.x + 16, y, share, h}, "CLOSE");
        add("deny", 0, {paper.x + paper.w - 16 - 2 * share - 16, y, share, h}, "DENY");
        add("accept", 0, {paper.x + paper.w - 16 - share, y, share, h}, "ACCEPT");
    }
    return out;
}

bool Letters::center(const std::string& kind, const Variant& player, const GameData& game, float width, float height,
                     float& x, float& y, int nth) const {
    for (const Button& b : buttons(player, game, width, height))
        if (b.kind == kind && nth-- == 0) {
            x = b.rect.x + b.rect.w / 2, y = b.rect.y + b.rect.h / 2;
            return true;
        }
    return false;
}

bool Letters::on_create(float x, float y, const Variant& player, const GameData& game, float width,
                        float height) const {
    for (const Button& b : buttons(player, game, width, height))
        if (b.kind == "create") return b.rect.contains(x, y);
    return false;
}

Letters::Result Letters::event(const SDL_Event& event, float x, float y, Variant& player, const GameData& game,
                               float width, float height) {
    Result result;
    std::string& field = field_ == 0 ? subject_ : body_;
    if (page_ == Page::Write && event.type == SDL_EVENT_TEXT_INPUT) {
        const std::size_t most = field_ == 0 ? 32 : 500;
        field = cut(field + event.text.text, most);
        result.used = true;
        return result;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && writing()) {
        result.used = true;
        if (event.key.key == SDLK_ESCAPE) {
            if (open_ != 0) open_ = 0;
            else page_ = page_ == Page::Gifts ? Page::Write : Page::List;
        }
        if (page_ != Page::Write) return result;
        if (event.key.key == SDLK_BACKSPACE && !field.empty()) field = cut(field, field.size() - 1);
        if (event.key.key == SDLK_TAB) field_ ^= 1;
        if (event.key.key == SDLK_RETURN) {
            if (field_ == 0) field_ = 1;
            else field = cut(field + "\n", 500);
        }
        return result;
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL && page_ != Page::Write && page_ != Page::Read) {
        const Variant* mail = player.find("inbound_mail");
        const int count = page_ == Page::List ? (mail ? int(mail->items().size()) : 0)
                                              : int(giftable(player, game).size());
        const int most = page_ == Page::List ? std::max(count - rows_shown(width, height), 0)
                                             : std::max((count + 9) / 10 - gift_rows(width, height), 0);
        scroll_ = std::clamp(scroll_ - (event.wheel.y > 0 ? 1 : -1), 0, most);
        result.used = true;
        return result;
    }
    if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN || event.button.button != SDL_BUTTON_LEFT) {
        result.used = writing() && event.type != SDL_EVENT_MOUSE_MOTION;
        return result;
    }
    result.used = writing();  // a paper takes every click
    const std::vector<Button> all = buttons(player, game, width, height);
    if (open_ != 0) {
        // an open list takes the next click, on it or off it
        for (const Button& b : all)
            if (b.kind == "pick" && b.rect.contains(x, y)) (open_ == 1 ? to_ : closing_) = b.index;
        open_ = 0;
        result.used = true;
        return result;
    }
    for (const Button& b : all) {
        if (!b.rect.contains(x, y)) continue;
        result.used = true;
        const Variant* mail = player.find("inbound_mail");
        const Variant* letter = mail && b.index < int(mail->items().size()) ? &mail->items()[std::size_t(b.index)]
                                                                            : nullptr;
        if (b.kind == "create") {
            page_ = Page::Write, subject_.clear(), body_.clear(), gifts_.clear();
            to_ = closing_ = field_ = scroll_ = open_ = 0;
        } else if (b.kind == "view" && letter) {
            reading_ = number_of(letter->find("letter_id")), page_ = Page::Read, doomed_ = -1;
        } else if (b.kind == "delete" && letter) {
            const std::int64_t id = number_of(letter->find("letter_id"));
            if (doomed_ != id) {
                doomed_ = id;
            } else {
                reading_ = id;
                drop_letter(player, id);
                result.changed = true, doomed_ = -1;
            }
        } else if (b.kind == "subject") {
            field_ = 0;
        } else if (b.kind == "body") {
            field_ = 1;
        } else if (b.kind == "to") {
            open_ = people_.size() < 2 ? 0 : 1;
        } else if (b.kind == "closing") {
            open_ = 2;
        } else if (b.kind == "cancel" || b.kind == "close") {
            page_ = Page::List, scroll_ = 0;
        } else if (b.kind == "gifts") {
            page_ = Page::Gifts, scroll_ = 0;
            gifts_.clear();  // each look starts with nothing picked
        } else if (b.kind == "done") {
            if (!gifts_.empty()) page_ = Page::Write;  // disabled under one
        } else if (b.kind == "nothing") {
            gifts_.clear(), page_ = Page::Write;
        } else if (b.kind == "item") {
            const Variant* inventory = player.find("inventory");
            const std::int64_t ref = number_of(inventory->items()[std::size_t(b.index)].find("ref"));
            if (!gifts_.erase(ref) && gifts_.size() < 20) gifts_.insert(ref);
        } else if (b.kind == "send" && people_.size() < 2) {
            result.notice = "there's nobody to send it to!";
        } else if (b.kind == "send") {
            // _send_letter: the gifts leave the bag with it
            const Recipient& to = people_[std::size_t(std::min(to_, int(people_.size()) - 2)) + 1];
            Variant items = Variant::array();
            if (Variant* inventory = player.find("inventory")) {
                auto& list = inventory->items();
                for (const Variant& item : list)
                    if (gifts_.count(number_of(item.find("ref")))) items.items().push_back(item);
                std::erase_if(list, [&](const Variant& i) { return gifts_.count(number_of(i.find("ref"))) > 0; });
            }
            result.to = to.id;
            result.post = Variant::dictionary({{"header", subject_.empty() ? std::string("Letter") : subject_},
                                               {"closing", std::string(kClosings[closing_])},
                                               {"body", body_},
                                               {"items", std::move(items)}});
            result.changed = true, result.notice = "letter sent!";
            gifts_.clear(), page_ = Page::List, scroll_ = 0;
        } else if (b.kind == "accept" || b.kind == "deny") {
            if (const Variant* open = find_letter(player, reading_)) {
                const std::uint64_t sender = std::uint64_t(number_of(open->find("sender")));
                if (b.kind == "accept") {
                    const Variant* gifts = open->find("items");
                    Variant* inventory = player.find("inventory");
                    if (gifts && inventory) {
                        std::set<std::int64_t> taken;
                        for (const Variant& item : inventory->items()) taken.insert(number_of(item.find("ref")));
                        for (Variant item : gifts->items()) {
                            std::int64_t ref = number_of(item.find("ref"));
                            while (taken.count(ref) || ref == 0) ref = std::int64_t(random_());
                            taken.insert(ref);
                            item.set("ref", Variant(ref));
                            inventory->items().push_back(std::move(item));
                        }
                    }
                }
                result.to = sender;
                result.post = Variant::dictionary({{"answer", std::string(b.kind)}});
                result.notice = b.kind == "accept" ? "letter accepted!" : "";
                drop_letter(player, reading_);
                result.changed = true;
            }
            page_ = Page::List;
        }
        break;
    }
    return result;
}

Letters::Result Letters::receive(const Variant& post, std::uint64_t from, const std::string& from_name,
                                 Variant& player, const GameData& game, bool closed) {
    Result result;
    if (const Variant* answer = post.find("answer")) {
        result.notice = text_of(answer) == "accept" ? "your letter was accepted!" : "your letter was denied!";
        return result;
    }
    if (closed) {
        result.notice = "incoming letter automatically denied!";
        result.to = from, result.post = Variant::dictionary({{"answer", std::string("deny")}});
        return result;
    }
    if (!player.find("inbound_mail")) player.set("inbound_mail", Variant::array());
    Variant* mail = player.find("inbound_mail");
    if (mail->items().size() > 49) {
        result.notice = "got a letter, but couldn't fit letter in mailbox!";
        return result;
    }
    // _validate_item_safety: only things this game knows, and only as they are
    Variant items = Variant::array();
    if (const Variant* sent = post.find("items"); sent && sent->is_array())
        for (const Variant& item : sent->items()) {
            const std::string id = text_of(item.find("id"));
            if (!game.items.count(id) || items.items().size() >= 20) continue;
            const Variant* size = item.find("size");
            Variant kept = Variant::dictionary(
                {{"id", id},
                 {"size", std::clamp(size ? size->as_real(1) : 1.0, 0.0, 1e6)},
                 {"ref", number_of(item.find("ref"))},
                 {"quality", std::clamp<std::int64_t>(number_of(item.find("quality")), 0, 5)}});
            if (const Variant* count = item.find("count"))
                kept.set("count", Variant(std::clamp<std::int64_t>(count->as_int(), 1, 999)));
            items.items().push_back(std::move(kept));
        }
    std::string closing = text_of(post.find("closing"));
    if (std::find(std::begin(kClosings), std::end(kClosings), closing) == std::end(kClosings)) closing = kClosings[0];
    mail->items().push_back(Variant::dictionary({{"letter_id", std::int64_t(random_())},
                                                 {"header", encode(cut(text_of(post.find("header")), 32))},
                                                 {"closing", closing},
                                                 {"body", encode(cut(text_of(post.find("body")), 500))},
                                                 {"items", std::move(items)},
                                                 {"from", from_name},
                                                 {"sender", std::int64_t(from)}}));
    result.changed = true, result.notice = "letter recieved!";
    return result;
}

void Letters::draw(std::vector<Quad>& out, const Variant& player, const GameData& game, float mouse_x, float mouse_y,
                   float width, float height) {
    if (!font_) return;
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto image = [&](const std::string& path, Rect r) { out.push_back(box_quad(texture(path), r, scale_)); };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), c);
    };
    auto middle = [&](Rect r) { return r.y + (r.h - font_->height()) / 2; };
    const bool held = pointer_down();
    const float line = font_->height() + 3;  // a label's lines
    const Rect paper = paper_of(width, height);
    const Variant* reading = page_ == Page::Read ? find_letter(player, reading_) : nullptr;
    if (page_ == Page::Read && !reading) page_ = Page::List;

    // main.tres' Button: green, olive and a touch larger under the pointer
    auto button = [&](Rect r, const std::string& label, bool disabled = false) {
        const bool over = !disabled && open_ == 0 && r.contains(mouse_x, mouse_y), lit = over && !held;
        box(r.grown(lit ? 3 : 2, lit ? 1 : 0), disabled ? kPaperInk : lit ? kPaperHover : kPaperGreen, 12);
        if (!label.empty())
            write(label, r.x + (r.w - font_->width(label)) / 2, middle(r),
                  disabled || (over && held) ? kPaperTan : kPaperCream);
    };
    auto dropdown = [&](Rect r, const std::string& label) {
        button(r, "");
        write(label, r.x, middle(r), kPaperCream);
        // the arrow: two small triangles, row by row
        const float ax = r.x + r.w - 8, ay = r.y + r.h / 2;
        for (int i = 0; i < 4; ++i) {
            const float half = 0.5f + float(i) * 1.4f;
            box({ax - half, ay - 6 + float(i), half * 2, 1}, kPaperCream, 0);
            box({ax - half, ay + 5 - float(i), half * 2, 1}, kPaperCream, 0);
        }
    };

    if (page_ == Page::List) {
        const Rect t = inbox_of(width, height);
        const Variant* mail = player.find("inbound_mail");
        const int count = mail ? int(mail->items().size()) : 0;
        write("INBOX (" + std::to_string(count) + "/50)", t.x + 0.0028f * t.w + 0.8f,
              t.y + 0.18f * t.h + 0.45f - font_->height(), kPaperGreen);
        box({t.x, t.y + 0.18f * t.h, t.w, 0.82f * t.h}, kPaperTan, 32);
        const Rect list = list_of(width, height);
        const int shown = rows_shown(width, height);
        for (int i = scroll_; i < std::min(count, scroll_ + shown); ++i) {
            const Variant& letter = mail->items()[std::size_t(i)];
            const Rect row{list.x, list.y + float(i - scroll_) * 55, list.w, 48};
            box(row, kPaperCream, 24);
            std::string title = decode(text_of(letter.find("header"))) + " from " + text_of(letter.find("from"));
            if (const Variant* items = letter.find("items"); items && !items->items().empty())
                title += " (" + std::to_string(items->items().size()) +
                         (items->items().size() == 1 ? " gift)" : " gifts)");
            while (!title.empty() && font_->width(title) > 0.69f * row.w) title.pop_back();  // clip_text
            write(title, row.x + 0.01f * row.w, middle(row), kPaperGreen);
        }
        if (count > shown) {  // VScrollBar
            const Rect bar{list.x + list.w + 2, list.y, 8, list.h};
            const float grab = bar.h * float(shown) / float(count);
            box(bar, kPaperInk, 4);
            box({bar.x, bar.y + (bar.h - grab) * float(scroll_) / float(count - shown), bar.w, grab}, kPaperGreen, 4);
        }
    } else if (page_ == Page::Gifts) {
        box({0, 0, width, height}, {0.0627451f, 0.109804f, 0.192157f, 0.431373f}, 0);
        const Rect g = gifts_of(width, height);
        box(g, kPaperCream, 32);
        const std::string head = "SELECT ITEMS (" + std::to_string(gifts_.size()) + "/20)";
        write(head, g.x + (g.w - font_->width(head)) / 2, g.y + 17, kPaperGreen);
        box({g.x + 12, g.y + 64, g.w - 24, g.h - 148}, kPaperTan, 32);
    } else {
        box({0, 0, width, height}, {0, 0, 0, 0.784314f}, 0);
        image("Assets/Textures/UI/letterbgh.png", {0, 0, width, height});
        box(paper, kPaperCream, 32);
    }

    const std::string me = people_.empty() ? std::string() : people_.front().name;
    const std::string to = people_.size() < 2 ? std::string() : people_[std::size_t(to_) % (people_.size() - 1) + 1].name;
    const bool blink = (SDL_GetTicks() / 650) % 2 == 0;
    if (page_ == Page::Write) {
        const Rect in = paper.inset(12);
        // label, bottom aligned in its 64
        write("Dear " + to + ", ", in.x, in.y + 76 + 64 - font_->height(), kPaperGreen);
        write(me, in.x + in.w - font_->width(me), in.y + in.h - 34 - 4 - 64 + (64 - font_->height()) / 2, kPaperGreen);
    }

    for (const Button& b : buttons(player, game, width, height)) {
        if (b.kind == "subject") {
            box(b.rect, kPaperField, 16);
            if (subject_.empty())  // the placeholder stays untill smth is typed
                write(" Letter Subject Here", b.rect.x, middle(b.rect), {kPaperText.r, kPaperText.g, kPaperText.b, 0.6f});
            write(subject_ + (field_ == 0 && blink ? "|" : ""), b.rect.x, middle(b.rect), kPaperText);
        } else if (b.kind == "body") {
            box(b.rect, kPaperTan, 32);
            const Rect text = b.rect.inset(12);
            float y = text.y;
            for (const std::string& row : wrap(*font_, body_ + (field_ == 1 && blink ? "|" : ""), text.w)) {
                if (y + font_->height() > text.y + text.h) break;
                write(row, text.x, y, kPaperText);
                y += line;
            }
        } else if (b.kind == "to" || b.kind == "closing") {
            dropdown(b.rect, b.kind == "to" ? to : std::string(kClosings[closing_]));
        } else if (b.kind == "item") {
            const Variant& entry = player.find("inventory")->items()[std::size_t(b.index)];
            const bool chosen = gifts_.count(number_of(entry.find("ref"))) > 0;
            const bool over = b.rect.contains(mouse_x, mouse_y);
            if (chosen) box(b.rect.grown(4, 4), kPaperGreen, 40);
            box(b.rect, over ? kPaperTan : kPaperCream, 32);
            box(b.rect.inset(3), kPaperCream, 29);
            const auto item = game.items.find(text_of(entry.find("id")));
            if (item != game.items.end() && !item->second.icon.empty()) {
                image(item->second.icon, b.rect.inset(9));
                if (over) write(item->second.name, b.rect.x, b.rect.y + b.rect.h + 2, kPaperGreen);
            }
        } else if (b.kind == "create") {
            const bool over = b.rect.contains(mouse_x, mouse_y), lit = over && !held;
            box(b.rect.grown(lit ? 3 : 2, lit ? 1 : 0), lit ? kPaperHover : kPaperGreen, 12);
            // expand_icon, aligned left
            image("Assets/Textures/UI/mailbox.png", {b.rect.x, b.rect.y, b.rect.h, b.rect.h});
            write(b.text, b.rect.x + b.rect.h + 2, middle(b.rect), over && held ? kPaperTan : kPaperCream);
        } else if (b.kind != "pick") {
            button(b.rect, b.text, b.kind == "done" && gifts_.empty());
        }
    }
    if (page_ == Page::Write && open_ != 0) {
        const std::vector<Button> all = buttons(player, game, width, height);
        Rect over_all{0, 0, 0, 0};
        for (const Button& b : all)
            if (b.kind == "pick") {
                if (over_all.w == 0) over_all = b.rect;
                over_all.h = b.rect.y + b.rect.h - over_all.y;
            }
        box(over_all.grown(2, 4), kPaperGreen, 16);
        for (const Button& b : all) {
            if (b.kind != "pick") continue;
            if (b.rect.contains(mouse_x, mouse_y)) box(b.rect.grown(2, 0), kPaperHover, 16);
            write(b.text, b.rect.x + 4, middle(b.rect), kPaperCream);
        }
    } else if (page_ == Page::Read) {
        const float x = paper.x + 16;
        float y = paper.y + 16;
        for (const std::string& row : {decode(text_of(reading->find("header"))), std::string(), "Dear " + me + ", "})
            write(row, x, y, kPaperGreen), y += line;
        y = paper.y + 0.2f * paper.h + 16;
        for (const std::string& row : wrap(*font_, decode(text_of(reading->find("body"))), paper.w - 32)) {
            if (y + font_->height() > paper.y + 0.611f * paper.h - 16) break;
            write(row, x, y, kPaperTan);
            y += font_->height() + 1;
        }
        const std::string sign = text_of(reading->find("closing")) + text_of(reading->find("from"));
        write(sign, paper.x + paper.w - 16 - font_->width(sign), paper.y + 0.55f * paper.h + 16, kPaperGreen);
        if (const Variant* items = reading->find("items"); items && !items->items().empty()) {
            // letter_view.gd's own counting: seven names, then "and size - 6 more"
            std::string names;
            const int count = int(items->items().size());
            int index = 0, leftover = 0;
            for (const Variant& entry : items->items()) {
                const auto item = game.items.find(text_of(entry.find("id")));
                if (item != game.items.end()) names += item->second.name;
                if (count > index + 1) names += ", ";
                if (++index > 6) {
                    leftover = count - 6;
                    break;
                }
            }
            if (leftover > 0) names += "and " + std::to_string(leftover) + " more...";
            float row_y = paper.y + 0.646f * paper.h + 16;
            write("Gifts Included: ", x, row_y, kPaperGreen);
            row_y += line;
            for (const std::string& row : wrap(*font_, names, paper.w - 32)) {
                if (row_y + font_->height() > paper.y + 0.9f * paper.h) break;
                write(row, x, row_y, kPaperGreen);
                row_y += line;
            }
        }
    }
}

}  // namespace chicago
