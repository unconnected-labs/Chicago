// textured, tinted quads over a 3D view, on Vulkan 1.0 or OpenGL 3.3 (gpu.hpp)
#pragma once
#include <utility>
#include <map>
#include <SDL3/SDL.h>
#include "render/color.hpp"
#include <vulkan/vulkan.h>
#include <array>
#include <memory>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace chicago {

struct WorldData;
struct Vertex;
struct Material;
class Gpu;
using TextureId = std::size_t;

// pixels, origin top left
struct Quad {
    TextureId texture;
    float x, y, w, h;
    Color tint{};
    float u = 1.0f;        // fraction of the texture's width the quad shows, from the left
    float circle = -1.0f;  // >= 0: cut a transition circle of this size out of the quad
    // rounded box (a StyleBoxFlat): radius > 0, or a border on the top or bottom
    float radius = 0.0f, border_top = 0.0f, border_bottom = 0.0f;
    Color border{};
    float v0 = 0.0f, v1 = 1.0f;  // vertical part of the texture shown
    bool smooth = false;         // bilinear instead of nearest
    bool gradient = false;       // the title screen's bottom glow
    bool world = false;          // drawn into the 3D view, at its pixel size (names, bubbles)
    float u0 = 0.0f;             // left edge of the part of the texture shown
    float angle = 0.0f;          // radians clockwise about (x, y)
    // scissor rectangle in pixels
    float clip_x = 0.0f, clip_y = 0.0f, clip_w = 0.0f, clip_h = 0.0f;
};

class Renderer {
public:
    // the last world frame, for the performance overlay
    struct Stats { unsigned drawn = 0, batches = 0, triangles = 0; };
    Stats stats() const { return stats_; }
    static constexpr TextureId kWhite = 0;  // 1x1 white, for solid rectangles

    // what the window must be made with for one of the two
    static std::uint64_t window_flags(bool opengl);
    // the window's flags say which
    Renderer(SDL_Window* window, const std::string& shader_dir, bool allow_cpu = true);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // for phones: the world's and the menus' large pics are held at half size or less
    void set_lean() { lean_ = true; }
    bool lean() const { return lean_; }
    TextureId load_png(const std::string& path);  // sampled unfiltered, as in the orignal
    // full-screen art in a quarter of a byte to the pixel
    std::vector<TextureId> load_compressed(const std::vector<std::string>& paths);
    TextureId load_rgba(const void* pixels, std::uint32_t width, std::uint32_t height);
    void release(TextureId id);  // frees a texture, its id may be handed out again
    // the 3D backdrop, returns the texture it is rendered into
    TextureId load_world(const WorldData& data, const std::string& shader_dir, VkExtent2D size);
    void destroy_world();
    // moves the world's camera, z points backwards, as Godot's does
    void set_camera(const float (&position)[3], const float (&x)[3], const float (&y)[3], const float (&z)[3],
                    float fov);
    // moving meshes for the next frames, already in world space
    struct ActorDraw {
        std::uint32_t first_index, index_count, material;  // into set_actors' materials
        bool cull_back;
        bool blend = false;  // drawn over the rest, without writing depth
        bool preview = false;  // only in the wardrobe's own view
    };
    void set_actors(std::span<const Vertex> vertices, std::span<const std::uint32_t> indices,
                    std::span<const ActorDraw> draws, std::span<const Material> materials);
    // the wardrobe's viewport: the preview draws alone, on a clear background
    TextureId preview_texture() const;
    void set_preview_camera(const float (&position)[3], const float (&x)[3], const float (&y)[3],
                            const float (&z)[3], float fov, float aspect = 0);
    void set_world_time(float seconds) { world_time_ = seconds; }
    void resize_world(VkExtent2D size);  // the pixelised resolution
    void set_world_fog(float begin, float end);
    // how far off anything can still be told from the sky. past it nothing need be drawn
    float sight() const;
    // the sky, fog and light between the clear day (0) and the rain (1)
    struct Hour { float sky[3]{1, 1, 1}, ambient[3]{1, 1, 1}, sun = 1, night[3]{1, 1, 1}, scary = 0; };
    // a lamp after dark, cos_outer below -0.99: it shines every way
    struct Light { float at[3]{}, strength = 1, dir[3]{}, cos_outer = -1, rgb[3]{1, 1, 1}, range = 8; };
    static constexpr std::size_t kLights = 8;
    void set_lights(std::span<const Light> lights);
    void set_weather(float rain, const Hour& hour, float begin, float end);
    void set_water_low(bool low);  // the original's "Low Quality" water
    void set_vsync(bool on);
    VkExtent2D extent() const;
    // draws one frame, if capture_path is given, the frame is also saved as PNG
    void draw(Color clear, std::span<const Quad> quads, const char* capture_path = nullptr);

private:
    Stats stats_;
    struct WorldState;
    // the worlds' textures, kept from one zone to the next: most of them
    std::vector<TextureId> world_textures(const std::vector<std::pair<std::string, bool>>& wanted);
    void update_projection();

    std::unique_ptr<Gpu> gpu_;
    std::map<std::pair<std::string, bool>, TextureId> texture_cache_;
    std::shared_ptr<WorldState> world_;  // type is private to renderer_world.cpp
    float world_time_ = 0.0f;
    bool lean_ = false, water_low_ = false;
};

}  // namespace chicago
