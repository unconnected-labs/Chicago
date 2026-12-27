// the 3D view's half that no graphics API is in: the camera, the weather
#include "render/renderer.hpp"
#include "render/gpu.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

namespace chicago {
namespace {

void multiply(float* out, const float* a, const float* b) {  // column major
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) {
            float sum = 0;
            for (int k = 0; k < 4; ++k) sum += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = sum;
        }
}

// what a batch covers, so what the camera cannot see is not drawn
struct Bound { float x = 0, y = 0, z = 0, radius = 1e9f, far = 1e9f; };

// instances spread over the map (grass, trees) are split into squares of this size
constexpr float kSquare = 24;

void split_and_bound(const WorldData& data, std::vector<Instance>& instances, std::vector<Batch>& batches,
                     std::vector<Bound>& bounds) {
    auto square = [](const Instance& i) {
        return std::pair{std::floor(i.rows[0][3] / kSquare), std::floor(i.rows[2][3] / kSquare)};
    };
    for (const Batch& batch : data.batches) {
        const auto first = instances.begin() + batch.first_instance, last = first + batch.instance_count;
        // surfaces of one mesh share their instances
        std::stable_sort(first, last, [&](const Instance& a, const Instance& b) { return square(a) < square(b); });
        float lo[3]{1e9f, 1e9f, 1e9f}, hi[3]{-1e9f, -1e9f, -1e9f};
        for (std::uint32_t i = 0; i < batch.index_count; ++i) {
            const Vertex& v = data.vertices[std::size_t(std::int64_t(data.indices[batch.first_index + i]) + batch.vertex_offset)];
            for (int c = 0; c < 3; ++c) lo[c] = std::min(lo[c], v.position[c]), hi[c] = std::max(hi[c], v.position[c]);
        }
        float centre[3], reach = 0, out = 0;
        for (int c = 0; c < 3; ++c) {
            centre[c] = (lo[c] + hi[c]) / 2;
            reach += (hi[c] - lo[c]) * (hi[c] - lo[c]) / 4;
            out += centre[c] * centre[c];
        }
        reach = std::sqrt(reach), out = std::sqrt(out);
        const bool turned = data.materials[batch.material].flags & kBillboard;
        for (std::uint32_t at = batch.first_instance, end = at + batch.instance_count; at < end;) {
            std::uint32_t next = at + 1;
            while (next < end && square(instances[next]) == square(instances[at])) ++next;
            float low[3]{1e9f, 1e9f, 1e9f}, high[3]{-1e9f, -1e9f, -1e9f}, widest = 0;
            for (std::uint32_t i = at; i < next; ++i) {
                const auto& m = instances[i].rows;
                float scale = 0;
                for (int column = 0; column < 3; ++column)
                    scale = std::max(scale, std::sqrt(m[0][column] * m[0][column] + m[1][column] * m[1][column] +
                                                      m[2][column] * m[2][column]));
                float away = 0, world[3];
                for (int c = 0; c < 3; ++c) {
                    world[c] = m[c][0] * centre[0] + m[c][1] * centre[1] + m[c][2] * centre[2] + m[c][3];
                    low[c] = std::min(low[c], world[c]), high[c] = std::max(high[c], world[c]);
                    away += (world[c] - m[c][3]) * (world[c] - m[c][3]);
                }
                widest = std::max(widest, reach * scale + (turned ? std::sqrt(away) + out + reach : 0));
            }
            float spread = 0;
            for (int c = 0; c < 3; ++c) spread += (high[c] - low[c]) * (high[c] - low[c]) / 4;
            Batch part = batch;
            part.first_instance = at, part.instance_count = next - at;
            batches.push_back(part);
            // 3 over: waves, wind and flags move vertices in the shader
            bounds.push_back({(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2,
                              std::sqrt(spread) + widest + 3,
                              // grass and flowers, under a unit across
                              batch.pass == Pass::Cutout && reach < 0.8f ? 90.0f : 1e9f});
            at = next;
        }
    }
}

}  // namespace

struct Renderer::WorldState {
    // the camera, hour and lamps as the next frame will have them
    FrameData frame{};
        FrameData day{};  // as loaded, before any weather
    std::vector<Vertex> actor_vertices;
    std::vector<std::uint32_t> actor_indices;
    std::vector<Renderer::ActorDraw> actor_draws;
    std::vector<Material> actor_materials;
    std::uint32_t first_actor_material = 0;
    std::vector<int> remap;
    std::vector<Batch> batches;
    std::vector<Bound> bounds;  // one for each batch
    std::vector<Draw> solid, late, actor_solid, actor_late, preview_draws;
    FrameData preview_frame{};
    bool previewing = false;
    VkExtent2D size{};
    TextureId output = 0, preview = 0;
    float fov = 70, near = 0.05f, far = 100;
};

TextureId Renderer::load_world(const WorldData& data, const std::string& shader_dir, VkExtent2D size) {
    destroy_world();
    world_ = std::make_shared<WorldState>();
    WorldState& w = *world_;
    std::vector<Instance> instances = data.instances;
    split_and_bound(data, instances, w.batches, w.bounds);
    w.fov = data.camera.fov;
    w.near = data.camera.near;
    w.far = data.camera.far;
    w.size = size;

    // only the textures a visible material uses
    std::vector<int> remap(data.texture_flags.size(), -1);
    std::vector<std::uint32_t> wanted;
    for (const Batch& batch : data.batches)
        for (int t : data.materials[batch.material].tex)
            if (t >= 0 && remap.at(t) < 0) { remap[t] = int(wanted.size()); wanted.push_back(t); }
    // moving things may use materials no batch does
    std::vector<bool> used(data.materials.size(), false);
    for (const Batch& batch : data.batches) used[batch.material] = true;
    for (std::size_t i = 0; i < data.materials.size(); ++i)
        for (int t : data.materials[i].tex)
            if (!used[i] && t >= 0 && remap.at(t) < 0) { remap[t] = int(wanted.size()); wanted.push_back(t); }
    if (wanted.size() > kWorldTextures) throw std::runtime_error("too many world textures");
    std::vector<Material> materials = data.materials;
    for (Material& m : materials)
        for (int& t : m.tex)
            if (t >= 0) t = remap[t];
    w.first_actor_material = std::uint32_t(materials.size());
    materials.resize(materials.size() + kMaxActorMaterials);
    w.remap = remap;
    std::vector<std::pair<std::string, bool>> files;
    for (std::uint32_t id : wanted)
        files.emplace_back(data.texture_files.at(id).string(), (data.texture_flags[id] & kTextureMipmaps) != 0);
    const std::vector<TextureId> loaded = world_textures(files);  // the cache owns these
    FrameData frame{};
    const Camera& cam = data.camera;
    const float* axes[3]{cam.x, cam.y, cam.z};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) frame.view[column * 4 + row] = axes[row][column];
        frame.view[12 + row] = -(axes[row][0] * cam.position[0] + axes[row][1] * cam.position[1] +
                                 axes[row][2] * cam.position[2]);
    }
    frame.view[15] = 1;
    for (int c = 0; c < 3; ++c) {
        frame.camera[c] = cam.position[c];
        frame.fog[c] = data.fog_color[c];
        frame.light_dir[c] = data.light_dir[c];
        frame.light_color[c] = data.light_color[c];
    }
    frame.fog[3] = data.fog_begin;
    frame.light_dir[3] = data.fog_end;
    for (int c = 0; c < 3; ++c) frame.ambient[c] = data.ambient[c];
    frame.night[0] = frame.night[1] = frame.night[2] = 1;  // the title's world is never given an hour
    frame.options[0] = water_low_ ? 1.0f : 0.0f;
    w.frame = frame;
    w.day = frame;

    update_projection();

    WorldMesh mesh;
    mesh.vertices = data.vertices, mesh.indices = data.indices, mesh.instances = instances;
    mesh.materials = materials;
    mesh.first_actor_material = w.first_actor_material;
    for (std::size_t i = 0; i < wanted.size(); ++i) mesh.textures.emplace_back(loaded[i], data.texture_flags[wanted[i]]);
    gpu_->create_world(mesh, shader_dir, size, w.output, w.preview);
    return w.output;
}

