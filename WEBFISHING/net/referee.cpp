#include "net/referee.hpp"

#include "core/jobs.hpp"

#include "net/chalk.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <utility>

namespace chicago {
namespace {

// ticks a second, a hair over 60 for clocks that differ
constexpr float kRate = 60.6f, kBank = 240;  // 4 s of catching up after a bad connection

bool plain(const std::string& name) {
    return !name.empty() && name.size() <= 32 &&
           std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || c == '_' || (c >= '0' && c <= '9'); });
}

bool near(Vec3 a, Vec3 b, float within) { return length(a - b) < within; }

}  // namespace

Referee::Referee(std::filesystem::path zones) : zones_(std::move(zones)) {
    // the skate park's pieces stand with the rest
    const auto assets = zones_.parent_path().parent_path() / "engine/assets/mods";
    for (const auto& file : {zones_ / "props.txt", assets / "skate_shapes.txt"}) {
        std::ifstream in(file);
        for (std::string line; std::getline(in, line);)
            if (const auto space = line.find(' '); space != std::string::npos)
                shapes_.emplace(line.substr(0, space), line.substr(space + 1));
    }
}

const Level* Referee::level(const std::string& zone) {
    if (const auto found = levels_.find(zone); found != levels_.end()) return found->second.get();
    // the name comes from the network: a plain word, so it stays in the folder
    if (!plain(zone) || !std::filesystem::exists(zones_ / zone / "zone.txt")) return nullptr;
    try {
        auto made = std::make_unique<Level>(zones_ / zone / "zone.txt");
        if (zone == "main_zone") prepare_island(*made, zones_.parent_path().parent_path() / "engine/assets/mods");
        return (levels_[zone] = std::move(made)).get();
    } catch (const std::exception&) {
        return nullptr;
    }
}

const Level* Referee::level_for(Player& p) {
    const Level* base = level(p.zone);
    if (!base) return nullptr;
    if (const auto found = propped_.find(p.zone); found != propped_.end()) return found->second.get();
    // everyones props are solid to everyone
    std::vector<const Prop*> here;
    auto take = [&](const std::vector<Prop>& list) {
        for (const Prop& q : list)
            if (q.zone == p.zone && shapes_.count(q.code)) here.push_back(&q);
    };
    for (const auto& [id, other] : players_) take(other.props);
    take(host_);
    if (here.empty()) return base;
    auto made = std::make_unique<Level>(*base);
    for (const Prop* q : here) {
        const auto [first, last] = shapes_.equal_range(q->code);
        for (auto it = first; it != last; ++it) made->add_shape(it->second, q->at, q->yaw);
    }
    return (propped_[p.zone] = std::move(made)).get();
}

void Referee::update(float dt) {
    for (auto& [id, p] : players_) {
        const float t = std::max(dt, 0.0f);
        p.credit = std::min(p.credit + t * kRate, kBank);
        p.digs = std::min(p.digs + t / 2, 3.0f);
        p.tickets = std::min(p.tickets + t / 3, 3.0f);
        p.chests = std::min(p.chests + t / 2, 3.0f);
        p.star_time += dt;
        p.fought += dt;
        for (float* left : {&p.speedy_left, &p.bouncy_left, &p.lucky_left}) *left = std::max(*left - dt, 0.0f);
        // buddy catches come from buckets you actualy put down
        const float buckets = float(std::count_if(p.props.begin(), p.props.end(),
                                                  [](const Prop& q) { return q.code.rfind("fish_trap", 0) == 0; }));
        p.buddies = std::min(p.buddies + t * buckets / 20, buckets);
    }
}

