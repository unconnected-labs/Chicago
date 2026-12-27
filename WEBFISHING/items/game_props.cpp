// placed props and the props menu
#include "game/game_internal.hpp"

namespace chicago {

std::vector<const Game::Placed*> Game::props_here() const {
    std::vector<const Placed*> out;
    for (const Placed& p : props_)
        if (p.zone == zone_) out.push_back(&p);
    for (const auto& [who, list] : their_props_) {
        if (blocked_ids_.count(who)) continue;
        for (const Placed& p : list)
            if (p.zone == zone_) out.push_back(&p);
    }
    return out;
}

void Game::heard_props(std::uint64_t who, const Variant& list) {
    std::vector<Placed>& theirs = their_props_[who];
    std::vector<Placed> now;
    for (const Variant& one : list.items()) {
        const auto& v = one.items();
        if (now.size() >= 16 || v.size() != 4 || v[1].type() != Variant::kVector3) continue;
        Placed p{};
        p.code = v[0].as_string().substr(0, 48), p.zone = v[3].as_string().substr(0, 32);
        p.at = {v[1].x(), v[1].y(), v[1].z()}, p.yaw = float(v[2].as_real());
        if (!std::isfinite(p.at.x + p.at.y + p.at.z + p.yaw)) continue;
        if (p.code.rfind("lantern", 0) == 0) continue;  // those come with their oil, in the state
        if (std::none_of(saves_.game().items.begin(), saves_.game().items.end(),
                         [&](const auto& item) { return item.second.prop_code == p.code; }))
            continue;
        const auto had = std::find_if(theirs.begin(), theirs.end(), [&](const Placed& o) {
            return o.code == p.code && o.zone == p.zone && length(o.at - p.at) < 0.05f;
        });
        if (had != theirs.end()) p.age = had->age, theirs.erase(had);
        now.push_back(p);
    }
    for (const Placed& gone : theirs) leave_prop(gone);
    theirs = std::move(now);
}

void Game::stand_props() {
    // the others hear of ours, wherever they stand
    if (session_.connected() && !session_.offline()) {
        std::string mine = "-";
        for (const Placed& p : props_)
            mine += p.zone + ' ' + p.code + std::to_string(p.at.x) + std::to_string(p.at.z);
        if (mine != sent_props_) {
            sent_props_ = mine;
            Variant list = Variant::array();
            for (const Placed& p : props_) {
                Variant one = Variant::array();
                one.items() = {Variant(p.code), Variant::vector3(p.at.x, p.at.y, p.at.z), Variant(double(p.yaw)),
                               Variant(p.zone)};
                list.items().push_back(one);
            }
            tell_wallet();  // so it knows we have them
            session_.send_props(list);
        }
    } else {
        sent_props_.clear();
    }
    const std::vector<const Placed*> here = props_here();
    std::string now = zone_;
    for (const Placed* p : here) now += ' ' + p->code + std::to_string(p->at.x) + std::to_string(p->at.z);
    if (now == standing_) return;
    standing_ = now;
    if (prop_shapes_.empty()) {
        for (const char* file : {".chicago_export/zones/props.txt", "engine/assets/mods/skate_shapes.txt"}) {
            std::ifstream in(game_ + file);
            for (std::string line; std::getline(in, line);)
                if (const auto space = line.find(' '); space != std::string::npos)
                    prop_shapes_.emplace(line.substr(0, space), line.substr(space + 1));
        }
    }
    level_.clear_added();
    for (const Placed* p : here) {
        const auto [first, last] = prop_shapes_.equal_range(p->code);
        for (auto it = first; it != last; ++it) level_.add_shape(it->second, p->at, p->yaw);
    }
}

void Game::place_prop(std::int64_t ref) {
    const auto placed = std::find_if(props_.begin(), props_.end(), [&](const Placed& p) { return p.ref == ref; });
    if (placed != props_.end()) {
        buddy_cleared(*placed);
        leave_prop(*placed);
        props_.erase(placed);
        notify("clearing prop");
        return;
    }
    const Variant* inventory = saves_.player().find("inventory");
    if (!inventory) return;
    for (const Variant& entry : inventory->items()) {
        const Variant *own = entry.find("ref"), *id = entry.find("id");
        if (!own || !id || own->as_int() != ref) continue;
        const auto item = saves_.game().items.find(id->as_string());
        if (item == saves_.game().items.end() || item->second.prop_code.empty()) return;
        if (!body_.on_floor || state_ != State::Walking) return notify("invalid prop placement");
        if (props_.size() > 4) return notify("prop limit reached");
        const Vec3 ahead{-std::sin(yaw_), 0, -std::cos(yaw_)};
        // prop_ray: there has to be ground two ahead, within 1.25 below
        const Vec3 spot = body_.position + ahead * 2.0f;
        if (float ground = 0; !level_.floor_below(spot.x, spot.z, spot.y, ground) || spot.y - ground > 1.25f)
            return notify("invalid prop placement");
        // prop_detect: nothing solid may stand in the box two ahead
        if (level_.blocked(spot, {0.8f, 0.5f, 0.8f})) return notify("invalid prop placement");
        // the body's origin is 1 above the ground under it
        props_.push_back({ref, item->second.prop_code, zone_, body_.position + ahead * 2.0f - Vec3{0, 1, 0},
                          yaw_ + 3.14159265f});
        // prop_portable_bait.tscn: decay_timer, counted in physics ticks
        if (item->second.prop_code == "portable_bait") {
            props_.back().decay = 900;
            clods(props_.back().at);
            sound(sfxRustle, -10);
        }
        return;
    }
}

// playerhud.tscn main/prop_menu: a panel over the lower middle that slides up
Rect Game::prop_panel() const { return {width_ * 0.3f, height_ * 0.6f + prop_y_, width_ * 0.4f, height_ * 0.4f}; }

// how many rows of seven the props menu has beyond the two that show
int Game::prop_rows_over() const {
    int count = 0;
    if (const Variant* inventory = saves_.player().find("inventory"))
        for (const Variant& entry : inventory->items()) {
            const Variant* id = entry.find("id");
            const auto item = id ? saves_.game().items.find(id->as_string()) : saves_.game().items.end();
            count += item != saves_.game().items.end() && item->second.category == "furniture";
        }
    return std::max((count + 6) / 7 - 2, 0);
}

std::vector<Game::PropButton> Game::prop_buttons() const {
    std::vector<PropButton> out;
    const Rect panel = prop_panel();
    // a finger needs more: up and out of the panel's corner
    const Rect close = touch_ ? Rect{panel.x + panel.w - 68, panel.y - 24, 80, 74}
                              : Rect{panel.x + panel.w - 60, panel.y + 12, 36, 34};
    out.push_back({-1, "", "CLEAR ALL", {close.x - 150, panel.y + 12, 140, 34}});
    out.push_back({-2, "", "X", close});
    const Variant* inventory = saves_.player().find("inventory");
    int at = -prop_scroll_ * 7;
    if (inventory)
        for (const Variant& entry : inventory->items()) {
            const Variant *ref = entry.find("ref"), *id = entry.find("id");
            const auto item = id ? saves_.game().items.find(id->as_string()) : saves_.game().items.end();
            if (!ref || item == saves_.game().items.end() || item->second.category != "furniture") continue;
            if (at >= 0 && at < 14)
                out.push_back({ref->as_int(), item->second.icon, item->second.name,
                               {panel.x + 24 + float(at % 7) * 104, panel.y + 76 + float(at / 7) * 104, 84, 84},
                               item->second.description});
            ++at;
        }
    return out;
}

void Game::leave_prop(const Placed& prop) {
    leaving_.push_back(prop);
    leaving_.back().age = 0;
    if (prop.code == "portable_bait" && prop.zone == zone_) {
        clods(prop.at);
        sound(sfxRustle, -10);
    }
}

void Game::draw_props(std::vector<Quad>& out) {
    if (freecam_) {
        // playerhud freecamwarning, breathing
        const float alpha = 0.6f + std::sin(float(SDL_GetTicks()) * 0.004f) * 0.4f;
        Color ink = kCream;
        ink.a = alpha;
        float y = 20;
        for (const char* line : {"FREECAM MODE", touch_ ? "THE CAMERA BUTTON TO EXIT" : "WASD TO MOVE, N TO EXIT"}) {
            font_->draw(out, line, std::round((width_ - font_->width(line)) / 2 * scale_), std::round(y * scale_), ink);
            y += font_->height();
        }
    }
    if (prop_y_ > 590) return;
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto write = [&](const std::string& text, float x, float y, Color c) {
        font_->draw(out, text, std::round(x * scale_), std::round(y * scale_), c);
    };
    const Rect panel = prop_panel();
    box(panel, kCream, 24);
    box({panel.x + 8, panel.y + 56, panel.w - 16, panel.h - 64}, rgb(0.835294f, 0.666667f, 0.45098f), 18);
    write("PROPS", panel.x + 24, panel.y + 12 + (34 - font_->height()) / 2, kBrown);
    const float mx = mouse_x_ / scale_, my = mouse_y_ / scale_;
    // main.tres VScrollBar, dragged while the button is held on it
    if (const int over = prop_rows_over(); over > 0) {
        const Rect bar{panel.x + panel.w - 20, panel.y + 76, 12, 188};
        const float grab = std::max(bar.h * 2 / float(over + 2), 24.0f);
        const bool near = bar.grown(8, 0).contains(mx, my);
        if (near && pointer_down())
            prop_scroll_ = std::clamp(int((my - bar.y) / bar.h * float(over + 1)), 0, over);
        box(bar, rgb(0.0627f, 0.11f, 0.19f), 4);
        box({bar.x, bar.y + (bar.h - grab) * float(prop_scroll_) / float(over), bar.w, grab},
            near ? rgb(0.415686f, 0.541176f, 0.415686f) : rgb(0.352941f, 0.458824f, 0.352941f), 4);
    }
    const PropButton* tip = nullptr;
    const std::vector<PropButton> buttons = prop_buttons();
    for (const PropButton& b : buttons) {
        if (touch_ && b.ref == -2) {
            close_button(out, b.rect, scale_, false);
            continue;
        }
        const bool over = b.rect.contains(mx, my);
        if (b.ref < 0) {
            box(b.rect, over ? rgb(0.415686f, 0.541176f, 0.415686f) : rgb(0.352941f, 0.458824f, 0.352941f), 12);
            write(b.name, b.rect.x + (b.rect.w - font_->width(b.name)) / 2,
                  b.rect.y + (b.rect.h - font_->height()) / 2, kCream);
            continue;
        }
        const Color green = rgb(0.352941f, 0.458824f, 0.352941f);
        box(b.rect.grown(2, 2), over ? green : kCream, 32);
        box(b.rect.inset(2), kCream, 28);
        auto found = icons_.find(b.icon);
        if (found == icons_.end()) found = icons_.emplace(b.icon, renderer_.load_png(game_ + b.icon)).first;
        out.push_back(box_quad(found->second, b.rect.inset(8), scale_));
        if (std::any_of(props_.begin(), props_.end(), [&](const Placed& p) { return p.ref == b.ref; })) {
            const Rect mark{b.rect.x - 12, b.rect.y - 12, 40, 40};
            box(mark, green, 12);
            const std::string path = "Assets/Textures/UI/FishingMinigame/check.png";
            auto art = icons_.find(path);
            if (art == icons_.end()) art = icons_.emplace(path, renderer_.load_png(game_ + path)).first;
            out.push_back(box_quad(art->second, mark.inset(4), scale_));
        }
        if (over) tip = &b;
    }
    if (tip) draw_tooltip(out, *font_, tip->name, tip->about, mx, my, width_, height_, scale_);
}

// the campfire crackles (unit_size 1.5, 40 away at most)
void Game::step_prop_noise() {
    float loudest = -80, side = 0;
    for (const Placed* one : props_here()) {
        const Placed& p = *one;
        const float far = std::max(length(p.at + Vec3{0, 0.47f, 0} - eye_), 0.1f);
        if (p.code == "campfire" && far < 40 && !doused(p.at))
            if (const float db = std::min(1.0f, 20 * std::log10(1.5f / far)) + 20 * std::log10(1 - far / 40); db > loudest)
                loudest = db, side = pan(p.at);
        if (p.code != "whoopie") continue;
        auto step_on = [&](std::uint64_t who, Vec3 at) {
            const Vec3 feet = at - Vec3{0, kFeet, 0};
            const bool on = std::hypot(feet.x - p.at.x, feet.z - p.at.z) < 0.33f && std::abs(feet.y - p.at.y) < 0.5f;
            const std::pair key{p.ref, who};
            if (!on) {
                sat_on_.erase(key);
            } else if (sat_on_.insert(key).second) {
                const float away = std::max(length(p.at - eye_), 0.1f);
                audio_.play(fart_sound_, std::min(-6.0f, 20 * std::log10(2.2f / away)), Audio::kSfx,
                            std::uniform_real_distribution<float>(1 / 1.2f, 1.2f)(random_), pan(p.at));
            }
        };
        step_on(0, body_.position);
        for (const auto& [id, r] : others_)
            if (r.placed && r.zone == zone_) step_on(id, r.position);
    }
    audio_.loop(campfire_sound_, loudest, loudest > -60, 1, Audio::kSfx, side);
}

// prop_campfire.tscn: three flames wobbling (their shader is a shear that swings)
void Game::draw_campfire(Vec3 at, float yaw) {
    struct Flame { float sx, sy, sz, y, z, swing, offset; };
    constexpr Flame kFlames[]{{0.537046f, 0.524884f, 0.537046f, 0.549479f, 0, 0.029f, 0},
                              {0.33701f, 0.366431f, 0.309018f, 0.549479f, -0.0102321f, 0.1f, 1500},
                              {0.148035f, 0.265106f, 0.135739f, 0.47196f, -0.0102321f, 0.311f, 3000}};
    const float time = float(frame_count_) * kStep;
    int i = 0;
    for (const Flame& f : kFlames) {
        const float s = std::sin((time + f.offset) * 5) * f.swing, c = std::cos((time + f.offset) * 5) * f.swing;
        const Xform node{{f.sx, 0, 0}, {0, f.sy, 0}, {0, 0, f.sz}, {0, f.y, f.z}};
        const Xform shear{{1, 0, s}, {0, 1, 0}, {s, c, 1}, {}};
        characters_->draw_prop(frame_, "flame" + std::to_string(i++), Xform::yaw(yaw, at) * node * shear);
    }
    // twelve puffs over ten seconds, bunched a little, rising faster and faster
    for (int k = 0; k < 12; ++k) {
        const float life = time / 10 + float(k) / 12 * 0.72f, t = life - std::floor(life), age = t * 10;
        std::minstd_rand own(static_cast<unsigned>(k * 131 + int(life) * 7919) + 1);
        auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(own); };
        own.discard(4);
        Vec3 from{roll(-0.3f, 0.3f), roll(-0.3f, 0.3f), roll(-0.3f, 0.3f)};
        const float grow = t < 0.437f ? t / 0.437f * 0.27f : t < 0.835f ? 0.27f + (t - 0.437f) / 0.398f * 0.73f
                                                                        : (1 - t) / 0.165f;
        const float size = 0.36f * roll(0.6f, 1) * grow;
        if (size > 0.005f) characters_->draw_puff(frame_, at + from + Vec3{0, 0.547f + 0.15f * age * age, 0}, size, false);
    }
}

}  // namespace chicago