void Renderer::resize_world(VkExtent2D size) {
    if (!world_ || !size.width || !size.height ||
        (size.width == world_->size.width && size.height == world_->size.height))
        return;
    world_->size = size;
    gpu_->resize_world(size);
    update_projection();
}

void Renderer::set_actors(std::span<const Vertex> vertices, std::span<const std::uint32_t> indices,
                          std::span<const ActorDraw> draws, std::span<const Material> materials) {
    if (!world_) return;
    WorldState& w = *world_;
    if (vertices.size() > kMaxActorVertices || indices.size() > kMaxActorIndices ||
        materials.size() > kMaxActorMaterials)
        return;  // keep the last frame's
    w.actor_vertices.assign(vertices.begin(), vertices.end());
    w.actor_indices.assign(indices.begin(), indices.end());
    w.actor_draws.assign(draws.begin(), draws.end());
    w.actor_materials.assign(materials.begin(), materials.end());
    for (Material& m : w.actor_materials)
        for (int& t : m.tex)
            if (t >= 0) t = std::size_t(t) < w.remap.size() ? w.remap[std::size_t(t)] : -1;
}

void Renderer::set_camera(const float (&position)[3], const float (&x)[3], const float (&y)[3],
                          const float (&z)[3], float fov) {
    if (!world_) return;
    WorldState& w = *world_;
    w.fov = fov;
    const float* axes[3]{x, y, z};
    FrameData& frame = w.frame;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) frame.view[column * 4 + row] = axes[row][column];
        frame.view[12 + row] =
            -(axes[row][0] * position[0] + axes[row][1] * position[1] + axes[row][2] * position[2]);
        frame.camera[row] = position[row];
    }
    update_projection();
}

