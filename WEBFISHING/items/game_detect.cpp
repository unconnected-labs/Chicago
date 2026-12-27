// the metal detector (player.gd _metaldetect_update), what it digs up
#include "game/game_internal.hpp"

namespace chicago {
namespace {

bool same(Vec3 a, Vec3 b) { return length(a - b) < 0.05f; }

}  // namespace

bool Game::detecting() const { return held_ref_ != 0 && !rod_out_ && item_id(held_ref_) == "metal_detector"; }

// the one dug up and in reach of the hand
const Spot* Game::treasure_here() const {
    if (zone_ != "main_zone") return nullptr;
    for (const Spot& s : spots_) {
        if (s.kind != SpotKind::Metal) continue;
        const Vec3 d = s.at - body_.position;
        if (std::abs(d.x) < 1.6f && std::abs(d.z) < 1.6f && std::abs(d.y) < 1.6f)
            for (const Dug& dug : dug_)
                if (same(dug.at, s.at)) return &s;
    }
    return nullptr;
}

void Game::step_detector() {
    if (ask_wait_ > 0) --ask_wait_;
    dot_ += (0 - dot_) * 0.1f;
    for (Dug& d : dug_) d.size += (1 - d.size) * 0.4f;
    std::erase_if(dug_, [&](const Dug& d) {
        return std::none_of(spots_.begin(), spots_.end(), [&](const Spot& s) { return same(s.at, d.at); });
    });

    // metal_detect_consume: walking onto one with the detector out digs it up
    std::vector<Vec3> inside;
    if (zone_ == "main_zone")
        for (const Spot& s : spots_) {
            if (s.kind != SpotKind::Metal) continue;
            const Vec3 d = s.at - body_.position;
            if (std::abs(d.x) > 1.58f || std::abs(d.y) > 1.58f || std::abs(d.z) > 1.58f) continue;
            inside.push_back(s.at);
            const bool entered = std::none_of(on_.begin(), on_.end(), [&](Vec3 o) { return same(o, s.at); });
            if (!entered || !detecting() ||
                std::any_of(dug_.begin(), dug_.end(), [&](const Dug& g) { return same(g.at, s.at); }))
                continue;
            dug_.push_back({s.at, 0.1f});
            dirt(s.at);
        }
    on_ = inside;

    // metaldetect_timer: ten times a second
    if (++detect_tick_ < 6) return;
    detect_tick_ = 0;
    if (!detecting() || zone_ != "main_zone") return;
    // QoL: the nearest, and a slow beep even when it is far off
    float level = 0;
    for (const Spot& s : spots_) {
        if (s.kind != SpotKind::Metal) continue;
        if (const float far = length(s.at - body_.position); level == 0 || far < level) level = far;
    }
    if (level <= 0) return;
    const int wait = int(std::ceil(std::clamp(level * 0.5f, 1.0f, 20.0f)));
    if (std::abs(wait - beep_in_) > 4) beep_in_ = 0;
    if (--beep_in_ > 0) return;
    beep_in_ = wait;
    dot_ = 1;
    beep_pitch_ = std::clamp(6 - level * 0.3f, 0.5f, 2.5f);
    sound(beep_b_ ? sfxBeepB : sfxBeepA, 12, beep_pitch_);  // the samples are very quiet
    beep_b_ = !beep_b_;
    ++beeps_;
}

void Game::quests(const char* event) {
    for (const std::string& title : quest_event(saves_.player(), event))
        notify("quest '" + title + "' complete! check the questboard for rewards");
}

// the pick up: gone for everyone, one roll of the "metal" table, held up
void Game::dig_up(Vec3 at) {
    if (!remote()) return got_dug(at, roll_loot(saves_.game(), "metal", random_));
    if (ask_wait_ > 0) return;
    ask_wait_ = 60;
    session_.send_roll(Variant::dictionary({{"k", "dig"}, {"a", Variant::vector3(at.x, at.y, at.z)}}));
}

void Game::got_dug(Vec3 at, const std::string& id) {
    if (!saves_.game().items.count(id)) return;
    wipe(at);
    std::erase_if(spots_, [&](const Spot& s) { return s.kind == SpotKind::Metal && same(s.at, at); });
    const float size = saves_.game().items.at(id).average_size;
    add_item(saves_.player(), saves_.game(), id);  // no journal, no experience
    if (Variant* inventory = saves_.player().find("inventory"); inventory && !inventory->items().empty())
        inventory->items().back().set("size", Variant(double(size)));
    catch_ = {};
    catch_.id = id, catch_.size = size;
    quests("dig");
    saves_.quick_save();
    old_yaw_ = yaw_;
    showcase_ = true;
    state_ = State::Obtain, timer_ = 18;  // as a catch from the line
    input_.emote.clear();
    play("equip", false);
    audio_.play(sounds_[sfxStrum], -4, Audio::kSfx);
}

// what the host rolled for us
void Game::rolled(const Variant& answer) {
    const Variant* kind = answer.find("k");
    if (!kind) return;
    const std::string what = kind->as_string();
    if (what == "dig") {
        const Variant *at = answer.find("a"), *id = answer.find("id");
        if (at && at->type() == Variant::kVector3 && id) got_dug({at->x(), at->y(), at->z()}, id->as_string());
    } else if (what == "ticket") {
        const Variant* list = answer.find("l");
        if (!ticket_asked_ || !list || !list->is_array() || list->items().size() != 50) return;
        std::vector<TicketSpot> spots;
        for (std::size_t i = 0; i < 50; i += 2)
            spots.push_back({int(std::clamp<std::int64_t>(list->items()[i].as_int(), 0, 49)),
                             int(std::clamp<std::int64_t>(list->items()[i + 1].as_int(), 0, 100000))});
        const std::int64_t ref = std::exchange(ticket_asked_, 0);
        open_ticket(ref, item_id(ref), spots);
    } else if (what == "chest") {
        const Variant* n = answer.find("n");
        if (chest_asked_ && n) got_chest(std::exchange(chest_asked_, 0), std::uint32_t(n->as_int()));
    } else if (what == "buddy") {
        const Variant *ref = answer.find("r"), *fish = answer.find("f");
        Catch caught;
        if (!ref || !fish || !unpack_fish(*fish, caught) || !saves_.game().items.count(caught.id)) return;
        for (Placed& p : props_) {
            if (p.ref != ref->as_int() || p.code.rfind("fish_trap", 0) != 0 || p.has_fish) continue;
            p.fish = caught;
            p.has_fish = true;
            notify("one of your buddies caught something!");
        }
    }
}

bool Game::scratched_before(std::int64_t serial) const {
    const Variant* spent = saves_.player().find("chicago_spent_tickets");
    return spent && std::any_of(spent->items().begin(), spent->items().end(),
                                [&](const Variant& s) { return s.as_int() == serial; });
}

// hands out serials to tickets without one, and takes back any already scratched
void Game::sweep_tickets(bool say) {
    Variant* inventory = saves_.player().find("inventory");
    if (!inventory) return;
    bool gone = false;
    std::erase_if(inventory->items(), [&](Variant& entry) {
        const Variant *id = entry.find("id"), *count = entry.find("count");
        if (!id || id->as_string().rfind("scratch_off", 0) != 0) return false;
        const std::int64_t had = count ? std::max<std::int64_t>(count->as_int(), 1) : 1;
        Variant list = entry.find("serials") ? *entry.find("serials") : Variant::array();
        while (std::int64_t(list.items().size()) < had)
            list.items().emplace_back(std::int64_t((std::uint64_t(random_()) << 31) ^ random_()));
        list.items().resize(std::size_t(had), Variant(std::int64_t(0)));
        const std::size_t back = std::erase_if(list.items(), [&](const Variant& s) { return scratched_before(s.as_int()); });
        const std::int64_t left = std::int64_t(list.items().size());
        entry.set("serials", std::move(list));
        if (!back) return false;
        gone = true;
        if (left == 0) {
            if (const Variant* ref = entry.find("ref"); ref && ref->as_int() == held_ref_) held_ref_ = 0;
            return true;
        }
        entry.set("count", Variant(left));
        return false;
    });
    if (!gone) return;
    if (say) notify("that scratch ticket was already used, it's gone");
    saves_.quick_save();
}

// the next one off that stack, 0 if there isnt one
std::int64_t Game::ticket_serial(std::int64_t ref) {
    sweep_tickets(true);
    if (const Variant* inventory = saves_.player().find("inventory"))
        for (const Variant& entry : inventory->items())
            if (const Variant* own = entry.find("ref"); own && own->as_int() == ref)
                if (const Variant* list = entry.find("serials"); list && !list->items().empty())
                    return list->items().back().as_int();
    return 0;
}

// scratched, won or not: written down, the server told, and out of the bag
void Game::retire_ticket() {
    Variant* spent = saves_.player().find("chicago_spent_tickets");
    if (!spent) {
        saves_.player().set("chicago_spent_tickets", Variant::array());
        spent = saves_.player().find("chicago_spent_tickets");
    }
    if (spent->items().size() >= 512) spent->items().erase(spent->items().begin());
    spent->items().emplace_back(ticket_serial_);
    if (remote()) session_.send_spent(ticket_serial_);
    sweep_tickets(false);
    saves_.quick_save();
}

void Game::step_ticket() {
    if (ticket_wait_ > 0 && --ticket_wait_ == 0) {
        // _scratch_off, once the window is shut
        input_.face = ticket_won_ ? "happy" : "angry", face_frames_ = 144;
        if (!ticket_won_) audio_.play(sounds_[sfxRip], -12, Audio::kSfx);
        saves_.quick_save();
    }
    if (!ticket_->is_open()) return;
    walk_ = {};
    keys_.clear();
    ticket_->step(width_, height_);
    audio_.loop(sounds_[sfxScratch], ticket_->noise(), ticket_->noise() > -60);
    for (const ScratchTicket::Event& e : ticket_->take()) {
        // used up as soon as it is read, not when the window is shut
        if (ticket_ref_ >= 0 && (e.kind == ScratchTicket::Event::Win || e.kind == ScratchTicket::Event::Lose)) {
            retire_ticket();
            ticket_ref_ = -1;
        }
        if (e.kind == ScratchTicket::Event::Win) {
            const Variant* money = saves_.player().find("money");
            saves_.player().set("money", Variant(std::int64_t((money ? money->as_int() : 0) + e.amount)));
            notify("You won $" + std::to_string(e.amount) + " from the scratch off!");
            audio_.play(sounds_[sfxLottoWin], -8, Audio::kSfx);
            saves_.quick_save();
        } else if (e.kind == ScratchTicket::Event::Lose) {
            notify("You didnt win anything! Better luck next time...");
            audio_.play(sounds_[sfxJingleLose], -8, Audio::kSfx);
        } else if (e.kind == ScratchTicket::Event::Jingle) {
            audio_.play(sounds_[sfxJingleWin], -8, Audio::kSfx);
            quests("scratch_win");  // a winning ticket, but many numbers
        }
    }
}

// the window's CLOSE: the loop of scratching stops and the ticket goes
void Game::close_ticket(bool won) {
    audio_.loop(sounds_[sfxScratch], -80, false);
    ticket_won_ = won;
    ticket_wait_ = 9;  // 0.15 s
}

}  // namespace chicago
