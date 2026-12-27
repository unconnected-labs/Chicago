// the hotbar, backpack actions, usable items, the tank, chalk and letters
#include "game/game_internal.hpp"

namespace chicago {

std::string Game::item_id(std::int64_t ref) const {
    if (const Variant* inventory = saves_.player().find("inventory"))
        for (const Variant& e : inventory->items())
            if (const Variant* own = e.find("ref"); own && own->as_int() == ref)
                if (const Variant* id = e.find("id")) return id->as_string();
    return {};
}

// _equip_item: busy while the paw goes back, and only then is the new item in it
void Game::take(std::int64_t ref) {
    if (state_ != State::Walking || equip_timer_ > 0 || drinking_ > 0 || ref == held_ref_) return;
    stop_skate(false);  // putting the board away is getting off it
    next_ref_ = ref;
    equip_timer_ = kEquipFrames;
    input_.emote.clear();
    sound(sfxEquip, 0);
    play("equip", false, kEquipFrames);
}

// _equip_hotbar: an unset slot does nothing, and neither does the one already in hand
void Game::hold_slot(int slot) {
    const Variant* ref = nullptr;
    if (const Variant* hotbar = saves_.player().find("hotbar"))
        for (const auto& [key, value] : hotbar->pairs())
            if (key.as_int() == slot) ref = &value;
    if (!ref) return;
    // on a phone the slot in hand, tapped again, puts it away
    const bool board = held_ref_ != 0 && board_of(item_id(held_ref_)) >= 0;
    take((touch_ || board) && ref->as_int() == held_ref_ ? 0 : ref->as_int());
}

void Game::open_backpack(Backpack::Tab tab) {
    if ((state_ != State::Walking && state_ != State::Waiting) || shop_->is_open()) return;
    bait_->close();
    backpack_->open(tab);
    sound(sfxBackpackOpen, -6);
    primary_ = secondary_ = false;
    keys_.clear();
}

void Game::close_backpack() {
    backpack_->close();
    sound(sfxBackpackClose, -6);
}

void Game::apply(const Backpack::Result& result) {
    if (result.changed) saves_.quick_save();
    if (result.dressed) dress_timer_ = 1;
    if (!result.menu.empty()) {
        using Action = PauseMenu::Action;
        close_backpack();
        if (result.menu == "spawn") pause_action(Action::Spawn);
        else if (result.menu == "settings") pause_action(Action::Settings);
        else if (result.menu == "save") pause_action(Action::Save), notify("game saved");
        else if (result.menu == "code") pause_action(Action::Invite);
        else if (result.menu == "quit") pause_action(Action::Quit);
    }
    if (!result.act.empty()) manage(result.act, result.who);
    if (!result.notice.empty()) notify(result.notice);
    if (result.sound == "zip") sound(sfxZip, -6);
    else if (result.sound == "equip") sound(sfxWear, 0);
    else if (!result.sound.empty()) sound(sfxMenuA, -4);
    if (result.equip >= 0) {
        sound(sfxBackpackClose, -6);
        take(result.equip);
    }
}

// where the mouse points on a canvas, painted while the button is held
void Game::paint() {
    const std::string id = item_id(held_ref_);
    const bool chalk = id.rfind("chalk_", 0) == 0;
    const bool pressed = primary_ && !stroke_down_;
    stroke_down_ = primary_;
    // _chalk_send: what is left of a stroke goes out as it ends
    auto flush = [&] {
        if (!drawn_.empty()) send_doodle(drawn_key_, drawn_), drawn_.clear();
        chalk_timer_ = 0;
    };
    if (!chalk) line_from_.reset();
    if (!primary_ || !chalk || paused_ || in_menu() || typing_) {
        brushed_ = false;  // the next stroke starts where it is put down
        flush();
        return;
    }
    if (line_mode_ && !pressed) return;
    const float f = height_ / 2 / std::tan(fov_ * kPi / 360);
    const float mx = wants_mouse_capture() ? width_ / 2 : mouse_x_ / scale_;
    const float my = wants_mouse_capture() ? height_ / 2 : mouse_y_ / scale_;
    const Vec3 way = right_ * ((mx - width_ / 2) / f) + up_ * ((height_ / 2 - my) / f) - back_;
    constexpr const char* kColors[]{"white", "black", "red", "blue", "yellow", "special", "green"};
    int color = -1;  // the eraser
    for (int i = 0; i < 7; ++i)
        if (id.substr(6) == kColors[i]) color = i;
    for (const Level::Canvas& canvas : level_.canvases) {
        if (way.y > -0.001f) break;
        const float reach = (canvas.at.y - eye_.y) / way.y;
        const float x = eye_.x + way.x * reach - canvas.at.x, z = eye_.z + way.z * reach - canvas.at.z;
        if (reach <= 0 || std::hypot(x, z) > canvas.radius) continue;
        const int size = held("move_sprint") ? 4 : held("move_sneak") ? 1 : 2;
        const std::string key = zone_ + "/" + std::to_string(canvas.id);
        if (drawn_key_ != key) flush(), drawn_key_ = key, brushed_ = false;
        float from_x = brushed_ ? brush_x_ : x * 10, from_z = brushed_ ? brush_z_ : z * 10;
        if (line_mode_) {
            // the first click marks the start
            from_x = x * 10, from_z = z * 10;
            const bool joined = line_from_ && line_from_->key == key;
            if (joined) from_x = line_from_->x, from_z = line_from_->z;
            if (joined && std::hypot(x * 10 - from_x, z * 10 - from_z) < float(size) * 1.5f) {
                line_from_.reset();
                notify("chalk: line ended");
                break;
            }
            line_from_ = LineFrom{key, x * 10, z * 10};
        }
        const float dx = x * 10 - from_x, dz = z * 10 - from_z;
        const int steps = 1 + int(std::hypot(dx, dz) / float(size));
        Doodle& doodle = doodles_[key];
        for (int s = 0; s < steps; ++s) {
            const float t = steps > 1 ? float(s) / float(steps - 1) : 1.0f;
            const int cx = int(std::floor(from_x + dx * t)), cz = int(std::floor(from_z + dz * t));
            for (int i = 0; i < size; ++i)
                for (int j = 0; j < size; ++j) {
                    const std::pair<int, int> cell{cx + i, cz + j};
                    if (!on_canvas(canvas.radius, cell.first, cell.second)) continue;
                    const auto found = doodle.find(cell);
                    if (color < 0 ? found == doodle.end() : found != doodle.end() && found->second == color) continue;
                    if (color < 0) doodle.erase(found);
                    else doodle[cell] = color;
                    drawn_.insert(drawn_.end(), {cell.first, cell.second, color});
                }
        }
        chalk_dirty_ = true;
        brush_x_ = x * 10, brush_z_ = z * 10, brushed_ = true;
        if (line_mode_ || (chalk_timer_ += kStep) > 0.2f) flush();
        return;
    }
    if (pressed) notify("mouse must be on a drawing zone!");
    brushed_ = false;
    flush();
}

void Game::send_doodle(const std::string& key, const std::vector<int>& cells) {
    // in pieces that fit a packet
    for (std::size_t from = 0; from < cells.size(); from += 600) {
        Variant list = Variant::array();
        for (std::size_t i = from; i < std::min(from + 600, cells.size()); ++i)
            list.items().emplace_back(std::int64_t(cells[i]));
        session_.send_chalk(Variant::dictionary({{"k", key}, {"c", std::move(list)}}));
    }
}

void Game::receive_doodle(const Variant& data) {
    const Variant *key = data.find("k"), *cells = data.find("c");
    if (!key || !cells || !cells->is_array() || key->as_string().size() > 64) return;
    if (!doodles_.count(key->as_string()) && doodles_.size() >= 32) return;
    Doodle& doodle = doodles_[key->as_string()];
    const auto& list = cells->items();
    for (std::size_t i = 0; i + 2 < list.size(); i += 3) {
        const std::pair<int, int> cell{int(std::clamp<std::int64_t>(list[i].as_int(), -100, 99)),
                                       int(std::clamp<std::int64_t>(list[i + 1].as_int(), -100, 99))};
        const auto color = list[i + 2].as_int();
        if (color < 0 || color > 6) doodle.erase(cell);
        else doodle[cell] = int(color);
    }
    chalk_dirty_ = true;
}

void Game::load_chalk() {
    doodles_.clear(), drawn_.clear();
    chalk_dirty_ = false, chalk_wait_ = 0;
    // settled here: by the time it is left the line may have dropped
    chalk_mine_ = !predicting();
    if (!chalk_mine_) return;  // someone else's world: they send what is on it
    if (const Variant* saved = saves_.player().find("chicago_chalk")) doodles_ = unpack_doodles(*saved);
}

void Game::keep_chalk() {
    if (!chalk_dirty_ || !chalk_mine_) return;
    chalk_dirty_ = false;
    saves_.player().set("chicago_chalk", pack_doodles(doodles_));
    saves_.quick_save();
}

void Game::draw_doodles() {
    // chalk_texturemap.png, and rainbow_texture.tres for the special one
    const int hue = int(std::fmod(session_.world_seconds() * 2, 36.0));
    auto channel = [hue](int shift) {  // full strength, hue * 10 degrees
        const int at = (hue + shift) % 36;
        const int sixths = at < 6 ? 6 : at < 12 ? 12 - at : at < 24 ? 0 : at < 30 ? at - 24 : 6;
        return std::uint32_t((sixths * 255 + 3) / 6);
    };
    const std::uint32_t rainbow = channel(0) << 16 | channel(24) << 8 | channel(12);
    constexpr std::uint32_t kInk[]{0xffeed5, 0x050b15, 0xac0029, 0x008583, 0xe69d00, 0x000000, 0x7da224};
    if (options_.choice[kChalk] != 0) return;
    for (const Level::Canvas& canvas : level_.canvases) {
        const auto found = doodles_.find(zone_ + "/" + std::to_string(canvas.id));
        if (found == doodles_.end() || found->second.empty()) continue;
        std::map<int, std::uint32_t> materials;
        // the map is in x then z order: a column's run of one colour is a quad
        for (auto it = found->second.begin(); it != found->second.end();) {
            const auto [x, z] = it->first;
            const int color = it->second;
            int length = 0;
            while (it != found->second.end() && it->first == std::pair{x, z + length} && it->second == color)
                ++length, ++it;
            auto material = materials.find(color);
            if (material == materials.end()) {
                const std::uint32_t rgb = color == 5 ? rainbow : kInk[color];
                Material m{};
                m.kind = std::uint32_t(Kind::Plain);
                auto linear = [](std::uint32_t c) { return std::pow(float(c & 255) / 255.0f, 2.2f); };
                m.albedo[0] = linear(rgb >> 16), m.albedo[1] = linear(rgb >> 8), m.albedo[2] = linear(rgb);
                m.albedo[3] = 1;
                m.tex[0] = -1;
                m.flags = 1;  // unshaded
                material = materials.emplace(color, std::uint32_t(frame_.materials.size())).first;
                frame_.materials.push_back(m);
            }
            const std::uint32_t base = std::uint32_t(frame_.vertices.size());
            const float x0 = canvas.at.x + float(x) * 0.1f, z0 = canvas.at.z + float(z) * 0.1f;
            const float y = canvas.at.y + 0.035f, x1 = x0 + 0.1f, z1 = z0 + float(length) * 0.1f;
            for (const auto& [px, pz] : {std::pair{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}})
                frame_.vertices.push_back({{px, y, pz}, {0, 1, 0}, {0, 0}, 0xffffffffu});
            frame_.draws.push_back({std::uint32_t(frame_.indices.size()), 6, material->second, false});
            for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) frame_.indices.push_back(base + k);
        }
    }
}