bool Referee::warp(std::uint64_t id, const std::string& zone, const std::string& spawn, const Variant*,
                   const std::vector<Spot>& spots) {
    run();
    const auto found = players_.find(id);
    const Level* to = level(zone);
    if (found == players_.end() || !to) return false;
    Player& p = found->second;
    const Vec3 here = p.mover.body.position;
    const bool home = (zone == "main_zone" && (spawn.empty() || spawn == "start" || spawn == "return_spawn"));
    bool allowed = home || (p.zone.empty() && zone == "tutorial_zone" && spawn == "start");
    if (const Level* from = p.zone.empty() ? nullptr : level_for(p); from && !allowed) {
        // through a door that is in reach
        for (const Exit& e : from->exits)
            allowed = allowed || (e.zone == zone && e.box.contains(here, 3));
        // the void's way in opens wherever the host says
        if (zone == "void_zone" && p.zone == "main_zone")
            for (const Spot& s : spots)
                allowed = allowed || (s.kind == SpotKind::Portal && near(s.at, here - Vec3{0, kFeet, 0}, 4));
        // by a raft they have put down
    }
    // by a flag, theirs or anyone elses
    bool by_flag = false;
    Vec3 flag{};  // the nearest one, which is where coming back puts you
    float flag_far = 1e9f;
    auto flags = [&](const std::vector<Prop>& list) {
        for (const Prop& q : list)
            if (q.zone == p.zone && zone == q.code + "_zone" && near(q.at, here, 8))
                if (const float far = length(q.at - here); far < flag_far) by_flag = true, flag = q.at, flag_far = far;
    };
    for (const auto& [other, o] : players_) flags(o.props);
    flags(host_);
    const bool back_by_flag = spawn == "boat_exit" && !p.returns.empty() && p.returns.back().zone == zone;
    allowed = allowed || by_flag || back_by_flag;
    if (const Level* from = p.zone.empty() ? nullptr : level_for(p); from && !allowed)
        allowed = zone == from->transport.zone && spawn == from->transport.spawn && (p.drowned || drowned(*from, p.mover));
    if (!allowed) return false;
    if (by_flag) {
        if (p.returns.size() >= 16) p.returns.erase(p.returns.begin());
        p.returns.push_back({p.zone, flag + Vec3{0, 1.257f, 0}, p.mover.entry});
    }
    if (home && spawn != "boat_exit") p.returns.clear();
    if (!p.zone.empty()) p.left[p.zone] = here;
    p.zone = zone;
    place_mover(*to, p.mover, spawn);
    p.drowned = false;
    // coming back: to the flag itself like the orignal, even one poked through a wall
    if (back_by_flag) {
        const Player::Return ret = p.returns.back();
        p.returns.pop_back();
        p.mover.body.position = p.mover.safe = ret.at;
        p.mover.entry = ret.entry;
    }
    return true;
}

void Referee::drink(std::uint64_t id, std::int64_t ref) {
    const auto found = players_.find(id);
    if (found == players_.end() || !data()) return;
    Player& p = found->second;
    const Brewed b = brewed(p.ledger.drink(ref));
    // a bit of slack, their clock stops while loading
    const float seconds = float(b.frames) / 60 * 1.1f + 5;
    if (b.speed > 0) p.speedy = b, p.speedy_left = seconds;
    if (b.jump > 0) p.bouncy = b, p.bouncy_left = seconds;
    if (b.chance > 0) p.lucky = b, p.lucky_left = seconds;
}

void Referee::inputs(std::uint64_t id, const Variant& list) {
    const auto found = players_.find(id);
    if (found == players_.end() || found->second.zone.empty()) return;
    Player& p = found->second;
    for (const Variant& one : list.items()) {
        MoveInput in;
        if (!MoveInput::unpack(one, in) || in.seq <= p.seq) continue;
        p.seq = in.seq;
        p.fresh = true;
        if (p.credit < 1) continue;  // faster than time goes: not moved
        --p.credit;
        if (data()) {  // no faster or bouncier than what theyve drunk
            in.speed = std::min(in.speed, p.speedy_left > 0 ? p.speedy.speed : 1.0f);
            in.jump = std::min(in.jump, p.bouncy_left > 0 ? p.bouncy.jump : 1.0f);
            in.dive = std::min(in.dive, p.bouncy_left > 0 ? p.bouncy.dive : 1.0f);
        }
        p.queued.push_back(in);
    }
}