TextureId Renderer::preview_texture() const { return world_ ? world_->preview : 0; }

void Renderer::set_preview_camera(const float (&position)[3], const float (&x)[3], const float (&y)[3],
                                  const float (&z)[3], float fov, float aspect) {
    if (!world_) return;
    WorldState& w = *world_;
    FrameData& frame = w.preview_frame;
    frame = w.frame;
    const float* axes[3]{x, y, z};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) frame.view[column * 4 + row] = axes[row][column];
        frame.view[12 + row] =
            -(axes[row][0] * position[0] + axes[row][1] * position[1] + axes[row][2] * position[2]);
        frame.camera[row] = position[row];
    }
    const float f = 1.0f / std::tan(fov * 3.14159265f / 360.0f);
    float proj[16]{};
    // a view shown in a frame of another shape is drawn squeezed, to come out true there
    proj[0] = aspect > 0 ? f / aspect : f * float(kPreviewSize.height) / float(kPreviewSize.width);
    proj[5] = -f;
    // the camera backs off with the size of the catch: a whale's is some 170 away
    constexpr float kFar = 1000;
    proj[10] = 0.05f / (kFar - 0.05f);  // reversed, as below
    proj[11] = -1;
    proj[14] = 0.05f * kFar / (kFar - 0.05f);
    std::copy(proj, proj + 16, frame.proj);
    multiply(frame.view_proj, proj, frame.view);
    frame.fog[3] = 1000;
    frame.light_dir[3] = 2000;
    // the menus' little scenes have their own world: always day, never weather
    for (int c = 0; c < 3; ++c) {
        frame.ambient[c] = w.day.ambient[c], frame.light_color[c] = w.day.light_color[c];
        frame.night[c] = 1;
    }
    frame.night[3] = 0;  // and none of the zone's lamps
    frame.options[1] = 0;
    w.previewing = true;
}

void Renderer::update_projection() {
    WorldState& w = *world_;
    const float f = 1.0f / std::tan(w.fov * 3.14159265f / 360.0f);
    float* proj = w.frame.proj;
    proj[0] = f * float(w.size.height) / float(w.size.width);
    proj[5] = -f;  // Vulkan clip space has y down
    // reversed depth, 1 at the near plane and 0 at the far
    proj[10] = w.near / (w.far - w.near);
    proj[11] = -1;
    proj[14] = w.near * w.far / (w.far - w.near);
    multiply(w.frame.view_proj, proj, w.frame.view);
}

float Renderer::sight() const {
    // fogged over is the skys own colour. not on a scary night: lamps show through and the grain is only on things
    return !world_ || world_->frame.options[1] > 0 ? 1e9f : world_->frame.light_dir[3];
}

void Renderer::set_world_fog(float begin, float end) {
    if (!world_) return;
    world_->frame.fog[3] = begin;
    world_->frame.light_dir[3] = end;
}

void Renderer::set_weather(float rain, const Hour& hour, float begin, float end) {
    if (!world_) return;
    // game_worldenv.gd: #ffeed5 to #778688 (as linear ratios), the sun from 0.12 to 0.06
    constexpr float kTo[3]{0.1845f / 1.0f, 0.2384f / 0.8550f, 0.2462f / 0.6654f};
    const FrameData& day = world_->day;
    FrameData& now = world_->frame;
    for (int c = 0; c < 3; ++c) {
        const float turn = 1 + (kTo[c] - 1) * rain;
        now.fog[c] = day.fog[c] * turn * hour.sky[c];
        now.ambient[c] = day.ambient[c] * turn * hour.ambient[c];
        now.light_color[c] = day.light_color[c] * (1 - 0.5f * rain) * hour.sun;
        now.night[c] = hour.night[c];
    }
    now.options[1] = hour.scary;
    const float near = begin + (25 - begin) * rain, far = end + (75 - end) * rain;
    set_world_fog(near + (5 - near) * hour.scary, far + (22 - far) * hour.scary);
}