std::vector<Letters::Recipient> Game::recipients() const {
    std::vector<Letters::Recipient> people{{session_.id(), name_}};
    for (const auto& [id, other] : others_) people.push_back({id, other.name});
    return people;
}

void Game::deliver(const Letters::Result& result) {
    if (!result.notice.empty()) notify(result.notice);
    if (result.changed) saves_.quick_save();
    if (result.post.type() == Variant::kNil) return;
    quests("letter");
    // a letter to oneself needs no post
    if (result.to == session_.id())
        deliver(letters_->receive(result.post, session_.id(), name_, saves_.player(), saves_.game(),
                                  options_.choice[kMailClose] != 0));
    else
        session_.send_mail(result.to, result.post);
}

namespace {

bool unlocked(const Variant& player, const std::string& id) {
    const Variant* list = player.find("cosmetics_unlocked");
    return list && list->contains(id);
}

}  // namespace

// a cosmetic not yet owned from those a chest can hold, or 100 dollars
void Game::open_chest() {
    if (!remote()) return got_chest(held_ref_, std::uint32_t(random_()));
    chest_asked_ = held_ref_;
    tell_wallet();  // so it knows we have the chest
    session_.send_roll(Variant::dictionary({{"k", "chest"}}));
}

void Game::got_chest(std::int64_t ref, std::uint32_t roll) {
    if (item_id(ref) != "treasure_chest") return;
    std::vector<std::string> left;
    for (const auto& [id, c] : saves_.game().cosmetics)
        if (c.chest_reward && !unlocked(saves_.player(), id)) left.push_back(id);
    remove_one(ref);
    if (left.empty()) {
        const Variant* money = saves_.player().find("money");
        saves_.player().set("money", (money ? money->as_int() : 0) + 100);
        notify("You found 100 dollars inside the chest!");
    } else {
        const std::string& id = left[roll % left.size()];
        unlock_cosmetic(saves_.player(), id);
        std::string name = saves_.game().cosmetics.at(id).name;
        for (char& ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        notify("cosmetic " + name + " unlocked!");
    }
    saves_.quick_save();
}

void Game::open_ringbox() {
    remove_one(held_ref_);
    if (!unlocked(saves_.player(), "accessory_ring")) {
        unlock_cosmetic(saves_.player(), "accessory_ring");
        notify("cosmetic ring unlocked!");
    } else {
        const Variant* money = saves_.player().find("money");
        saves_.player().set("money", (money ? money->as_int() : 0) + 1000);
        notify("You already have a ring unlocked... Obtained $1000 instead.");
    }
    saves_.quick_save();
}

void Game::open_ticket(std::int64_t ref, const std::string& id, const std::vector<TicketSpot>& list) {
    if (id.rfind("scratch_off", 0) != 0 || ticket_->is_open()) return;
    ticket_ref_ = ref;
    ticket_->open(id == "scratch_off" ? 0 : id == "scratch_off_2" ? 1 : 2, list, random_);
    audio_.play(sounds_[sfxBackpackOpen], -6, Audio::kSfx);
}

void Game::use_tool(const std::string& id) {
    if (id == "portable_bait") {
        // _item_place_prop(consume, one only, "phone_call")
        const std::int64_t ref = held_ref_;
        if (std::any_of(props_.begin(), props_.end(), [&](const Placed& p) { return p.ref == ref; }))
            return notify("only one of this prop allowed");
        const std::size_t before = props_.size();
        place_prop(ref);
        if (props_.size() == before) return;
        sound(sfxPhone, -4);
        remove_one(ref);
        saves_.quick_save();
    } else if (id.rfind("potion_", 0) == 0) {
        // the action_params of Resources/Items/potion_*.tres
        constexpr std::pair<const char*, const char*> kBrews[]{
            {"beer", "beer"}, {"wine", "beer_big"}, {"bounce", "bounce"}, {"bouncebig", "bounce_big"},
            {"catch", "catch"}, {"catch_big", "catch_big"}, {"catch_deluxe", "catch_deluxe"}, {"grow", "growth"},
            {"small", "shrink"}, {"revert", "revert"}, {"speed", "speed"}, {"speed_burst", "speed_burst"},
            {"coffee", "coffee"}, {"milk", "milk"}, {"fizz", "fizz"}};
        for (const auto& [name, kind] : kBrews)
            if (id.substr(7) == name) drink(kind);
    } else if (id.rfind("fish_trap", 0) == 0) {
        place_prop(held_ref_);  // used again, it is taken up
    } else if (id == "flashlight_dead") {
        notify("it has burned out. a new one from the general shop replaces it");
    } else if (id == "hand_labeler") {
        keys_.clear();
        primary_ = false;
        labeler_->open();
        sound(sfxLabelOpen, -8);
    } else if (const int board = board_of(id); board >= 0) {
        toggle_skate(board);
    } else if (id == "lantern") {
        if (!lantern_placed(held_ref_) && lantern_oil(held_ref_) <= 0) return notify("the lantern is dry. it wants a Cannister");
        place_prop(held_ref_);  // used again, it is taken up
    } else if (id == "oil") {
        fill_lantern();
    } else if (id.rfind("scratch_off", 0) == 0) {
        if (ticket_wait_ > 0) return;
        keys_.clear();
        primary_ = false;
        const int type = id == "scratch_off" ? 0 : id == "scratch_off_2" ? 1 : 2;
        if (!remote()) return open_ticket(held_ref_, id, roll_ticket(type, random_));
        ticket_asked_ = held_ref_;
        tell_wallet();
        session_.send_roll(Variant::dictionary({{"k", "ticket"}, {"t", std::int64_t(type)}}));
    } else if (id == "flashlight") {
        toggle_torch();
    } else if (id == "battery") {
        change_batteries();
    } else if (id == "treasure_chest") {
        open_chest();
    } else if (id == "ringbox") {
        open_ringbox();
    } else if (id.rfind("guitar", 0) == 0) {
        keys_.clear();
        primary_ = false;
        guitar_->open(saves_.player());
    } else if (id.rfind("boxing_glove", 0) == 0) {
        if (item_cooldown_ > 0) return;
        item_cooldown_ = 30;
        anim_.land = std::min(anim_.land + 1.0f, 1.0f);
        sound(sfxPunch, -8);
        quests("punch");
        input_.face = "punch", face_frames_ = 60;
        ++punches_;  // others see the count go up and feel it
        punch_stars(body_.position, yaw_);
    } else if (id == "tambourine") {
        sound(sfxTambourine, -6);
        if (std::uniform_real_distribution<float>(0, 1)(random_) < 0.25f) note(body_.position, yaw_), ++strums_;
        anim_.land = std::clamp(anim_.land + 0.14f, 0.0f, 0.3f);
        input_.face = "strum", face_frames_ = 144;
    }
}

namespace {

// the inventory entry with that ref
Variant* entry_in(Variant& player, std::int64_t ref) {
    if (Variant* inventory = player.find("inventory"))
        for (Variant& entry : inventory->items())
            if (const Variant* own = entry.find("ref"); own && own->as_int() == ref) return &entry;
    return nullptr;
}

}  // namespace

namespace {
constexpr std::int64_t kBulbTicks = 60 * 60 * 60;  // an hour lit, six batteries' worth
}

// how long the bulb of the lit one has left
std::int64_t Game::bulb_left() const {
    const Variant* entry = entry_in(saves_.player(), torch_ref_);
    const Variant* lit = entry ? entry->find("lit") : nullptr;
    return kBulbTicks - (lit ? std::clamp<std::int64_t>(lit->as_int(), 0, kBulbTicks) : 0);
}

// batteries bought before they stacked go into one pile
void Game::pile_batteries() {
    // lights do not stack up: of each, the one with the most left stays
    if (Variant* inventory = saves_.player().find("inventory"))
        for (const auto& [light, used] : {std::pair{"flashlight", "lit"}, std::pair{"lantern", "oil"}}) {
            auto& items = inventory->items();
            const bool oil = std::string(used) == "oil";
            auto left = [&](const Variant& e) -> std::int64_t {  // more is better
                const Variant* v = e.find(used);
                return oil ? (v ? v->as_int() : INT32_MAX) : -(v ? v->as_int() : 0);
            };
            auto is = [&](const Variant& e) {
                const Variant* id = e.find("id");
                return id && id->as_string() == light;
            };
            std::int64_t best = INT64_MIN;
            for (const Variant& e : items)
                if (is(e)) best = std::max(best, left(e));
            bool kept = false;
            std::erase_if(items, [&](const Variant& e) {
                if (!is(e)) return false;
                if (!kept && left(e) == best) return !(kept = true);
                return true;
            });
        }
    Variant* inventory = saves_.player().find("inventory");
    if (!inventory) return;
    auto& items = inventory->items();
    Variant* pile = nullptr;
    std::size_t at = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Variant* id = items[i].find("id");
        if (!id || id->as_string() != "battery") continue;
        const Variant* count = items[i].find("count");
        const std::int64_t n = count ? std::max<std::int64_t>(count->as_int(), 1) : 1;
        if (!pile) {
            pile = &items[i], at = i;
            continue;
        }
        const Variant* had = pile->find("count");
        pile->set("count", Variant((had ? std::max<std::int64_t>(had->as_int(), 1) : 1) + n));
        items.erase(items.begin() + std::ptrdiff_t(i--));
        pile = &items[at];
    }
}

