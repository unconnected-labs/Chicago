// the player's movement, with nothing of the window in it
#pragma once
#include <cstdint>

#include "physics/level.hpp"
#include "core/variant.hpp"

namespace chicago {

// player.gd
inline constexpr float kWalk = 3.2f, kSlow = 1.0f, kSprint = 6.44f, kSneak = 1.3f, kJump = 6.0f, kDive = 9.0f;
// a board's speeds, well above the mod's 6.25. nothing pushes or brakes it
inline constexpr float kSkateTop = 15, kSkateGain = 6.0f, kGrind = 12, kBoost = 8, kSkateJump = 13.5f;
inline constexpr float kSlip = 0.6f, kTopSlide = 20;  // gradient where feet give, u/s
inline constexpr float kAccel = 64, kGravity = 32, kStep = 1.0f / 60.0f;
// the most any drink gives
inline constexpr float kMostSpeed = 4, kMostJump = 4, kMostDive = 3.5f;

Vec3 toward(Vec3 from, Vec3 to, float by);

// what the player asked for in one tick
struct MoveInput {
    enum : unsigned { kSprinting = 1, kSneaking = 2, kWalking = 4, kJumping = 8, kTripping = 16,
                      kHeld = 32,    // an emote holds the feet
                      kHalted = 64,  // hands on the guitar
                      kSkating = 128 };  // on a board: rolls the way it faces
    std::uint32_t seq = 0;
    unsigned flags = 0;
    float dx = 0, dz = 0;  // the way, on the ground
    float yaw = 0;         // which way the player faces
    float speed = 1, jump = 1, dive = 1;  // what drinks add
    float load = 1;  // what a heavy thing in hand leaves of the speed

    Variant pack() const;
    static bool unpack(const Variant& data, MoveInput& out);  // clamped to what is possible
};

// everything about a player that movement carries from tick to tick
struct Mover {
    Body body;
    Vec3 walk{}, dive{}, launch{};
    // a board's: what a wall was kicked off with, a boost dying away, the wall ridden
    Vec3 push{};
    float boost = 0, speed = 0;
    int rail = -1;    // the one locked on to
    float way = 1;    // towards its far end, or back
    int wall = 0;
    int hang = 0;     // ticks on this wall, below 0, until another may be caught
    bool jumped = false, grinding = false, kicked = false;
    bool diving = false, launched = false;
    int airtime = 0;  // ticks since the floor was left
    int climb = 0;    // ticks spent going up a high slope
    std::uint64_t pads = 0;  // blue mushrooms being touched
    // somewhere to come back to after drowning, and the way in
    Vec3 safe{}, entry{}, drowned_at{1e9f, 0, 0};

    Variant pack() const;  // the moving parts, for a correction
    bool unpack(const Variant& data);
};

// what happened in a tick, for the sounds and the dust
struct Moved {
    bool jumped = false, dived = false, slid = false, landed = false, hill = false, bumped = false;
    int bounced = -1;  // the blue mushroom that threw
    float fall = 0;    // the speed it came down at
    Vec3 flat{};
};

Moved step_move(const Level& level, Mover& m, const MoveInput& in);
// what the island gets beyond its export: the ground a board goes by, from `assets`
void prepare_island(Level& level, const std::filesystem::path& assets);
bool rider_in(const Level& level, Vec3 at, int kind);  // a boost (1) or high jump (2) area
// firm ground with ground all round and no water near: worth remembering
bool safe_ground(const Level& level, const Mover& m);
bool drowned(const Level& level, const Mover& m);
void place_mover(const Level& level, Mover& m, const std::string& spawn);  // at a spawn point
void respawn_mover(Mover& m);
// _punched: thrown back and up by a glove at `from` facing `yaw`, if in reach
bool punch_mover(Mover& m, Vec3 from, float yaw, bool super);

}  // namespace chicago