void Referee::run() {
    // levels load on first use, so they are all found before the threads start
    std::vector<std::pair<Player*, const Level*>> moving;
    for (auto& [id, p] : players_) {
        if (p.queued.empty()) continue;
        if (const Level* at = p.zone.empty() ? nullptr : level_for(p)) moving.emplace_back(&p, at);
        else p.queued.clear();
    }
    Jobs::shared().each(moving.size(), [&](std::size_t i) {
        Player& p = *moving[i].first;
        const Level& at = *moving[i].second;
        for (const MoveInput& in : p.queued) {
            if (p.drowned) break;  // held under until they come back
            if (step_move(at, p.mover, in).bounced >= 0) ++p.bounces;
            if (safe_ground(at, p.mover)) p.mover.safe = p.mover.body.position;
            p.drowned = drowned(at, p.mover);
        }
        p.queued.clear();
    });
    for (auto& [p, at] : moving)
        if (p->bounces > 0) p->ledger.did("bounce", std::exchange(p->bounces, 0));
}

void Referee::respawn(std::uint64_t id) {
    run();
    const auto found = players_.find(id);
    if (found == players_.end() || found->second.zone.empty()) return;
    respawn_mover(found->second.mover);
    found->second.drowned = false;
}

void Referee::props(std::uint64_t id, const Variant& list) {
    run();
    const auto found = players_.find(id);
    if (found == players_.end()) return;
    Player& p = found->second;
    const std::vector<Prop> had = std::exchange(p.props, {});
    const GameData* game = data();
    for (const Prop& q : read_props(list)) {
        if (game && !p.ledger.holds_prop(q.code, *game)) continue;  // not theirs to put down
        // one already standing stays
        const bool stood = std::any_of(had.begin(), had.end(), [&](const Prop& o) {
            return o.code == q.code && o.zone == q.zone && near(o.at, q.at, 0.05f);
        });
        if (stood || (q.zone == p.zone && near(q.at, p.mover.body.position, 8))) p.props.push_back(q);
    }
    propped_.clear();
}

std::vector<Referee::Prop> Referee::read_props(const Variant& list) {
    std::vector<Prop> out;
    for (const Variant& one : list.items()) {
        const auto& v = one.items();
        if (out.size() >= 16 || v.size() != 4 || v[1].type() != Variant::kVector3) continue;
        const Prop q{v[0].as_string().substr(0, 48), {v[1].x(), v[1].y(), v[1].z()}, float(v[2].as_real()),
                     v[3].as_string().substr(0, 32)};
        if (std::isfinite(q.at.x + q.at.y + q.at.z + q.yaw)) out.push_back(q);
    }
    return out;
}

void Referee::host_props(const Variant& list) {
    run();
    host_ = read_props(list);
    propped_.clear();
}

Variant Referee::placed(std::uint64_t id) const {
    Variant out = Variant::array();
    const auto found = players_.find(id);
    if (found == players_.end()) return out;
    for (const Prop& q : found->second.props) {
        Variant one = Variant::array();
        one.items() = {Variant(q.code), Variant::vector3(q.at.x, q.at.y, q.at.z), Variant(double(q.yaw)), Variant(q.zone)};
        out.items().push_back(std::move(one));
    }
    return out;
}

void Referee::punch(std::uint64_t by, Vec3 from, float yaw, const std::string& zone, bool super) {
    // the big gloves hit like it only if theyve got them
    const Ledger* books = keeps_books() ? ledger(by) : nullptr;
    const bool real = super && (!books || books->holds("boxing_glove_super"));
    run();
    for (auto& [id, p] : players_)
        if (id != by && p.zone == zone && !p.spared) punch_mover(p.mover, from, yaw, real);
}

void Referee::spare(std::uint64_t id, bool spared) {
    if (const auto found = players_.find(id); found != players_.end()) found->second.spared = spared;
}