int Game::torch_charge() const {
    const Variant* entry = entry_in(saves_.player(), torch_ref_);
    if (!entry) return 0;
    const Variant* charge = entry->find("charge");  // none yet: as bought, full
    return charge ? int(std::clamp<std::int64_t>(charge->as_int(), 0, kBatteryTicks)) : kBatteryTicks;
}

// fading over its last three minutes, batteries or bulb, with a stutter at the end
float Game::torch_power() const {
    const int left = torch_charge();
    // a bulb on its way out blinks, batteries or not
    if (const std::int64_t bulb = bulb_left(); bulb < 7200 && bulb / 5 % 23 < 3) return 0.1f;
    constexpr float kFade = 3 * 60 * 60;
    if (left < 600 && left / 7 % 9 == 0) return 0.1f;
    const float weakest = std::min(float(left), float(bulb_left()));
    return weakest >= kFade ? 1.0f : 0.25f + 0.75f * weakest / kFade;
}

void Game::toggle_torch() {
    if (torch_lit_ && torch_ref_ == held_ref_) {
        torch_lit_ = false;
    } else {
        torch_ref_ = held_ref_;
        torch_lit_ = torch_charge() > 0;
        if (!torch_lit_) notify("the batteries are flat. use fresh batteries on it");
    }
    sound(sfxTorch, -6, torch_lit_ ? 1.3f : 0.9f);
}

