// stands in for the generated header, which holds a mod author's models and is not published
#pragma once
#include <cstdint>

namespace chicago::nexus_models {
struct Bind { const char* bone; float columns[12]; };
struct Point { float position[3], normal[3]; std::uint8_t bone[4]; float weight[4]; };
struct Surface { std::uint32_t colour; const Point* points; int point_count; const std::uint16_t* index; int index_count; };
struct Mesh { const Surface* surfaces; int count; };
struct Item { const char* id; Mesh cat, dog; };
inline constexpr Bind kBinds[]{{"pelvis", {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}}};
inline constexpr Item kItems[]{{"", {nullptr, 0}, {nullptr, 0}}};
}  // namespace chicago::nexus_models
