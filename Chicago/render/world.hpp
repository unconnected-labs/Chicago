// CPU side of the title-screen world: loads the pack written by tools/godot_export.gd and keeps
// only what the static title camera can see
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace chicago {

enum class Kind : std::uint32_t { Spatial, Wobble, Water, Waterfall, Pulse, Flag, Bob, Ghost, Plain, Skin };

// std430, matches material in world.glsl
struct Material {
    float albedo[4]{1, 1, 1, 1};
    float albedo2[4]{};
    float uv_scale[4]{1, 1, 1, 1};  // w: triplanar sharpness
    float uv_offset[4]{};
    float p[4][4]{};                // per-kind parameters
    std::uint32_t kind = 0, flags = 0;
    std::int32_t tex[4]{-1, -1, -1, -1};
    std::uint32_t pad[2]{};
};
static_assert(sizeof(Material) == 160);

inline constexpr std::uint32_t kTriplanar = 1, kWorldTriplanar = 2, kUnshaded = 4, kBillboard = 8, kOnTop = 16, kPool = 32, kGlow = 64;  // kGlow: its own light, night or not

struct Vertex { float position[3], normal[3], uv[2]; std::uint32_t color; };
struct Instance { float rows[3][4]; };  // 3x4 model matrix, row major

// drawing order
enum class Pass : std::uint8_t { Opaque, Cutout, Water, Ghost };

struct Batch {
    std::uint32_t first_index, index_count;
    std::int32_t vertex_offset;
    std::uint32_t first_instance, instance_count, material;
    bool cull_back;
    Pass pass;
    float distance;        // for back to front ordering
};

struct Camera { float position[3], x[3], y[3], z[3], fov, near, far; };

struct WorldData {
    Camera camera{};
    float fog_color[3]{}, fog_begin = 0, fog_end = 0;
    float ambient[3]{};  // linear
    float light_dir[3]{}, light_color[3]{};  // linear, negative for a subtractive light
    std::vector<std::uint32_t> texture_flags;  // Godot Texture.flags
    std::vector<std::filesystem::path> texture_files;
    std::vector<Material> materials;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Instance> instances;
    std::vector<Batch> batches;  // by pass, then back to front
};

// the title screen's world: only what its still camera sees
WorldData load_world(const std::filesystem::path& pack);

// a whole zone, no culling: the camera moves
WorldData load_zone(const std::filesystem::path& zone_dir);

}  // namespace chicago