// fresh batteries go into the flashlight that was lit last
void Game::change_batteries() {
    Variant* inventory = saves_.player().find("inventory");
    if (!inventory) return;
    Variant* into = nullptr;
    std::int64_t least = kBatteryTicks + 1;
    for (Variant& entry : inventory->items()) {
        const Variant *id = entry.find("id"), *ref = entry.find("ref"), *charge = entry.find("charge");
        if (!id || !ref || id->as_string() != "flashlight") continue;
        const std::int64_t left = charge ? charge->as_int() : kBatteryTicks;
        if (left < least || ref->as_int() == torch_ref_) into = &entry, least = left;
        if (ref->as_int() == torch_ref_) break;
    }
    if (!into) return notify("you have no flashlight to put these in");
    if (least >= kBatteryTicks) return notify("the batteries in it are still fresh");
    into->set("charge", Variant(kBatteryTicks));
    remove_one(held_ref_);
    sound(sfxTorch, -4, 0.7f);
    notify("fresh batteries!");
    saves_.quick_save();
}

void Game::step_torch() {
    if (!torch_lit_) return;
    Variant* entry = entry_in(saves_.player(), torch_ref_);
    const int left = torch_charge() - 1;
    if (entry && left >= 0) entry->set("charge", Variant(left));
    if (entry) {
        const std::int64_t bulb = bulb_left() - 1;
        entry->set("lit", Variant(kBulbTicks - bulb));
        if (bulb <= 0) {
            torch_lit_ = false;
            if (Variant* id = entry->find("id")) *id = Variant("flashlight_dead");
            notify("the flashlight burned out. the general shop sells another");
            sound(sfxTorch, -4, 0.45f);
            saves_.quick_save();
            return;
        }
    }
    if (!entry || left <= 0) {
        torch_lit_ = false;
        if (entry) notify("the flashlight batteries died"), sound(sfxTorch, -8, 0.6f), saves_.quick_save();
    }
}

