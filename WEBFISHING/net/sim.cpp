#include "net/sim.hpp"

#include <algorithm>
#include <cmath>

namespace chicago {

Vec3 toward(Vec3 from, Vec3 to, float by) {
    const Vec3 d = to - from;
    const float l = length(d);
    return l <= by || l < 1e-6f ? to : from + d * (by / l);
}

namespace {

Variant vec(Vec3 v) { return Variant::vector3(v.x, v.y, v.z); }

bool number(const Variant& v, float& out) {
    if (v.type() != Variant::kReal && v.type() != Variant::kInt) return false;
    out = float(v.as_real());
    return std::isfinite(out);
}

// a high slope, too steep for the feet: not one to hop up
bool high_slope(const Level& level, const Body& body) {
    const Vec3 feet = body.position - Vec3{0, kFeet, 0};
    float gx = 0, gz = 0, high = 0, low = 0, surface = 0;
    level.slope(feet, gx, gz);
    const float steep = std::sqrt(gx * gx + gz * gz);
    if (steep <= kSlip) return false;
    if (level.ground_at(feet) == Level::Ground::Sand ||
        (level.water_surface(feet.x, feet.z, feet.y + 0.3f, surface) && feet.y - surface < 2.0f))
        return false;
    const Vec3 down = Vec3{-gx, 0, -gz} * (1 / steep);
    return level.floor_below(feet.x - down.x * 2, feet.z - down.z * 2, feet.y + 3, high) &&
           level.floor_below(feet.x + down.x * 2, feet.z + down.z * 2, feet.y + 0.3f, low) && high - low > 2;
}

bool vec(const Variant& v, Vec3& out) {
    if (v.type() != Variant::kVector3) return false;
    out = {v.x(), v.y(), v.z()};
    return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
}

}  // namespace

Variant MoveInput::pack() const {
    Variant out = Variant::array();
    out.items() = {Variant(std::int64_t(seq)), Variant(int(flags)), Variant(double(dx)),   Variant(double(dz)),
                   Variant(double(yaw)),       Variant(double(speed)), Variant(double(jump)), Variant(double(dive)),
                   Variant(double(load))};
    return out;
}

bool MoveInput::unpack(const Variant& data, MoveInput& out) {
    const auto& v = data.items();
    if (v.size() != 9 || v[0].type() != Variant::kInt || v[1].type() != Variant::kInt) return false;
    out.seq = std::uint32_t(v[0].as_int());
    out.flags = unsigned(v[1].as_int()) & 255u;
    if (!number(v[2], out.dx) || !number(v[3], out.dz) || !number(v[4], out.yaw) || !number(v[5], out.speed) ||
        !number(v[6], out.jump) || !number(v[7], out.dive) || !number(v[8], out.load))
        return false;
    out.dx = std::clamp(out.dx, -1.0f, 1.0f), out.dz = std::clamp(out.dz, -1.0f, 1.0f);
    // no faster for pressing two ways at once, or for saying a bigger number
    if (const float l = std::hypot(out.dx, out.dz); l > 1) out.dx /= l, out.dz /= l;
    out.speed = std::clamp(out.speed, 1.0f, kMostSpeed);
    out.jump = std::clamp(out.jump, 1.0f, kMostJump);
    out.dive = std::clamp(out.dive, 1.0f, kMostDive);
    out.load = std::clamp(out.load, 0.15f, 1.0f);
    return true;
}

Variant Mover::pack() const {
    Variant out = Variant::array();
    out.items() = {vec(body.position), vec(body.velocity), Variant(body.on_floor), vec(walk), vec(dive), vec(launch),
                   Variant(diving),    Variant(launched),  Variant(airtime),       Variant(climb),
                   Variant(std::int64_t(pads)), vec(push), Variant(double(boost)), Variant(double(speed)), Variant(rail), Variant(double(way)), Variant(wall),
                   Variant(jumped),    Variant(grinding),  Variant(kicked), Variant(hang)};
    return out;
}

bool Mover::unpack(const Variant& data) {
    const auto& v = data.items();
    if (v.size() != 21) return false;
    Mover m = *this;
    if (!vec(v[0], m.body.position) || !vec(v[1], m.body.velocity) || !vec(v[3], m.walk) || !vec(v[4], m.dive) ||
        !vec(v[5], m.launch))
        return false;
    m.body.on_floor = v[2].as_int() != 0;
    m.diving = v[6].as_int() != 0, m.launched = v[7].as_int() != 0;
    m.airtime = int(v[8].as_int()), m.climb = int(v[9].as_int());
    m.pads = std::uint64_t(v[10].as_int());
    if (!vec(v[11], m.push) || !number(v[12], m.boost) || !number(v[13], m.speed) || !number(v[15], m.way)) return false;
    m.rail = int(v[14].as_int()), m.wall = int(v[16].as_int());
    m.jumped = v[17].as_int() != 0, m.grinding = v[18].as_int() != 0, m.kicked = v[19].as_int() != 0;
    m.hang = int(v[20].as_int());
    *this = m;
    return true;
}

// anywhere between a rider's middle and thier feet
bool rider_in(const Level& level, Vec3 at, int kind) {
    for (float down = 0; down < kFeet; down += 0.3f)
        if (level.in_area(at - Vec3{0, down, 0}, kind)) return true;
    return false;
}

// how far up from the soles the water has to come to drown: the cats neck
constexpr float kNeck = 0.85f;

// a water area up to the neck. a few points up to the top of the head, some areas are very thin
static bool neck_deep(const Level& level, Vec3 feet) {
    for (float up = kNeck; up < 1.5f; up += 0.2f)
        if (level.water_at(feet + Vec3{0, up, 0})) return true;
    // or ankle deep in the area while its drawn over the neck, some islands water sits higher than that
    float surface = 0, ground = 0;
    if (!level.water_at(feet + Vec3{0, 0.3f, 0}) || !level.water_surface(feet.x, feet.z, feet.y + 2.5f, surface)) return false;
    return surface - feet.y > kNeck && !(level.floor_below(feet.x, feet.z, surface, ground) && ground > feet.y + 0.3f);
}

// water drawn over a player's feet by more than the level allows
static bool too_deep(const Level& level, Vec3 feet) {
    float surface = 0, ground = 0;
    if (level.wade <= 0 || !level.water_surface(feet.x, feet.z, feet.y + 2.5f, surface)) return false;
    if (surface - feet.y <= level.wade) return false;
    // not where there is a floor between: that water is over their heads' floor
    return !(level.floor_below(feet.x, feet.z, surface, ground) && ground > feet.y + 0.3f);
}

void prepare_island(Level& level, const std::filesystem::path& assets) {
    level.wade = kNeck;
    level.load_marks(assets / "skate_map.txt");
}

Moved step_move(const Level& level, Mover& m, const MoveInput& in) {
    Moved out;
    Body& body = m.body;
    const bool held = in.flags & MoveInput::kHeld;
    const bool sneak = in.flags & MoveInput::kSneaking, sprint = in.flags & MoveInput::kSprinting;
    const Vec3 forward{-std::sin(in.yaw), 0, -std::cos(in.yaw)};
    if (in.flags & MoveInput::kHalted) m.walk = {};
    if (in.flags & MoveInput::kTripping) {
        m.diving = true;
        m.dive = forward * (kDive * in.dive * 0.35f);
        body.velocity.y += kJump * 0.5f * in.dive;
        body.on_floor = false;
    }
    // stepping on in the air: the dive or the mushroom's throw is over
    if (in.flags & MoveInput::kSkating && m.speed <= 0 && !body.on_floor && (m.diving || m.launched || length(m.launch) < 0.01f)) {
        m.walk = m.walk + Vec3{m.dive.x + m.launch.x, 0, m.dive.z + m.launch.z};
        m.dive = m.launch = {};
        m.diving = m.launched = false;
        m.jumped = true;
    }
    // a board rolls wherever it points, and carries no drink's or load's change
    const bool skating = in.flags & MoveInput::kSkating && !m.diving && length(m.launch) < 0.01f;
    if (!skating) m.push = {}, m.boost = m.speed = 0, m.rail = -1, m.wall = m.hang = 0, m.jumped = m.grinding = m.kicked = false;
    if (skating) {
        if (rider_in(level, body.position, 1)) m.boost = kBoost;
        if (m.speed <= 0) m.speed = std::clamp(std::hypot(m.walk.x, m.walk.z), 2.0f, kSkateTop);  // stepping on
        // speed builds by itself, slowly
        if (m.speed < kSkateTop) m.speed = std::min(m.speed + kSkateGain * kStep, kSkateTop);
        else m.speed = std::max(m.speed - 3 * kStep, kSkateTop);
    }

    // locked on to a rail: along it until it ends or they jump
    if (skating && m.rail >= 0 && m.rail < int(level.rails.size())) {
        const float going = std::max(m.speed, kGrind) + m.boost;
        Level::Rail rail = level.rails[std::size_t(m.rail)];
        Vec3 d = rail.b - rail.a;
        float size = std::max(length(d), 1e-3f);
        float along = dot(body.position - Vec3{0, kFeet, 0} - rail.a, d) / size + m.way * going * kStep;
        Vec3 heading = d * (m.way / size);
        const bool leaps = in.flags & MoveInput::kJumping;
        bool off = leaps;
        if (!off && (along < 0 || along > size)) {
            const Vec3 end = along > size ? rail.b : rail.a;
            const int next = level.rail_after(m.rail, end);
            if (next >= 0) {
                m.rail = next;
                rail = level.rails[std::size_t(next)];
                d = rail.b - rail.a, size = std::max(length(d), 1e-3f);
                const bool from_a = length(rail.a - end) < length(rail.b - end);
                m.way = from_a ? 1.0f : -1.0f;
                along = from_a ? 0 : size;
                heading = d * (m.way / size);
            } else {
                off = true;
            }
        }
        if (!off) {
            body.position = rail.a + d * (along / size) + Vec3{0, kFeet, 0};
            body.velocity = heading * going;
            body.on_floor = true;
            m.walk = out.flat = {heading.x * going, 0, heading.z * going};
            m.grinding = true, m.jumped = m.kicked = false;
            m.airtime = 0;
            m.speed = std::max(m.speed, kGrind);
            return out;
        }
        // off it, flying: a jump, or the small lift of running out of rail
        m.rail = -1;
        m.grinding = false, m.jumped = true;
        m.walk = {heading.x * going, 0, heading.z * going};
        m.speed = std::max(m.speed, kGrind);
        body.on_floor = false;
        body.velocity.y = leaps ? kSkateJump : std::max(heading.y * going, 0.0f) + 4;
        out.jumped = leaps;
        m.airtime = 7;  // no second jump out of this one
    }
    const Vec3 direction = skating ? forward : Vec3{in.dx, 0, in.dz};
    float speed = sprint ? kSprint * in.speed : sneak ? kSneak : in.flags & MoveInput::kWalking ? kSlow : kWalk;
    speed *= in.load;  // player.gd speed_mult
    if (skating) {
        speed = (m.grinding ? std::max(m.speed, kGrind) : m.speed) + m.boost;
        m.boost = std::max(m.boost - 0.05f, 0.0f);
    }
    if (m.diving) speed = 0;

    float fall = body.velocity.y;
    if (body.on_floor) {
        fall = -0.5f;
        if (m.diving && length(m.dive) <= 0.05f) m.diving = false;
    } else {
        fall -= kGravity * kStep;
    }
    // qol thing: a jump pressed a moment after walking off an edge is still a jump, not a dive
    m.airtime = body.on_floor ? 0 : m.airtime + 1;
    if (skating && m.wall != 0) fall += 0.43f;  // a ridden wall all but holds them up
    if (skating && m.wall != 0 && !body.on_floor && in.flags & MoveInput::kJumping) {
        // off the wall: out from it and up, to catch the next one
        const Vec3 right{std::cos(in.yaw), 0, -std::sin(in.yaw)};
        m.push = right * (-9.0f * float(m.wall));
        m.wall = 0;
        m.hang = -14;
        m.kicked = true;
        fall = 11;
        out.jumped = true;
    } else if (in.flags & MoveInput::kJumping && !(body.on_floor && high_slope(level, body))) {
        if (body.on_floor || (m.airtime <= 6 && body.velocity.y <= 0 && !m.diving)) {
            fall = !skating                          ? kJump * in.jump
                   : rider_in(level, body.position, 2) ? 25.0f
                   : m.boost > 0                     ? 20.0f
                                                     : kSkateJump;
            m.diving = false;
            if (skating) m.jumped = true, m.grinding = false;
            out.jumped = true;
        } else if (!m.diving && !skating) {
            m.diving = true;
            m.dive = forward * (kDive * in.dive);
            fall += kJump * 0.5f * in.dive;
            out.dived = true;
        }
    }

    // a board goes at once where it points
    if (skating && body.on_floor) m.walk = direction * speed;
    else m.walk = toward(m.walk, direction * speed, kStep * kAccel * (body.on_floor ? 1.0f : 0.35f));
    // QoL, none of it in the orignal, about the slope underfoot
    float gx = 0, gz = 0;
    if (body.on_floor) level.slope(body.position - Vec3{0, kFeet, 0}, gx, gz);
    const float steep = std::sqrt(gx * gx + gz * gz);
    const bool hill = out.hill = m.diving && steep > 0.05f;
    Vec3 step = m.walk, drift{};
    // beaches hold: sand, and whatever lies low beside the water
    bool beach = false;
    if (steep > 0.15f) {
        const Vec3 feet = body.position - Vec3{0, kFeet, 0};
        float surface = 0;
        beach = level.ground_at(feet) == Level::Ground::Sand ||
                (level.water_surface(feet.x, feet.z, feet.y + 0.3f, surface) && feet.y - surface < 2.0f);
    }
    bool climbing = false;
    if (!m.diving && !beach && !skating && steep > 0.15f) {
        const Vec3 down = Vec3{-gx, 0, -gz} * (1 / steep);
        const float along = dot(m.walk, down);
        if (along < 0) step = m.walk * (1 / (1 + 0.6f * steep));
        // only a slope with some heigth to it: a shop's short ramp holds
        bool tall = false;
        if (steep > kSlip) {
            const Vec3 feet = body.position - Vec3{0, kFeet, 0};
            float high = 0, low = 0;
            tall = level.floor_below(feet.x - down.x * 2, feet.z - down.z * 2, feet.y + 3, high) &&
                   level.floor_below(feet.x + down.x * 2, feet.z + down.z * 2, feet.y + 0.3f, low) && high - low > 2;
        }
        climbing = tall && along < -0.5f && !sneak && !held;
        if (tall) {
            // up a high slope the feet hold for a moment, then go
            if (climbing && m.climb >= 20) {
                m.diving = true;
                m.dive = down * 4;
                m.walk = step = {};
                out.slid = true;
            } else if (along > kSlow * 1.2f && !sneak && !held) {
                m.diving = true;
                m.dive = down * (along + 1);
                m.walk = step = {};
                out.slid = true;
            } else {
                drift = down * ((steep - kSlip) * 8);
            }
        }
    }
    // a hop does not start the count again
    m.climb = m.diving ? 0 : climbing ? m.climb + 1 : body.on_floor ? 0 : m.climb;
    if (hill) {
        m.dive = m.dive - Vec3{gx, 0, gz} * (kGravity * kStep / std::sqrt(1 + steep * steep));
        if (const float v = length(m.dive); v > kTopSlide) m.dive = m.dive * (kTopSlide / v);
    }
    const Vec3 flat = out.flat = step + m.dive + m.launch + drift + m.push;
    m.push = toward(m.push, {}, kStep * 9);
    // keep to the ground on the way down rather than hopping off it
    if (body.on_floor && fall <= 0 && steep > 0.05f) fall = std::min(fall, gx * flat.x + gz * flat.z - 0.5f);
    body.velocity = {flat.x, fall, flat.z};
    const bool was_airborne = !body.on_floor;
    const Vec3 before = body.position;
    level.move(body, kStep);
    // running into a wall at speed stops the speed that went into it
    if (length(flat) > kSprint) {
        const Vec3 lost{flat.x - (body.position.x - before.x) / kStep, 0,
                        flat.z - (body.position.z - before.z) / kStep};
        if (const float l = length(lost); l > 3) {
            const Vec3 into = lost * (1 / l);
            for (Vec3* v : {&m.dive, &m.launch, &m.walk})
                if (const float along = dot(*v, into); along > 0) *v = *v - into * along;
        }
    }
    out.landed = was_airborne && body.on_floor;
    out.fall = fall;
    // ridden into smth: stopped, and off (the game throws them)
    bool on_cap = false;  // a mushroom is not a wall
    for (const Box& box : level.bouncers)
        on_cap |= Box{box.lo - Vec3{kRadius + 0.3f, kFeet + 0.3f, kRadius + 0.3f}, box.hi + Vec3{kRadius + 0.3f, kFeet, kRadius + 0.3f}}
                      .contains(body.position);
    if (skating && speed > 5 && m.wall == 0 && !on_cap &&
        std::hypot(body.position.x - before.x, std::max(body.position.y - before.y, 0.0f), body.position.z - before.z) <
            speed * kStep * 0.6f) {
        // stopped dead
        m.speed = 0.01f, m.boost = 0;
        m.walk = m.push = {};
        out.bumped = true;
    }
    // coming down on or by a rail catches it
    if (skating && was_airborne && fall <= 4 && m.airtime > 3) {
        const int found = level.rail_under(body.position - Vec3{0, kFeet, 0});
        if (found >= 0) {
            const Level::Rail& rail = level.rails[std::size_t(found)];
            const Vec3 d = rail.b - rail.a;
            const float t = dot(body.position - Vec3{0, kFeet, 0} - rail.a, d) / std::max(dot(d, d), 1e-6f);
            body.position = rail.a + d * t + Vec3{0, kFeet, 0};
            body.on_floor = true;
            m.rail = found;
            m.way = dot(forward, d) >= 0 ? 1.0f : -1.0f;
            m.grinding = true, m.jumped = m.kicked = false, m.wall = 0, m.push = {};
            m.airtime = 0;
            out.landed = true;
            return out;
        }
    }
    if (skating && body.on_floor) {
        // a landing takes speed with it, the harder the more
        if (out.landed && m.airtime > 3) m.speed -= m.speed * std::clamp((-fall - 8) * 0.014f, 0.0f, 0.35f);
        // down on the map's own ground the ride is plain
        if (level.plain_floor(body.position - Vec3{0, kFeet, 0})) {
            if (out.landed && m.airtime > 2) m.grinding = false;
            else if (!out.landed) m.grinding = false;
        } else if (out.landed && m.airtime > 10) {
            m.grinding = true;
        }
        m.jumped = m.kicked = false, m.wall = m.hang = 0, m.push = {};
    } else if (skating) {
        if (m.grinding && !m.jumped) m.jumped = true;  // off the end of a rail
        if (m.hang < 0) ++m.hang;
        int side = 0;
        Vec3 out_of{};  // from the wall
        if (m.jumped && m.hang >= 0 && m.hang < 100) {
            const Vec3 at = body.position - Vec3{0, 0.55f, 0};
            const Vec3 right{std::cos(in.yaw), 0, -std::sin(in.yaw)};
            // beside, or coming in a little ahead or behind
            for (const float ahead : {0.0f, 0.5f, -0.4f}) {
                for (const int s : {m.wall < 0 ? -1 : 1, m.wall < 0 ? 1 : -1})
                    if (level.plain_wall(at, at + (right * float(s) + forward * ahead) * 0.95f, &out_of)) {
                        side = s;
                        break;
                    }
                if (side) break;
            }
        }
        if (side) {
            if (!m.wall) {
                body.velocity.y = std::max(body.velocity.y, 2.5f);  // caught: a little lift
                m.hang = 0;
            }
            ++m.hang;
            // along the wall, and held to it
            const Vec3 along = m.walk - out_of * dot(m.walk, out_of);
            if (const float size = length(along); size > 1) m.walk = along * (std::max(m.speed, 4.0f) / size);
            m.push = out_of * -1.5f;
        } else if (m.wall) {
            m.hang = -8;
        }
        m.wall = side;
    }
    // coming down into a slide adds to it: what a mushroom threw you with is not lost
    if (out.landed && m.diving && fall < -8) {
        m.dive = m.dive + Vec3{m.launch.x, 0, m.launch.z};
        const Vec3 way = length(m.dive) > 0.5f ? m.dive * (1 / length(m.dive)) : forward;
        m.dive = m.dive + way * (-fall * 0.3f);
        if (const float v = length(m.dive); v > kTopSlide) m.dive = m.dive * (kTopSlide / v);
    }
    // a hard landing turns into a dive
    if (out.landed && fall <= -12 && !m.diving && !skating && in.jump <= 1) {
        m.diving = true;
        m.dive = forward * (length(Vec3{m.launch.x, fall, m.launch.z}) * 0.2f);
    }
    if (body.on_floor) m.launch = {}, m.launched = false;
    m.dive = toward(m.dive, {}, kStep * kAccel * (!body.on_floor ? 0.02f : hill ? 0.06f : 0.2f));
    if (!m.diving) m.dive = {};

    // _mushroom_bounce, as the area sees the capsule come in
    for (std::size_t i = 0; i < level.bouncers.size() && i < 64; ++i) {
        const Box& box = level.bouncers[i];
        const Box reach{box.lo - Vec3{kRadius, kFeet, kRadius}, box.hi + Vec3{kRadius, kFeet, kRadius}};
        const bool inside = reach.contains(body.position);
        const std::uint64_t bit = std::uint64_t(1) << i;
        if (inside && !(m.pads & bit)) {
            if (skating) {  // still on the board, at its own speed
                m.jumped = true, m.grinding = false, m.rail = -1, m.wall = m.hang = 0, m.airtime = 7;
            } else {
                m.launch = direction * 16.0f;
                m.launched = true;
            }
            body.velocity.y = 32;
            body.on_floor = false;
            out.bounced = int(i);
        }
        m.pads = inside ? m.pads | bit : m.pads & ~bit;
    }
    return out;
}

bool safe_ground(const Level& level, const Mover& m) {
    const Body& body = m.body;
    if (!body.on_floor || level.water_at(body.position)) return false;
    float over = 0;
    const Vec3 sole = body.position - Vec3{0, kFeet, 0};
    if (level.wade > 0 && level.water_surface(sole.x, sole.z, sole.y + 2.5f, over) && over > sole.y + 0.1f) return false;
    float y = 0;
    for (const auto& [dx, dz] : {std::pair{0.6f, 0.0f}, {-0.6f, 0.0f}, {0.0f, 0.6f}, {0.0f, -0.6f}})
        if (!level.floor_below(body.position.x + dx, body.position.z + dz, body.position.y, y) ||
            body.position.y - y >= 2)
            return false;
    // never ground under watter, nor a slope that leads back in
    float gx = 0, gz = 0;
    level.slope(body.position - Vec3{0, kFeet, 0}, gx, gz);
    if (m.diving || gx * gx + gz * gz >= 0.04f) return false;
    for (const auto& [dx, dz] : {std::pair{0.0f, 0.0f}, {0.6f, 0.0f}, {-0.6f, 0.0f}, {0.0f, 0.6f}, {0.0f, -0.6f}})
        if (level.water_at(body.position + Vec3{dx, 0.3f - kFeet, dz})) return false;
    return true;
}

bool drowned(const Level& level, const Mover& m) {
    return neck_deep(level, m.body.position - Vec3{0, kFeet, 0}) || too_deep(level, m.body.position - Vec3{0, kFeet, 0}) ||
           m.body.position.y < m.safe.y - (level.transport.zone.empty() ? 60.0f : 14.0f);
}

void place_mover(const Level& level, Mover& m, const std::string& spawn) {
    auto found = level.spawns.find(spawn);
    if (found == level.spawns.end()) found = level.spawns.find("start");
    Vec3 at = found == level.spawns.end() ? Vec3{} : found->second;
    // an entrance marker may sit a little into the ground (the tiny island's does)
    if (float ground = 0; level.floor_below(at.x, at.z, at.y + 0.5f, ground) && ground > at.y - kFeet)
        at.y = ground + kFeet + 0.01f;
    m = Mover{};
    m.body.position = m.safe = m.entry = at;
}

void respawn_mover(Mover& m) {
    // under again from the same place: that place is no good, so the way in
    if (length(m.safe - m.drowned_at) < 0.5f) m.safe = m.entry;
    m.drowned_at = m.safe;
    m.body = {m.safe, {}, false};
    m.walk = m.dive = m.launch = {};
    m.diving = false;
}

bool punch_mover(Mover& m, Vec3 from, float yaw, bool super) {
    Vec3 away = m.body.position - from;
    const float distance = length(away);
    const Vec3 facing{-std::sin(yaw), 0, -std::cos(yaw)};
    if (distance >= 2.5f || dot(away, facing) <= 0) return false;
    // _punched puts the throw in gravity_vec
    away = away * ((super ? 12.0f : 4.0f) / std::max(distance, 0.01f));
    m.launch = {away.x, 0, away.z};
    m.body.velocity.y = super ? 24.0f : 8.0f;
    m.body.on_floor = false;
    return true;
}

}  // namespace chicago