void Renderer::set_lights(std::span<const Light> lights) {
    if (!world_) return;
    FrameData& now = world_->frame;
    const std::size_t count = std::min(lights.size(), kLights);
    now.night[3] = float(count);
    for (std::size_t i = 0; i < count; ++i) {
        const Light& l = lights[i];
        for (int c = 0; c < 3; ++c) now.lamp_at[i][c] = l.at[c], now.lamp_to[i][c] = l.dir[c], now.lamp_rgb[i][c] = l.rgb[c];
        now.lamp_at[i][3] = l.strength, now.lamp_to[i][3] = l.cos_outer, now.lamp_rgb[i][3] = l.range;
    }
}

void Renderer::set_water_low(bool low) {
    water_low_ = low;  // each zone loaded takes it
    if (world_) world_->frame.options[0] = low ? 1.0f : 0.0f;
}

void Renderer::draw(Color clear, std::span<const Quad> quads, const char* capture_path) {
    if (!world_) {
        gpu_->draw(nullptr, clear, quads, capture_path);
        return;
    }
    WorldState& w = *world_;
    w.frame.camera[3] = world_time_;
    w.solid.clear(), w.late.clear(), w.actor_solid.clear(), w.actor_late.clear(), w.preview_draws.clear();
    // the view's six planes, from the matrix that draws it
    float planes[6][4];
    {
        const float* m = w.frame.view_proj;
        for (int i = 0; i < 6; ++i) {
            const int row = i / 2;
            const float sign = i % 2 ? -1.0f : 1.0f;
            for (int c = 0; c < 4; ++c)
                planes[i][c] = (i == 4 ? 0 : m[c * 4 + 3]) + (i == 4 ? m[c * 4 + 2] : sign * m[c * 4 + row]);
            const float size = std::hypot(planes[i][0], planes[i][1], planes[i][2]);
            for (float& v : planes[i]) v /= std::max(size, 1e-6f);
        }
    }
    stats_ = {0, unsigned(w.batches.size()), 0};
    bool refracts = false;
    for (std::size_t at = 0; at < w.batches.size(); ++at) {
        const Batch& b = w.batches[at];
        const Bound& s = w.bounds[at];
        if (std::any_of(std::begin(planes), std::end(planes), [&](const float (&p)[4]) {
                return p[0] * s.x + p[1] * s.y + p[2] * s.z + p[3] < -s.radius;
            }))
            continue;
        if (std::hypot(s.x - w.frame.camera[0], s.y - w.frame.camera[1], s.z - w.frame.camera[2]) - s.radius > std::min(s.far, sight()))
            continue;
        const bool plain = b.pass == Pass::Water && w.frame.options[0] > 0;
        refracts = refracts || (b.pass == Pass::Water && !plain);
        (b.pass != Pass::Opaque && !plain ? w.late : w.solid)
            .push_back({b.first_index, b.index_count, b.vertex_offset, b.first_instance, b.instance_count,
                        b.material, b.cull_back, b.pass != Pass::Cutout});
        ++stats_.drawn, stats_.triangles += b.index_count / 3 * b.instance_count;
    }
    for (const ActorDraw& a : w.actor_draws) {
        std::vector<Draw>& to = a.preview ? w.preview_draws : a.blend ? w.actor_late : w.actor_solid;
        to.push_back({a.first_index, a.index_count, 0, 0, 1, w.first_actor_material + a.material, a.cull_back,
                      a.preview || !a.blend});
    }
    Scene scene;
    scene.frame = &w.frame;
    scene.solid = w.solid, scene.late = w.late;
    scene.refracts = refracts;
    if (!w.actor_draws.empty()) {
        scene.actor_vertices = w.actor_vertices, scene.actor_indices = w.actor_indices;
        scene.actor_materials = w.actor_materials;
        scene.actor_solid = w.actor_solid, scene.actor_late = w.actor_late;
        if (std::exchange(w.previewing, false))
            scene.preview = &w.preview_frame, scene.preview_draws = w.preview_draws;
    }
    w.previewing = false;
    gpu_->draw(&scene, clear, quads, capture_path);
}

void Renderer::destroy_world() {
    if (!world_) return;
    gpu_->destroy_world();
    world_.reset();
}

}  // namespace chicago
