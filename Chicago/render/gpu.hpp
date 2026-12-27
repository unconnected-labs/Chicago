// what a graphics API has to do for the renderer
#pragma once
#include "render/renderer.hpp"
#include "render/world.hpp"

#include <algorithm>
#include <cmath>
#include <memory>

namespace chicago {

constexpr std::uint32_t kWorldTextures = 1024;
constexpr std::uint32_t kMaxTextures = 8192;
constexpr std::size_t kMaxActorVertices = 200'000, kMaxActorIndices = 900'000, kMaxActorMaterials = 1500;
constexpr std::uint32_t kTextureMipmaps = 1, kTextureRepeat = 2, kTextureFilter = 4;  // Godot's
constexpr VkExtent2D kPreviewSize{427, 600};

// std140, as `Frame` in world.glsl
struct FrameData {
    float view_proj[16], view[16], proj[16];
    float camera[4], fog[4], light_dir[4], light_color[4];
    float ambient[4];
    float options[4];  // x: low quality water
    float night[4];    // rgb, how many lamps
    float lamp_at[Renderer::kLights][4], lamp_to[Renderer::kLights][4], lamp_rgb[Renderer::kLights][4];
};

// a pic to send up: RGBA, or BC1 blocks
struct Pixels {
    const void* data = nullptr;
    std::size_t bytes = 0;
    std::uint32_t width = 0, height = 0;
    bool mipmaps = false, bc1 = false;
    bool smooth = false;  // drawn bilinear even when a quad does not ask
};

// a zone, ready to send up: its materials name textures by their place in `textures`
struct WorldMesh {
    std::span<const Vertex> vertices;
    std::span<const std::uint32_t> indices;
    std::span<const Instance> instances;
    std::span<const Material> materials;
    std::uint32_t first_actor_material = 0;
    std::vector<std::pair<TextureId, std::uint32_t>> textures;  // and Godot's flags
};

struct Draw {
    std::uint32_t first_index, index_count;
    std::int32_t vertex_offset;
    std::uint32_t first_instance, instance_count, material;
    bool cull_back, depth_write;
};

// one frame of the 3D view, `late` is drawn over `solid`, blended, and may read a copy of it
struct Scene {
    const FrameData* frame = nullptr;
    std::span<const Draw> solid, late;
    bool refracts = false;  // `late` has water that reads what is behind it
    std::span<const Vertex> actor_vertices;
    std::span<const std::uint32_t> actor_indices;
    std::span<const Material> actor_materials;
    std::span<const Draw> actor_solid, actor_late;
    const FrameData* preview = nullptr;  // the wardrobe's own view, when wanted
    std::span<const Draw> preview_draws;
};

class Gpu {
public:
    virtual ~Gpu() = default;
    virtual const char* name() const = 0;
    virtual bool block_compression() const = 0;
    virtual std::vector<TextureId> add(std::span<const Pixels> pictures) = 0;
    virtual void release(TextureId id) = 0;
    // `output` and `preview`: the textures the view and the wardrobe's are drawn into
    virtual void create_world(const WorldMesh& mesh, const std::string& shader_dir, VkExtent2D size,
                              TextureId& output, TextureId& preview) = 0;
    virtual void resize_world(VkExtent2D size) = 0;
    virtual void destroy_world() = 0;
    virtual void draw(const Scene* scene, Color clear, std::span<const Quad> quads, const char* capture_path) = 0;
    virtual void set_vsync(bool on) = 0;
    virtual VkExtent2D extent() const = 0;
};

std::unique_ptr<Gpu> make_vulkan(SDL_Window* window, const std::string& shader_dir, bool allow_cpu);
std::unique_ptr<Gpu> make_opengl(SDL_Window* window, const std::string& shader_dir);

// a quad as the quad shaders take it
struct Push { float rect[4], tint[4], params[4], box[4], border[4], src[4], skew[4]; };
static_assert(sizeof(Push) <= 128);

struct Clip { int x, y, w, h; };

// false when the quad is not for this pass or is scissored away
inline bool place_quad(const Quad& q, bool world_pass, bool have_world, VkExtent2D window, VkExtent2D target,
                       Push& push, Clip& clip) {
    // without a world loaded, everything goes on the window
    if (q.world != world_pass && (world_pass || have_world)) return false;
    const float sx = 2.0f / float(window.width), sy = 2.0f / float(window.height);
    const float mode = q.gradient ? 2.0f : (q.radius > 0 || q.border_top > 0 || q.border_bottom > 0) ? 1.0f : 0.0f;
    const float c = std::cos(q.angle), s = std::sin(q.angle);
    push = {{q.x * sx - 1.0f, q.y * sy - 1.0f, q.w * c * sx, q.h * c * sy},
            {q.tint.r, q.tint.g, q.tint.b, q.tint.a},
            {q.u, q.circle, q.v0, q.v1},
            {q.w, q.h, q.radius, mode},
            {q.border.r, q.border.g, q.border.b, q.border_top > 0 ? -q.border_top : q.border_bottom},
            {q.u0, 0, 0, 0},
            {-q.h * s * sx, q.w * s * sy, 0, 0}};
    clip = {0, 0, int(target.width), int(target.height)};
    if (q.clip_w > 0) {
        const int left = std::max(int(std::lround(q.clip_x)), 0), top = std::max(int(std::lround(q.clip_y)), 0);
        const int right = std::min(int(std::lround(q.clip_x + q.clip_w)), int(window.width));
        const int bottom = std::min(int(std::lround(q.clip_y + q.clip_h)), int(window.height));
        if (right <= left || bottom <= top) return false;
        clip = {left, top, right - left, bottom - top};
    }
    return true;
}

}  // namespace chicago
