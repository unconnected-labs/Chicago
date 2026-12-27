// Chicago's oil lantern: carried it lights the way, set down it stays lit where it is
#include "game/game_internal.hpp"

namespace chicago {
namespace {

constexpr std::int64_t kOilTicks = 15 * 60 * 60;  // a filling: past a battery's 10 minutes
constexpr std::int64_t kDimTicks = 3 * 60 * 60;   // the flame sinks over its last three

bool within_reach(Vec3 lamp, Vec3 body) {
    return std::abs(lamp.x - body.x) < 1.4f && std::abs(lamp.z - body.z) < 1.4f &&
           std::abs(body.y - kFeet - lamp.y) < 1.2f;
}

Variant* by_ref(Variant& player, std::int64_t ref) {
    if (Variant* inventory = player.find("inventory"))
        for (Variant& entry : inventory->items())
            if (const Variant* own = entry.find("ref"); own && own->as_int() == ref) return &entry;
    return nullptr;
}

std::int64_t oil_in(const Variant& entry) {
    const Variant* oil = entry.find("oil");  // none yet: as bought, full
    return oil ? std::clamp<std::int64_t>(oil->as_int(), 0, kOilTicks) : kOilTicks;
}

}  // namespace

std::int64_t Game::lantern_oil(std::int64_t ref) const {
    const Variant* entry = by_ref(const_cast<Variant&>(saves_.player()), ref);
    return entry ? oil_in(*entry) : 0;
}

const Game::Placed* Game::lantern_placed(std::int64_t ref) const {
    for (const Placed& p : props_)
        if (p.ref == ref) return &p;
    return nullptr;
}

float Game::lantern_power(std::int64_t ref) const {
    const std::int64_t left = lantern_oil(ref);
    if (left >= kDimTicks) return 1;
    return left > 0 ? 0.25f + 0.75f * float(left) / kDimTicks : 0.0f;
}

float Game::lantern_level(std::int64_t ref) const { return float(lantern_oil(ref)) / kOilTicks; }

// the one in the hand, if it is a lantern that is burning there
bool Game::lantern_carried() const {
    return held_ref_ != 0 && !rod_out_ && item_id(held_ref_) == "lantern" && !lantern_placed(held_ref_) &&
           lantern_oil(held_ref_) > 0;
}

// the nearest one set down within reach
const Game::Placed* Game::lantern_here() const {
    for (const Placed& p : props_)
        if (p.zone == zone_ && p.code.rfind("lantern", 0) == 0 && within_reach(p.at, body_.position))
            return &p;
    return nullptr;
}

void Game::take_lantern(std::int64_t ref) {
    for (const Placed& p : props_)
        if (p.ref == ref) leave_prop(p);
    std::erase_if(props_, [&](const Placed& p) { return p.ref == ref; });
    sound(sfxEquip, -6);
    stand_props();
}

void Game::step_lantern() {
    auto burn = [&](std::int64_t ref) {
        Variant* entry = by_ref(saves_.player(), ref);
        if (!entry) return false;
        const std::int64_t left = oil_in(*entry) - 1;
        entry->set("oil", Variant(std::max<std::int64_t>(left, 0)));
        if (left > 0) return true;
        if (left == 0) {
            notify("the lantern ran dry. it wants a Cannister");
            saves_.quick_save();
        }
        return false;
    };
    if (lantern_carried()) burn(held_ref_);
    for (Placed& p : props_)
        if (p.code == "lantern" && !burn(p.ref)) p.code = "lantern_out";
}

std::int64_t Game::cannister() const {
    if (const Variant* inventory = saves_.player().find("inventory"))
        for (const Variant& entry : inventory->items()) {
            const Variant *id = entry.find("id"), *ref = entry.find("ref");
            if (id && ref && id->as_string() == "oil") return ref->as_int();
        }
    return 0;
}

// another palyer's lantern within reach that has room, and whose it is
std::uint64_t Game::other_lantern_here() const {
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && r.lamp_down && !r.spared && r.lamp_level < 0.98f && !blocked_ids_.count(id) &&
            within_reach(r.lamp_at, body_.position))
            return id;
    return 0;
}

// what interact would do to a lantern: the words for it, or nothing
std::string Game::refuel_prompt() const {
    if (const Placed* mine = lantern_here()) {
        // worth a filling: dry or under half, or with the can already out
        const float level = lantern_level(mine->ref);
        const bool can = cannister() != 0 && (level < 0.5f || (item_id(held_ref_) == "oil" && level < 0.98f));
        return can ? "REFILL LANTERN" : "TAKE LANTERN";
    }
    if (const std::uint64_t id = other_lantern_here(); id != 0 && cannister() != 0) {
        const auto found = others_.find(id);
        return "REFUEL " + found->second.name + "'s LANTERN";
    }
    return {};
}

// pours a cannister into the placed lantern beside you
bool Game::pour_nearby() {
    const std::int64_t can = item_id(held_ref_) == "oil" ? held_ref_ : cannister();
    if (can == 0) return false;
    if (const Placed* mine = lantern_here(); mine && lantern_level(mine->ref) < 0.98f) {
        pour(mine->ref, can);
        notify("lantern filled!");
        return true;
    }
    const std::uint64_t id = other_lantern_here();
    if (id == 0) return false;
    // theirs to fill: the owner is told, and the can is spent here
    session_.send_mail(id, Variant::dictionary({{"refuel", true}}));
    remove_one(can);
    sound(sfxDrinkNoCap, -10);
    notify("you filled " + others_.at(id).name + "'s lantern");
    saves_.quick_save();
    return true;
}

void Game::pour(std::int64_t lantern, std::int64_t can) {
    Variant* entry = by_ref(saves_.player(), lantern);
    if (!entry) return;
    entry->set("oil", Variant(kOilTicks));
    for (Placed& p : props_)
        if (p.ref == lantern) p.code = "lantern";
    if (can != 0) remove_one(can);
    sound(sfxDrinkNoCap, -10);
    saves_.quick_save();
}

// someone filled the lantern we set down
void Game::refuelled(const Vec3& from, const std::string& who) {
    for (const Placed& p : props_)
        if (p.code.rfind("lantern", 0) == 0 && p.zone == zone_ && length(from - p.at) < 4 && lantern_level(p.ref) < 0.99f) {
            pour(p.ref, 0);
            notify(who + " filled your lantern");
            return;
        }
}

// the can used from the hand: the lantern beside you, else the one you carry
void Game::fill_lantern() {
    if (pour_nearby()) return;
    const Variant* inventory = saves_.player().find("inventory");
    if (!inventory) return;
    std::int64_t into = 0;
    bool down = false;
    for (const Variant& entry : inventory->items()) {
        const Variant *id = entry.find("id"), *ref = entry.find("ref");
        if (!id || !ref || id->as_string() != "lantern") continue;
        if (lantern_placed(ref->as_int())) down = true;
        else if (into == 0 || lantern_oil(ref->as_int()) < lantern_oil(into)) into = ref->as_int();
    }
    if (into == 0) return notify(down ? "walk up to your lantern to fill it" : "you have no lantern to fill");
    if (lantern_level(into) >= 0.999f) return notify("the lantern is still full");
    pour(into, held_ref_);
    notify("lantern filled!");
}

}  // namespace chicago