bool Referee::can_reach(std::uint64_t id, Vec3 at) const {
    const auto found = players_.find(id);
    return found != players_.end() && !found->second.zone.empty() && near(found->second.mover.body.position, at, 40);
}

std::optional<Variant> Referee::ack(std::uint64_t id) {
    const auto found = players_.find(id);
    if (found == players_.end() || !found->second.fresh) return std::nullopt;
    Player& p = found->second;
    p.fresh = false;
    return Variant::dictionary({{"type", "ack"}, {"s", std::int64_t(p.seq)}, {"z", p.zone}, {"m", p.mover.pack()}});
}

bool Referee::chalk(std::uint64_t id, const Variant& data, Variant& allowed) {
    const auto found = players_.find(id);
    const Variant *key = data.find("k"), *cells = data.find("c");
    if (found == players_.end() || !key || !cells || !cells->is_array() || cells->items().size() > 600) return false;
    const Player& p = found->second;
    const Level* at = p.zone.empty() ? nullptr : level(p.zone);
    if (!at) return false;
    const Level::Canvas* canvas = nullptr;
    for (const Level::Canvas& c : at->canvases)
        if (key->as_string() == p.zone + "/" + std::to_string(c.id)) canvas = &c;
    if (!canvas) return false;
    const Vec3 here = p.mover.body.position;
    if (std::hypot(here.x - canvas->at.x, here.z - canvas->at.z) > canvas->radius + 15 ||
        std::abs(here.y - canvas->at.y) > 15)
        return false;
    Variant kept = Variant::array();
    const auto& list = cells->items();
    for (std::size_t i = 0; i + 2 < list.size(); i += 3) {
        const std::int64_t x = list[i].as_int(1000), z = list[i + 1].as_int(1000), color = list[i + 2].as_int(-2);
        if (x < -100 || x > 99 || z < -100 || z > 99 || color < -1 || color > 6 ||
            !on_canvas(canvas->radius, int(x), int(z)))
            continue;
        kept.items().insert(kept.items().end(), {list[i], list[i + 1], list[i + 2]});
    }
    if (kept.items().empty()) return false;
    allowed = Variant::dictionary({{"k", key->as_string()}, {"c", std::move(kept)}});
    return true;
}

bool Referee::where(std::uint64_t id, Vec3& position, std::string& zone) const {
    const auto found = players_.find(id);
    if (found == players_.end() || found->second.zone.empty()) return false;
    position = found->second.mover.body.position;
    zone = found->second.zone;
    return true;
}

const GameData* Referee::data() {
    if (!data_ && !no_data_) {
        try {
            data_ = load_game_data(zones_.parent_path().parent_path());
            prices_ = load_prices(zones_.parent_path().parent_path());
            if (prices_.empty()) std::fprintf(stderr, "no shop files, prices arent checked\n");
        } catch (const std::exception& error) {
            no_data_ = true;
            std::fprintf(stderr, "no fishing, %s\n", error.what());
        }
    }
    return data_ ? &*data_ : nullptr;
}

void Referee::threw(std::uint64_t id, int punches) {
    if (const auto found = players_.find(id); found != players_.end()) found->second.ledger.did("punch", punches);
}

void Referee::spent(std::uint64_t id, std::int64_t serial) {
    const auto found = players_.find(id);
    if (found == players_.end() || found->second.used_up.size() >= 4096) return;
    found->second.used_up.insert(serial);
    found->second.rolled.erase(serial);
}

void Referee::star(std::uint64_t id, int star) {
    const auto found = players_.find(id);
    if (found == players_.end()) return;
    Player& p = found->second;
    // only one that has turned up by now, and only once. the half second is for jitter
    if (p.star_worth <= 0 || p.star_time > 90) return;
    if (star < 1 || star > stars_by(p.star_seed, int(p.star_time * 60) + 30) || (p.stars_paid & (1u << star))) return;
    p.stars_paid |= 1u << star;
    p.ledger.grant_money(p.star_worth);
}

