#include "render/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>

namespace chicago {
namespace {

struct Reader {
    std::ifstream in;
    void bytes(void* out, std::size_t n) {
        if (!in.read(static_cast<char*>(out), static_cast<std::streamsize>(n)))
            throw std::runtime_error("truncated world pack");
    }
    std::uint32_t u32(std::uint32_t limit = UINT32_MAX) {
        std::uint32_t v;
        bytes(&v, 4);
        if (v > limit) throw std::runtime_error("bad world pack");
        return v;
    }
    float f32() { float v; bytes(&v, 4); return v; }
    std::string text() { std::string s(u32(4096), '\0'); bytes(s.data(), s.size()); return s; }
};

float linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

using Params = std::map<std::string, std::vector<float>>;

Material make_material(const std::string& kind, const Params& params, Pass& pass, bool& cull_back) {
    auto get = [&](const char* name, std::size_t i, float fallback) {
        const auto it = params.find(name);
        return it != params.end() && i < it->second.size() ? it->second[i] : fallback;
    };
    auto color = [&](float* out, const char* name, float fallback = 1.0f) {
        for (std::size_t c = 0; c < 3; ++c) out[c] = linear(get(name, c, fallback));
        out[3] = get(name, 3, 1.0f);
    };
    auto texture = [&](const char* name) { return static_cast<std::int32_t>(get(name, 0, -1)); };

    Material m{};
    pass = Pass::Opaque;
    cull_back = true;
    if (kind == "spatial") {
        color(m.albedo, "albedo");
        m.tex[0] = texture("albedo_texture");
        for (std::size_t i = 0; i < 3; ++i) {
            m.uv_scale[i] = get("uv1_scale", i, 1);
            m.uv_offset[i] = get("uv1_offset", i, 0);
        }
        m.uv_scale[3] = get("sharpness", 0, 1);
        if (get("triplanar", 0, 0) != 0) m.flags |= kTriplanar;
        if (get("world_triplanar", 0, 0) != 0) m.flags |= kWorldTriplanar;
        if (get("unshaded", 0, 0) != 0) m.flags |= kUnshaded;
        if (get("billboard", 0, 0) != 0) m.flags |= kBillboard;
        // transparent materials with an alpha pre-pass write depth like opaque ones
        if (get("transparent", 0, 0) != 0 && (get("depth_draw", 0, 0) != 3 || m.albedo[3] < 1))
            pass = Pass::Cutout;
        cull_back = get("cull", 0, 0) == 0;
    } else if (kind == "wobble") {
        m.kind = std::uint32_t(Kind::Wobble);
        color(m.albedo, "albedo");
        m.p[0][0] = get("wobble_speed", 0, 1);
        m.p[0][1] = get("wobble_amt", 0, 1);
    } else if (kind == "water") {
        m.kind = std::uint32_t(Kind::Water);
        pass = Pass::Water;  // reads the opaque colour and depth
        color(m.albedo, "color_shallow");
        color(m.albedo2, "color_deep");
        color(m.p[0], "foam_color");
        const char* waves[] = {"gersner_wave_a", "gersner_wave_b", "gersner_wave_c"};
        // waves a to c are carried per material
        for (std::size_t w = 0; w < 3; ++w)
            for (std::size_t i = 0; i < 4; ++i) m.p[1 + w][i] = get(waves[w], i, 0);
        m.uv_scale[0] = get("noise_scale", 0, 10);
        m.uv_scale[1] = get("foam_scale", 0, 1);
        m.uv_scale[2] = get("edge_scale", 0, 0.1f);
        m.uv_scale[3] = get("edge_foam", 0, 1);
        m.uv_offset[0] = get("ocean_intensity", 0, 1);
        m.uv_offset[1] = get("beers_law", 0, 2);
        m.uv_offset[2] = get("foam_amt", 0, 0.15f);
        m.uv_offset[3] = get("wave_time_scale", 0, 0.025f);
        m.tex[0] = texture("wave_tex");
        m.tex[1] = texture("texture_normal");
        m.tex[2] = texture("texture_normal2");
        m.tex[3] = texture("foam_noise");
    } else if (kind == "waterfall") {
        m.kind = std::uint32_t(Kind::Waterfall);
        color(m.albedo, "light_color");
        color(m.albedo2, "dark_color");
        m.p[0][0] = get("stretch", 0, 1);
        m.p[0][1] = get("scroll_speed", 0, 0);
        m.p[0][2] = get("threshold", 0, 0.3f);
        m.tex[0] = texture("noise_tex");
    } else if (kind == "pulse") {
        m.kind = std::uint32_t(Kind::Pulse);
        color(m.albedo, "color_a");
        color(m.albedo2, "color_b");
        m.p[0][0] = get("speed", 0, 0.05f);
    } else if (kind == "flag") {
        m.kind = std::uint32_t(Kind::Flag);
        color(m.albedo, "color");
        m.tex[0] = texture("uv_offset_texture");
    } else if (kind == "other" && params.count("x_s")) {
        m.kind = std::uint32_t(Kind::Bob);
        color(m.albedo, "color");
        m.p[0][0] = get("x_s", 0, 0.05f);
        m.p[0][1] = get("z_s", 0, 0.07f);
        m.p[0][2] = get("offset", 0, 0);
    } else if (kind == "other") {
        m.kind = std::uint32_t(Kind::Ghost);
        color(m.albedo, "color");
        m.albedo[3] = get("base", 0, 0.7f);
        m.flags |= kUnshaded;
        pass = Pass::Ghost;
    } else {
        m.kind = std::uint32_t(Kind::Plain);  // no material: Godot's white default
    }
    return m;
}

struct Surface {
    std::uint32_t first_vertex, vertex_count, first_index, index_count;
    float lo[3], hi[3];
};

float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// sphere against a frustum wide enough for the widest resolution offered (32:9)
bool visible(const Camera& cam, const float* centre, float radius, float& depth) {
    const float rel[3]{centre[0] - cam.position[0], centre[1] - cam.position[1], centre[2] - cam.position[2]};
    const float x = dot(rel, cam.x), y = dot(rel, cam.y);
    depth = -dot(rel, cam.z);
    if (depth < -radius || depth > cam.far + radius) return false;
    const float ty = std::tan(cam.fov * 3.14159265f / 360.0f) * 1.05f, tx = ty * 3.7f;
    return std::fabs(x) - tx * depth <= radius * std::sqrt(1 + tx * tx) &&
           std::fabs(y) - ty * depth <= radius * std::sqrt(1 + ty * ty);
}

struct RawInstance { std::uint32_t surface, material; float t[12]; };
struct Raw {
    WorldData world;  // without geometry
    std::vector<Pass> passes;
    std::vector<bool> cull_back;
    std::vector<Surface> surfaces;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<RawInstance> instances;
};

Raw parse(const std::filesystem::path& pack) {
    Reader r{std::ifstream(pack, std::ios::binary)};
    if (!r.in) throw std::runtime_error("missing " + pack.string() + " (see tools/godot_export.gd)");
    if (r.u32() != 0x31574843) throw std::runtime_error("not a Chicago world pack");

    Raw raw;
    WorldData& world = raw.world;
    float t[12];
    r.bytes(t, sizeof t);
    Camera& cam = world.camera;
    std::memcpy(cam.x, t, 12);
    std::memcpy(cam.y, t + 3, 12);
    std::memcpy(cam.z, t + 6, 12);
    std::memcpy(cam.position, t + 9, 12);
    cam.fov = r.f32();
    cam.near = r.f32();
    cam.far = r.f32();
    r.u32();  // sky panorama: matches the reference without being sampled

    float env[37], colors[4][4];
    r.bytes(env, sizeof env);
    r.bytes(colors, sizeof colors);
    world.fog_begin = env[6];
    world.fog_end = env[7];
    for (int c = 0; c < 3; ++c) {
        world.ambient[c] = linear(colors[1][c]);
        world.fog_color[c] = linear(colors[2][c]);
    }

    for (std::uint32_t i = 0, n = r.u32(64); i < n; ++i) {
        float l[10];
        r.bytes(l, sizeof l);
        // the only light the running game uses is the subtractive one
        if (l[8] != 0) {
            for (int c = 0; c < 3; ++c) {
                world.light_dir[c] = l[c];
                world.light_color[c] = -linear(l[3 + c]) * l[7];
            }
        }
    }
    for (std::uint32_t i = 0, n = r.u32(256); i < n; ++i) {
        world.texture_flags.push_back(r.u32());
        world.texture_files.push_back(pack.parent_path() / ("t" + std::to_string(i) + ".png"));
    }

    auto& passes = raw.passes;
    auto& cull_back = raw.cull_back;
    for (std::uint32_t i = 0, n = r.u32(4096); i < n; ++i) {
        const std::string kind = r.text();
        Params params;
        for (std::uint32_t j = 0, count = r.u32(256); j < count; ++j) {
            const std::string name = r.text();
            std::vector<float> values(r.u32(16));
            r.bytes(values.data(), values.size() * 4);
            params[name] = std::move(values);
        }
        Pass pass;
        bool back;
        world.materials.push_back(make_material(kind, params, pass, back));
        passes.push_back(pass);
        cull_back.push_back(back);
    }

    auto& surfaces = raw.surfaces;
    auto& vertices = raw.vertices;
    auto& indices = raw.indices;
    for (std::uint32_t i = 0, n = r.u32(65536); i < n; ++i) {
        Surface s{};
        s.first_vertex = static_cast<std::uint32_t>(vertices.size());
        s.vertex_count = r.u32(1 << 22);
        vertices.resize(vertices.size() + s.vertex_count);
        r.bytes(vertices.data() + s.first_vertex, s.vertex_count * sizeof(Vertex));
        s.first_index = static_cast<std::uint32_t>(indices.size());
        s.index_count = r.u32(1 << 22);
        indices.resize(indices.size() + s.index_count);
        r.bytes(indices.data() + s.first_index, s.index_count * 4);
        for (int c = 0; c < 3; ++c) { s.lo[c] = 1e9f; s.hi[c] = -1e9f; }
        for (std::uint32_t v = s.first_vertex; v < vertices.size(); ++v)
            for (int c = 0; c < 3; ++c) {
                s.lo[c] = std::min(s.lo[c], vertices[v].position[c]);
                s.hi[c] = std::max(s.hi[c], vertices[v].position[c]);
            }
        surfaces.push_back(s);
    }

    for (std::uint32_t i = 0, n = r.u32(1 << 20); i < n; ++i) {
        RawInstance instance;
        instance.surface = r.u32();
        instance.material = r.u32();
        r.bytes(instance.t, sizeof instance.t);
        if (instance.surface >= surfaces.size() || instance.material >= world.materials.size())
            throw std::runtime_error("bad world pack");
        raw.instances.push_back(instance);
    }
    return raw;
}

void assemble(Raw& raw, bool cull) {
    WorldData& world = raw.world;
    const Camera& cam = world.camera;
    const auto& passes = raw.passes;
    const auto& cull_back = raw.cull_back;
    const auto& surfaces = raw.surfaces;
    const auto& vertices = raw.vertices;
    const auto& indices = raw.indices;
    // (surface, material) -> visible instances
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::pair<float, Instance>>> groups;
    for (const RawInstance& raw_instance : raw.instances) {
        const std::uint32_t surface = raw_instance.surface, material = raw_instance.material;
        const float* t = raw_instance.t;
        const Surface& s = surfaces[surface];
        float centre[3], radius2 = 0, scale = 0;
        for (int column = 0; column < 3; ++column)
            scale = std::max(scale, std::sqrt(dot(&t[column * 3], &t[column * 3])));
        for (int row = 0; row < 3; ++row) {
            centre[row] = t[9 + row];
            for (int column = 0; column < 3; ++column)
                centre[row] += t[column * 3 + row] * (s.lo[column] + s.hi[column]) * 0.5f;
            const float half = (s.hi[row] - s.lo[row]) * 0.5f;
            radius2 += half * half;
        }
        const Kind kind = Kind(world.materials.at(material).kind);
        const float slack = kind == Kind::Water || kind == Kind::Wobble || kind == Kind::Flag ? 2.0f : 0.0f;
        float depth = 0;
        if (cull && !visible(cam, centre, std::sqrt(radius2) * scale + slack, depth)) continue;
        Instance instance;
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 4; ++column) instance.rows[row][column] = t[column * 3 + row];
        groups[{surface, material}].push_back({depth, instance});
    }

