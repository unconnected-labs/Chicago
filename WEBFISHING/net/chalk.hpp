// chalk drawings: what a canvas may hold, and how a world keeps them
#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>

#include "core/variant.hpp"

namespace chicago {

// cells of a tenth of a unit about a canvas's middle, each a colour 0-6
using Doodle = std::map<std::pair<int, int>, int>;
using Doodles = std::map<std::string, Doodle>;  // by "zone/canvas"

// on the round canvas, not just in the square about it
inline bool on_canvas(float radius, int x, int z) {
    return x >= -100 && x < 100 && z >= -100 && z < 100 &&
           std::hypot(float(x) + 0.5f, float(z) + 0.5f) <= radius * 10;
}

// one string a canvas, a character a cell: small, whatever is drawn
inline Variant pack_doodles(const Doodles& doodles) {
    Variant out = Variant::dictionary();
    for (const auto& [key, doodle] : doodles) {
        if (doodle.empty()) continue;
        std::string cells(200 * 200, '.');
        for (const auto& [at, color] : doodle)
            cells[std::size_t((at.second + 100) * 200 + at.first + 100)] = char('0' + color);
        out.set(key, Variant(cells));
    }
    return out;
}

inline Doodles unpack_doodles(const Variant& data) {
    Doodles out;
    for (const auto& [key, value] : data.pairs()) {
        if (out.size() >= 32 || key.as_string().size() > 64) continue;
        const std::string cells = value.as_string();
        if (cells.size() != 200 * 200) continue;
        Doodle& doodle = out[key.as_string()];
        for (int i = 0; i < 200 * 200; ++i)
            if (const char c = cells[std::size_t(i)]; c >= '0' && c <= '6')
                doodle[{i % 200 - 100, i / 200 - 100}] = c - '0';
    }
    return out;
}

}  // namespace chicago