void Referee::line(std::uint64_t id, const Variant& message) {
    const auto found = players_.find(id);
    if (found == players_.end()) return;
    Player& p = found->second;
    const Variant *at = message.find("a"), *bait = message.find("b"), *lure = message.find("l");
    if (!at || at->type() != Variant::kVector3 || !bait || !lure || p.zone.empty()) {
        p.fishing = p.hooked = false;
        p.on_hook.reset();
        p.star_worth = 0;  // the line is in, the fight is over
        return;
    }
    const Vec3 bobber{at->x(), at->y(), at->z()};
    // a cast goes 9 at most, and it has to be in water
    run();
    const Level* level = level_for(p);
    float surface = 0;
    if (!level || !std::isfinite(bobber.x + bobber.y + bobber.z) || !near(p.mover.body.position, bobber, 20) ||
        std::hypot(bobber.x - p.mover.body.position.x, bobber.z - p.mover.body.position.z) > 12 ||
        !level->casts_into(bobber.x, bobber.z, p.mover.body.position.y + 10, surface)) {
        p.fishing = false;
        return;
    }
    if (p.hooked) return;
    if (!p.fishing) p.wait = 2 + std::uniform_real_distribution<float>(0, 1)(random_);
    p.fishing = true;
    p.bobber = bobber;
    p.rig.bait = bait->as_string().substr(0, 24);
    p.rig.lure = lure->as_string().substr(0, 24);
    const Variant *rod = message.find("r"), *brew = message.find("c"), *reeling = message.find("h");
    p.rig.rod_chance = rod ? int(std::clamp<std::int64_t>(rod->as_int(), 0, 5)) : 0;
    const Variant* lucky = message.find("u");
    p.rig.rod_luck = lucky ? int(std::clamp<std::int64_t>(lucky->as_int(), 0, 5)) : 0;
    // only the gear on their record counts
    if (data()) {
        if (!p.ledger.has_bait(p.rig.bait)) p.dry = p.rig.bait, p.rig.bait.clear();
        if (!p.ledger.has_lure_effect(p.rig.lure)) p.rig.lure.clear();
        p.rig.rod_chance = std::min(p.rig.rod_chance, p.ledger.rod_chance());
        p.rig.rod_luck = std::min(p.rig.rod_luck, p.ledger.rod_luck());
    }
    const float drink = brew ? float(brew->as_real()) : 1;
    p.rig.brew = std::isfinite(drink) ? std::clamp(drink, 1.0f, 1.3f) : 1;
    if (data()) p.rig.brew = std::min(p.rig.brew, p.lucky_left > 0 ? p.lucky.chance : 1.0f);
    p.rig.reeling = reeling && reeling->as_int() != 0;
}

