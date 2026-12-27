// constants and small helpers shared by the game_*.cpp files
#pragma once
#include "game/game.hpp"

#include <fstream>
#include <algorithm>
#include <filesystem>
#include <cmath>
#include <sstream>
#include <cstring>
#include "app/keys.hpp"

namespace chicago {

// player.gd
inline constexpr float kPi = 3.14159265f;
inline constexpr float kPivot = 0.354689f;  // cam_pivot above the player

inline float lerp_angle(float a, float b, float t) { return a + std::remainder(b - a, 2 * kPi) * t; }

// the size a PNG's header gives
inline void png_size(const std::string& path, int& w, int& h) {
    unsigned char head[24]{};
    std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(head), sizeof head);
    w = head[18] << 8 | head[19], h = head[22] << 8 | head[23];
}

inline float sine_out(float t) { return std::sin(t * kPi / 2); }
inline float sine_in(float t) { return 1 - std::cos(t * kPi / 2); }

struct Emote { const char *id, *emotion, *icon; };
// emote_wheel.tscn, row by row
inline constexpr Emote kEmotes[9]{{"emote_wave", "", "3"},          {"sit", "", "2"},
                           {"emote_love", "love", "8"},      {"emote_angry", "angry", "6"},
                           {"", "", ""},                     {"emote_sad", "sad", "5"},
                           {"emote_surprised", "surprised", "9"}, {"emote_cheer", "happy", "7"},
                           {"emote_bark", "bark_ready", "10"}};

// runs the creature's 0.65 s out of the dirt, and back in when the shop shuts
inline float bezier_track(const float* times, const float keys[][5], int count, float time) {
    if (time <= times[0]) return keys[0][0];
    if (time >= times[count - 1]) return keys[count - 1][0];
    int k = 0;
    while (time > times[k + 1]) ++k;
    const float t0 = times[k], t1 = times[k + 1];
    const float *p = keys[k], *q = keys[k + 1];
    auto bezier = [](float a, float b, float c, float d, float u) {
        const float v = 1 - u;
        return v * v * v * a + 3 * v * v * u * b + 3 * v * u * u * c + u * u * u * d;
    };
    float lo = 0, hi = 1;  // the curve is in time and value: find the time
    for (int i = 0; i < 16; ++i) {
        const float u = (lo + hi) / 2;
        (bezier(t0, t0 + p[3], t1 + q[1], t1, u) < time ? lo : hi) = u;
    }
    return bezier(p[0], p[0] + p[4], q[0] + q[2], q[0], lo);
}

// keys with flat handles a quarter of a second long, as most of these are
inline float eased_track(const float* times, const float* values, int count, float time) {
    float keys[16][5];
    for (int i = 0; i < count; ++i)
        keys[i][0] = values[i], keys[i][1] = -0.25f, keys[i][2] = 0, keys[i][3] = 0.25f, keys[i][4] = 0;
    return bezier_track(times, keys, count, time);
}

}  // namespace chicago
