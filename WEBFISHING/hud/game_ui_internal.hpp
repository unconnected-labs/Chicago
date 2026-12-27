// what the ui_*.cpp files share
#pragma once
#include "hud/game_ui.hpp"
#include <algorithm>
#include <cmath>
#include <SDL3/SDL.h>

namespace chicago {

inline constexpr float kDegrees = 3.14159265f / 180;
inline constexpr Color kPanel = rgb(0.835294f, 0.666667f, 0.45098f);
struct BaitIcon { const char *id, *icon; };
inline constexpr BaitIcon kBaitIcons[]{{"worms", "2"},    {"cricket", "3"},  {"leech", "4"},       {"minnow", "5"},
                                {"squid", "6"},    {"nautilus", "7"}, {"gildedworm", "25"}};


inline std::vector<std::string> wrap(const Font& font, const std::string& text, float width) {
    std::vector<std::string> lines{""};
    std::string word;
    auto flush = [&] {
        if (word.empty()) return;
        const std::string longer = lines.back().empty() ? word : lines.back() + " " + word;
        if (!lines.back().empty() && font.width(longer) > width) lines.push_back(word);
        else lines.back() = longer;
        word.clear();
    };
    for (const char c : text) {
        if (c == ' ') flush();
        else if (c == '\n') flush(), lines.emplace_back();
        else word += c;
    }
    flush();
    return lines;
}

}  // namespace chicago
