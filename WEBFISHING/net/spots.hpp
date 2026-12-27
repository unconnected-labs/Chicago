// what world.gd spawns on its ten second timer: fish spots, the meteor
#pragma once
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "physics/level.hpp"
#include "core/variant.hpp"

namespace chicago {

inline constexpr float kSpotRadius = 2.96385f;  // how close counts as on a fish spot
enum class SpotKind { Fish, Meteor, Cloud, TinyCloud, Portal, Metal };
struct Spot { SpotKind kind; Vec3 at; int life, age; float heading; std::string zone{}; };  // zone "": main
// the ones that are in that zone
std::vector<Spot> spots_in(const std::vector<Spot>& spots, const std::string& zone);

struct SpotField {
    std::vector<Spot> spots;
    int spawn_timer = 600, alien_cooldown = 6, metal_timer = 1200;
    float rain_chance = 0;

    void reset(std::mt19937& random);
    void spawn(SpotKind kind, Vec3 at, float heading, const std::string& zone = {});
    // one 60 hz tick of the host
    bool step(std::mt19937& random, const Level* main_zone);
    void wipe(Vec3 at);  // _wipe_actor: whoever hooks a fish from a spot uses it up
    Variant pack() const;
    void unpack(const Variant& list);  // from someone else: checked

private:
    bool spawn_tick(std::mt19937& random, const Level* main_zone);
};

}  // namespace chicago