bool Game::tank_here() const {
    return std::any_of(level_.tank_points.begin(), level_.tank_points.end(), [&](Vec3 p) {
        const Vec3 d = body_.position - p;  // its box, and the palyer's own width
        return std::abs(d.x) < 1.4f && std::abs(d.z) < 1.4f && std::abs(d.y) < 2.0f;
    });
}

void Game::use_tank() {
    Variant* inventory = saves_.player().find("inventory");
    if (!inventory) return;
    const Variant* saved = saves_.player().find("saved_aqua_fish");
    const Variant* kept = saved ? saved->find("id") : nullptr;
    if (kept && kept->as_string() != "empty") {
        inventory->items().push_back(*saved);
        saves_.player().set("saved_aqua_fish",
                            Variant::dictionary({{"id", "empty"}, {"size", 1.0}, {"ref", 0}, {"quality", 0}}));
        notify("fish retrieved from aquarium");
    } else {
        const std::int64_t ref = held_ref_;
        const auto item = saves_.game().items.find(item_id(ref));
        if (item == saves_.game().items.end() || item->second.category != "fish")
            return notify("held object is NOT a valid fish!");
        for (const Variant& entry : inventory->items())
            if (const Variant* own = entry.find("ref"); own && own->as_int() == ref) {
                saves_.player().set("saved_aqua_fish", entry);
                break;
            }
        remove_one(ref);
        input_.holding_rod = false;
    }
    saves_.quick_save();
}