    // keep only the geometry that survived culling
    std::map<std::uint32_t, std::pair<std::int32_t, std::uint32_t>> kept;  // surface -> vertex, index
    for (auto& [key, list] : groups) {
        const auto [surface, material] = key;
        const Surface& s = surfaces[surface];
        auto found = kept.find(surface);
        if (found == kept.end()) {
            found = kept.emplace(surface, std::pair{std::int32_t(world.vertices.size()),
                                                    std::uint32_t(world.indices.size())}).first;
            world.vertices.insert(world.vertices.end(), vertices.begin() + s.first_vertex,
                                  vertices.begin() + s.first_vertex + s.vertex_count);
            world.indices.insert(world.indices.end(), indices.begin() + s.first_index,
                                 indices.begin() + s.first_index + s.index_count);
        }
        std::sort(list.begin(), list.end(), [late = passes[material] != Pass::Opaque](const auto& a, const auto& b) {
            return late ? a.first > b.first : a.first < b.first;
        });
        Batch batch{found->second.second, s.index_count, found->second.first,
                    std::uint32_t(world.instances.size()), std::uint32_t(list.size()), material,
                    cull_back[material], passes[material], 0};
        for (const auto& [depth, instance] : list) {
            batch.distance += depth / float(list.size());
            world.instances.push_back(instance);
        }
        world.batches.push_back(batch);
    }
    std::stable_sort(world.batches.begin(), world.batches.end(), [](const Batch& a, const Batch& b) {
        if (a.pass != b.pass) return a.pass < b.pass;
        return a.pass != Pass::Opaque && a.distance > b.distance;
    });
    if (world.batches.empty()) throw std::runtime_error("world pack has nothing to draw");
}

}  // namespace