std::vector<std::pair<std::uint64_t, Variant>> Referee::fish(float dt, const std::vector<Spot>& spots) {
    std::vector<std::pair<std::uint64_t, Variant>> out;
    // their count has to follow ours, or ours runs out and theirs still shows some
    const auto tell_bait = [&](std::uint64_t id, const Player& p, const std::string& bait) {
        if (const std::int64_t left = p.ledger.bait_left(bait); !bait.empty() && left >= 0)
            out.emplace_back(id, Variant::dictionary({{"type", "bait"}, {"b", bait}, {"n", left}}));
    };
    for (auto& [id, p] : players_) {
        if (!p.dry.empty()) tell_bait(id, p, p.dry), p.dry.clear();
        // walked or got launched way off. only sideways, bouncing is fine
        if (p.fishing && std::hypot(p.mover.body.position.x - p.bobber.x, p.mover.body.position.z - p.bobber.z) > 14)
            p.fishing = false;
        if (!p.fishing || (p.wait -= dt) > 0) continue;
        p.wait = 2 + std::uniform_real_distribution<float>(0, 1)(random_);
        const Level* level = p.zone.empty() ? nullptr : level_for(p);
        const GameData* game = data();
        if (!level || !game) continue;
        Bite bite;
        p.rig.phase = phase_;
        if (!roll_bite(*game, p.rig, *level, p.bobber, p.mover.body.position, spots_in(spots, p.zone),
                       p.failed, random_, bite))
            continue;
        p.fishing = false, p.hooked = true;  // they gotta cast again
        for (int i = 0; i < bite.baits; ++i) p.ledger.use_bait(p.rig.bait);
        // theirs once its reeled in (landed()), a tenth off for clocks that differ
        const float factor = reel_factor(p.ledger.rod_speed(), p.lucky_left > 0 ? p.lucky.reel : 1.0f, p.rig.lure == "quick");
        p.on_hook = bite, p.fought = 0;
        p.least = float(fastest_reel(bite.fish.difficulty, factor)) / 60 * 0.9f;
        // stars get payed for as they're popped (star())
        p.star_worth = p.rig.lure == "challenge" ? star_worth(*game, bite.fish.id, bite.fish.quality) : 0;
        p.stars_paid = 0, p.star_time = 0;
        bite.stars = p.star_seed = std::uint32_t(random_());
        out.emplace_back(id, Variant::dictionary({{"type", "bite"}, {"d", pack_bite(bite)}}));
        tell_bait(id, p, p.rig.bait);  // after the bite, which uses some
    }
    return out;
}

bool Referee::landed(std::uint64_t id) {
    const auto found = players_.find(id);
    const GameData* game = data();
    if (found == players_.end() || !game || !found->second.on_hook) return false;
    Player& p = found->second;
    const Bite bite = *std::exchange(p.on_hook, std::nullopt);
    if (p.fought < p.least) return false;
    p.cloud = bite.cloud;
    for (int i = 0; i < (bite.twice ? 2 : 1); ++i)
        p.ledger.grant_catch(*game, bite.fish.id, bite.fish.size, bite.fish.quality, bite.fish.xp);
    const bool outside = p.zone == "main_zone" || p.zone == "tutorial_zone" || p.zone.starts_with("island_");
    for (int i = 0; i < (bite.twice ? 2 : 1); ++i) p.ledger.caught(*game, bite.fish, dark_ && outside);
    if (bite.bag > 0) p.ledger.grant_item("luck_moneybag", float(bite.bag), bite.bag_quality);
    return true;
}