void Game::swim() {
    if (level_.swim_points.empty()) return;
    const Variant* saved = saves_.player().find("saved_aqua_fish");
    const Variant* ref = saved ? saved->find("ref") : nullptr;
    const Variant* id = saved ? saved->find("id") : nullptr;
    if (!id || !ref || id->as_string() == "empty") {
        swimmer_ref_ = -1;
        return;
    }
    const Vec3 anchor = level_.swim_points.front();
    auto roll = [&](float reach) { return std::uniform_real_distribution<float>(-reach, reach)(random_); };
    auto spot = [&] { return anchor + Vec3{roll(9.5f), roll(1.5f), roll(9.5f)}; };
    if (ref->as_int() != swimmer_ref_) {
        swimmer_ref_ = ref->as_int();
        swimmer_ = spot(), swim_to_ = swimmer_, swim_wait_ = 10;
        std::minstd_rand own(static_cast<unsigned>(swimmer_ref_) + 1);
        swim_speed_ = std::uniform_real_distribution<float>(0.3f, 1.2f)(own);
    }
    if (--swim_wait_ <= 0) {
        swim_wait_ = int(random_() % 700) + 30;
        swim_to_ = spot();
        swim_flip_ = random_() % 2 == 0;
        swim_offset_ = int(random_() % 2000);
    }
    const auto item = saves_.game().items.find(id->as_string());
    if (item != saves_.game().items.end() && !item->second.alive) {
        swimmer_.y = std::max(swimmer_.y - 0.2f * kStep, anchor.y - 1.5f);  // it sinks
        return;
    }
    const Vec3 to = swim_to_ - swimmer_;
    const float far = length(to);
    swim_pace_ += (far * 0.2f - swim_pace_) * 0.7f;
    if (far > 0.001f) swimmer_ = swimmer_ + to * (std::min(far, kStep * swim_speed_ * swim_pace_) / far);
    const float t = float(SDL_GetTicks() + swim_offset_) * 0.001f;
    swimmer_ = swimmer_ + Vec3{std::sin(t + 1), std::sin(t), std::sin(t)} * 0.004f;
}