WorldData load_world(const std::filesystem::path& pack) {
    Raw raw = parse(pack);
    assemble(raw, true);
    return std::move(raw.world);
}

namespace {

// the main map's four bridges
bool under_bridge(float x, float y, float z) {
    constexpr float kBridges[][7]{{0.402932f, -0.00741308f, 0.00741308f, 0.402932f, 94.612f, 4.383f, -77.554f},
                                  {0.402932f, -0.00741308f, 0.00741308f, 0.402932f, 28.19f, 4.453f, -75.073f},
                                  {0.443225f, -0.00815439f, 0.00872058f, 0.474f, -18.81f, 9.47562f, -72.8207f},
                                  {-0.00507863f, -0.358989f, 0.443225f, -0.00411342f, -43.0314f, 9.47562f, -6.51158f}};
    for (const auto& b : kBridges) {
        const float dx = x - b[4], dz = z - b[6];
        const float across = (b[0] * dx + b[2] * dz) / (b[0] * b[0] + b[2] * b[2]);
        const float along = (b[1] * dx + b[3] * dz) / (b[1] * b[1] + b[3] * b[3]);
        if (std::abs(across) < 8.4f && std::abs(along) < 19 && std::abs(y - b[5]) < 2.5f) return true;
    }
    return false;
}

// the aquarium's hut on the main map: tufts came up through its porch
bool on_porch(float x, float y, float z) {
    return x > 66.2f && x < 72.6f && z > -64.5f && z < -59 && y > 2 && y < 5;
}

// we added this, which lets grass and flowers stand on its paths
void clear_paths(WorldData& w) {
    struct Tri { float x[3], y[3], z[3]; };
    auto place = [&](const Instance& m, std::uint32_t index, const Batch& b, float out[3]) {
        const float* v = w.vertices[w.indices[index] + std::uint32_t(b.vertex_offset)].position;
        for (int r = 0; r < 3; ++r) out[r] = m.rows[r][0] * v[0] + m.rows[r][1] * v[1] + m.rows[r][2] * v[2] + m.rows[r][3];
    };
    std::map<std::pair<int, int>, std::vector<Tri>> paths;  // by 2 unit cell
    auto cell = [](float v) { return int(std::floor(v / 2)); };
    for (const Batch& b : w.batches) {
        const Material& mt = w.materials[b.material];
        if (b.pass != Pass::Opaque || mt.tex[0] >= 0 || std::abs(mt.albedo[0] - 0.144f) > 0.01f ||
            std::abs(mt.albedo[1] - 0.058f) > 0.01f || std::abs(mt.albedo[2] - 0.014f) > 0.008f)
            continue;
        for (std::uint32_t k = 0; k < b.instance_count; ++k)
            for (std::uint32_t i = 0; i < b.index_count; i += 3) {
                Tri t;
                for (int c = 0; c < 3; ++c) {
                    float p[3];
                    place(w.instances[b.first_instance + k], b.first_index + i + std::uint32_t(c), b, p);
                    t.x[c] = p[0], t.y[c] = p[1], t.z[c] = p[2];
                }
                for (int x = cell(std::min({t.x[0], t.x[1], t.x[2]})); x <= cell(std::max({t.x[0], t.x[1], t.x[2]})); ++x)
                    for (int z = cell(std::min({t.z[0], t.z[1], t.z[2]})); z <= cell(std::max({t.z[0], t.z[1], t.z[2]})); ++z)
                        paths[{x, z}].push_back(t);
            }
    }
    if (paths.empty()) return;
    auto on_path = [&](float x, float y, float z) {
        const auto found = paths.find({cell(x), cell(z)});
        if (found == paths.end()) return false;
        for (const Tri& t : found->second) {
            const float d = (t.z[1] - t.z[2]) * (t.x[0] - t.x[2]) + (t.x[2] - t.x[1]) * (t.z[0] - t.z[2]);
            if (std::abs(d) < 1e-9f) continue;
            const float u = ((t.z[1] - t.z[2]) * (x - t.x[2]) + (t.x[2] - t.x[1]) * (z - t.z[2])) / d;
            const float v = ((t.z[2] - t.z[0]) * (x - t.x[2]) + (t.x[0] - t.x[2]) * (z - t.z[2])) / d;
            if (u < 0 || v < 0 || u + v > 1) continue;
            if (std::abs(u * t.y[0] + v * t.y[1] + (1 - u - v) * t.y[2] - y) < 0.8f) return true;
        }
        return false;
    };
    for (Batch& b : w.batches) {
        if (b.pass != Pass::Cutout) continue;
        float reach = 0;  // tufts are pics under a unit wide
        for (std::uint32_t i = 0; i < b.index_count; ++i)
            reach = std::max(reach, std::abs(w.vertices[w.indices[b.first_index + i] + std::uint32_t(b.vertex_offset)].position[0]));
        if (reach > 0.4f) continue;
        std::uint32_t kept = 0;
        for (std::uint32_t k = 0; k < b.instance_count; ++k) {
            const Instance m = w.instances[b.first_instance + k];
            const float x = m.rows[0][3], y = m.rows[1][3], z = m.rows[2][3], r = 0.3f;
            if (under_bridge(x, y, z) || on_porch(x, y, z) || on_path(x, y, z) || on_path(x - r, y, z) || on_path(x + r, y, z) || on_path(x, y, z - r) ||
                on_path(x, y, z + r))
                continue;
            w.instances[b.first_instance + kept++] = m;
        }
        b.instance_count = kept;
    }
    std::erase_if(w.batches, [](const Batch& b) { return b.instance_count == 0; });
}

}  // namespace

WorldData load_zone(const std::filesystem::path& zone_dir) {
    Raw raw = parse(zone_dir / "world.bin");
    assemble(raw, false);
    clear_paths(raw.world);
    return std::move(raw.world);
}

}  // namespace chicago
