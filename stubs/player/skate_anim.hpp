// stands in for the generated header, which holds a mod author's models and is not published
#pragma once
#include <cstdint>

namespace chicago::skate_anim {

struct Key { float time, v[3]; };
struct Track { const Key* keys; int count; };
struct BoardAnim { float length; bool loop; Track move, turn; };
inline constexpr BoardAnim kBoard[9]{};
}  // namespace chicago::skate_anim