void Game::remove_one(std::int64_t ref) {
    Variant* inventory = saves_.player().find("inventory");
    if (!inventory) return;
    auto& items = inventory->items();
    for (auto it = items.begin(); it != items.end(); ++it) {
        const Variant* own = it->find("ref");
        if (!own || own->as_int() != ref) continue;
        Variant* count = it->find("count");
        if (count && count->as_int() > 1) {
            *count = Variant(count->as_int() - 1);
        } else {
            items.erase(it);
            if (held_ref_ == ref) held_ref_ = 0;
        }
        break;
    }
}

void Game::drink(const std::string& kind) {
    if (drinking_ > 0) return;
    drinking_ = 138;  // the "drink" animaton, 2.29 s
    drinking_ref_ = held_ref_;
    play("drink", false, drinking_);
    bool capless = true;
    auto resize = [&](float to) {
        size_goal_ = std::clamp(to, 0.7f, 1.3f);
        // QoL: a size lasts, in the save, until another drink changes it
        saves_.player().set("chicago_size", Variant(double(size_goal_)));
    };
    if (kind == "growth") resize(size_goal_ + 0.1f), capless = false;
    else if (kind == "shrink") resize(size_goal_ - 0.1f), capless = false;
    else if (kind == "revert") resize(1), brew_.drunk = std::max(brew_.drunk - 20000, 0);
    else if (kind == "speed") brew_.boost = 18000, brew_.speed = 1.3f;
    else if (kind == "speed_burst") brew_.boost = 900, brew_.speed = 4;
    else if (kind == "coffee") brew_.boost = 10800, brew_.speed = 1.3f;
    else if (kind == "milk") brew_.drunk = std::max(brew_.drunk - 20000, 0);
    else if (kind == "fizz") brew_.bounce = 900, brew_.jump = 2, brew_.dive = 2, capless = false;
    else if (kind.rfind("catch", 0) == 0) {
        const bool plain = kind == "catch", deluxe = kind == "catch_deluxe";
        brew_.catching = 18000;
        brew_.chance = plain ? 1.15f : 1.3f, brew_.reel = plain ? 1.25f : 1.45f;
        brew_.xp = deluxe ? 1.25f : 1;
        brew_.gold_lo = plain ? 1 : 0, brew_.gold_hi = plain ? 10 : 0;
        brew_.gold_part = kind == "catch_big" ? 0.25f : 0;
        capless = false;
    } else if (kind == "beer") brew_.drunk = std::min(brew_.drunk + 9000, 100000), capless = false;
    else if (kind == "beer_big") brew_.drunk = std::min(brew_.drunk + 42000, 100000);
    else if (kind == "bounce") brew_.bounce = 1200, brew_.jump = 2, brew_.dive = 2, capless = false;
    else if (kind == "bounce_big") brew_.bounce = 600, brew_.jump = 4, brew_.dive = 3.5f, capless = false;
    sound(capless ? sfxDrinkNoCap : sfxDrink, -4);
    quests("drink");
}

}  // namespace chicago