std::optional<Variant> Referee::roll(std::uint64_t id, const Variant& ask, const std::vector<Spot>& spots) {
    const auto found = players_.find(id);
    const Variant* kind = ask.find("k");
    const GameData* game = data();
    if (found == players_.end() || !kind || !game) return std::nullopt;
    Player& p = found->second;
    const std::string what = kind->as_string();
    Variant answer = Variant::dictionary({{"type", "rolled"}, {"k", what}});
    auto take = [](float& left) { return left >= 1 ? (left -= 1, true) : false; };
    if (what == "dig") {
        const Variant* at = ask.find("a");
        if (!at || at->type() != Variant::kVector3 || p.zone != "main_zone") return std::nullopt;
        const Vec3 where{at->x(), at->y(), at->z()};
        run();
        // has to be a real one, next to you, and not dug already
        if (!near(p.mover.body.position, where, 4) ||
            std::none_of(spots.begin(), spots.end(),
                         [&](const Spot& s) { return s.kind == SpotKind::Metal && near(s.at, where, 0.05f); }))
            return std::nullopt;
        for (const auto& [other, o] : players_)
            for (const Vec3& d : o.dug)
                if (near(d, where, 0.05f)) return std::nullopt;
        if (!take(p.digs)) return std::nullopt;
        if (p.dug.size() >= 8) p.dug.erase(p.dug.begin());
        p.dug.push_back(where);
        answer.set("a", Variant::vector3(where.x, where.y, where.z));
        const std::string loot = roll_loot(*game, "metal", random_);
        if (const auto item = game->items.find(loot); item != game->items.end())
            p.ledger.grant_item(loot, item->second.average_size, 0);
            p.ledger.did("dig", 1);
        answer.set("id", Variant(loot));
    } else if (what == "ticket") {
        const Variant *type = ask.find("t"), *number = ask.find("n");
        const std::int64_t serial = number ? number->as_int() : 0;
        if (!serial || p.used_up.count(serial)) return std::nullopt;
        // one they walked away from comes out the same again
        if (const auto had = p.rolled.find(serial); had != p.rolled.end()) {
            answer.set("l", had->second);
        } else {
            if (p.rolled.size() >= 256 || !take(p.tickets)) return std::nullopt;
            Variant list = Variant::array();
            const int which = type ? int(std::clamp<std::int64_t>(type->as_int(), 0, 2)) : 0;
            const std::vector<TicketSpot> spots = roll_ticket(which, random_);
            const std::int64_t won = ticket_payout(spots);
            for (const TicketSpot& s : spots) {
                list.items().emplace_back(std::int64_t(s.number));
                list.items().emplace_back(std::int64_t(s.prize));
            }
            p.ledger.grant_ticket(which == 0 ? "scratch_off" : which == 1 ? "scratch_off_2" : "scratch_off_3", won);
            if (won > 0) p.ledger.did("scratch_win", 1);
            p.rolled[serial] = list;
            answer.set("l", std::move(list));
        }
    } else if (what == "chest") {
        if (!take(p.chests)) return std::nullopt;
        p.ledger.grant_chest("treasure_chest");
        answer.set("n", Variant(std::int64_t(random_() & 0x7fffffff)));
    } else if (what == "cloud") {
        if (!p.cloud || p.zone.empty()) return std::nullopt;
        p.cloud = false;
        const Vec3 over = p.mover.body.position + Vec3{0, 4.5f, 0};
        answer.set("a", Variant::vector3(over.x, over.y, over.z));
        answer.set("z", p.zone);
    } else if (what == "buddy") {
        const Variant *level = ask.find("l"), *ocean = ask.find("o"), *ref = ask.find("r");
        Catch fish;
        if (!level || !ocean || !ref || !take(p.buddies) ||
            !roll_buddy(*game, ocean->as_int() != 0 ? "ocean" : "lake",
                        int(std::clamp<std::int64_t>(level->as_int(), 0, p.ledger.buddy_level())), random_, fish, phase_))
            return std::nullopt;
        p.ledger.grant_catch(*game, fish.id, fish.size, fish.quality, fish.xp);
        p.ledger.caught(*game, fish, false);
        p.ledger.did("buddy", 1);
        answer.set("r", *ref);
        answer.set("f", pack_fish(fish));
    } else {
        return std::nullopt;
    }
    return answer;
}

int Referee::wallet(std::uint64_t id, const Variant& message) {
    const auto found = players_.find(id);
    const GameData* game = data();
    return found != players_.end() && game ? found->second.ledger.apply(message, *game, prices_) : 0;
}

int Referee::post(std::uint64_t from, std::uint64_t to, Variant& letter) {
    Variant* items = letter.find("items");
    const auto sender = players_.find(from);
    const GameData* game = data();
    if (sender != players_.end()) sender->second.ledger.did("letter", 1);
    if (!items || !items->is_array() || sender == players_.end() || !game) return 0;
    int refused = 0;
    std::erase_if(items->items(), [&](const Variant& entry) {
        if (!sender->second.ledger.send(entry)) return ++refused, true;
        if (const auto other = players_.find(to); other != players_.end()) {
            const Variant *id = entry.find("id"), *size = entry.find("size"), *quality = entry.find("quality");
            other->second.ledger.grant_item(id->as_string(), size ? float(size->as_real()) : 1,
                                            quality ? int(quality->as_int()) : 0);
        }
        return false;
    });
    return refused;
}

}  // namespace chicago
