// models for the things Chicago adds, which the orignal has no scenes for
#include <cmath>

#include "player/character.hpp"
#include "player/mod_models.hpp"
#include "player/nexus_models.hpp"

namespace chicago {

void Characters::add_extras() {
    constexpr float kTau = 6.2831853f;
    std::map<std::uint32_t, int> paints;
    auto paint = [&](std::uint32_t rgb, bool glows = false) {
        const std::uint32_t key = rgb | (glows ? 0x01000000u : 0u);
        if (const auto found = paints.find(key); found != paints.end()) return found->second;
        materials_.push_back({{float(rgb >> 16 & 255) / 255, float(rgb >> 8 & 255) / 255, float(rgb & 255) / 255, 1},
                              -1, false, glows});
        return paints[key] = int(materials_.size()) - 1;
    };
    Mesh mesh;
    auto surface = [&](int material) -> Surface& {
        for (Surface& s : mesh.surfaces)
            if (s.material == material) return s;
        mesh.surfaces.push_back({material, {}, {}, {}});
        return mesh.surfaces.back();
    };
    // a flat four sided face, corners in order
    auto face = [&](int material, Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        Surface& s = surface(material);
        const Vec3 u = c - a, v = d - b;
        Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const float l = length(n);
        n = l > 0 ? n * (1 / l) : Vec3{0, 1, 0};
        const std::uint32_t base = std::uint32_t(s.vertices.size());
        for (const Vec3 p : {a, b, c, d})
            s.vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {0, 0}, 0xffffffffu});
        for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) s.indices.push_back(base + k);
    };
    auto box = [&](int material, Vec3 lo, Vec3 hi) {
        auto p = [&](int x, int y, int z) { return Vec3{x ? hi.x : lo.x, y ? hi.y : lo.y, z ? hi.z : lo.z}; };
        face(material, p(0, 0, 1), p(1, 0, 1), p(1, 1, 1), p(0, 1, 1));
        face(material, p(1, 0, 0), p(0, 0, 0), p(0, 1, 0), p(1, 1, 0));
        face(material, p(1, 0, 1), p(1, 0, 0), p(1, 1, 0), p(1, 1, 1));
        face(material, p(0, 0, 0), p(0, 0, 1), p(0, 1, 1), p(0, 1, 0));
        face(material, p(0, 1, 1), p(1, 1, 1), p(1, 1, 0), p(0, 1, 0));
        face(material, p(0, 0, 0), p(1, 0, 0), p(1, 0, 1), p(0, 0, 1));
    };
    // a tube from y0 to y1, radius r0 to r1, its ends closed
    auto tube = [&](int material, float r0, float r1, float y0, float y1, Vec3 at = {}, int sides = 10) {
        for (int i = 0; i < sides; ++i) {
            const float a = kTau * float(i) / float(sides), b = kTau * float(i + 1) / float(sides);
            auto p = [&](float angle, float r, float y) {
                return at + Vec3{std::cos(angle) * r, y, -std::sin(angle) * r};
            };
            face(material, p(a, r0, y0), p(b, r0, y0), p(b, r1, y1), p(a, r1, y1));
            face(material, p(a, r1, y1), p(b, r1, y1), at + Vec3{0, y1, 0}, at + Vec3{0, y1, 0});
            face(material, p(b, r0, y0), p(a, r0, y0), at + Vec3{0, y0, 0}, at + Vec3{0, y0, 0});
        }
    };
    auto keep = [&](const char* id) {
        mesh.bone = -2;
        meshes_.push_back(std::move(mesh));
        mesh = {};
        held_[id] = {false, {int(meshes_.size()) - 1}, {}};
    };

    // iced coffee: a clear cup, the coffee and its ice showing, lid and straw
    tube(paint(0x6a4420), 0.046f, 0.060f, -0.11f, 0.055f);
    tube(paint(0xc9a06e), 0.0605f, 0.064f, 0.055f, 0.085f);
    tube(paint(0xffeed5), 0.067f, 0.067f, 0.085f, 0.10f);
    tube(paint(0xffeed5), 0.040f, 0.030f, 0.10f, 0.115f);
    tube(paint(0xd8b48a), 0.0575f, 0.0605f, -0.02f, 0.02f);  // the sleeve
    box(paint(0x5a765e), {0.008f, 0.11f, -0.008f}, {0.022f, 0.20f, 0.006f});
    keep("potion_coffee");

    // Milk: a little gabled carton with a blue band
    const int white = paint(0xfff6e8), blue = paint(0x4a7bb0);
    box(white, {-0.050f, -0.13f, -0.050f}, {0.050f, 0.06f, 0.050f});
    box(blue, {-0.052f, -0.06f, -0.052f}, {0.052f, 0.0f, 0.052f});
    face(white, {-0.050f, 0.06f, 0.050f}, {0.050f, 0.06f, 0.050f}, {0.050f, 0.12f, 0}, {-0.050f, 0.12f, 0});
    face(white, {0.050f, 0.06f, -0.050f}, {-0.050f, 0.06f, -0.050f}, {-0.050f, 0.12f, 0}, {0.050f, 0.12f, 0});
    face(white, {0.050f, 0.06f, 0.050f}, {0.050f, 0.06f, -0.050f}, {0.050f, 0.12f, 0}, {0.050f, 0.12f, 0});
    face(white, {-0.050f, 0.06f, -0.050f}, {-0.050f, 0.06f, 0.050f}, {-0.050f, 0.12f, 0}, {-0.050f, 0.12f, 0});
    box(blue, {-0.050f, 0.12f, -0.006f}, {0.050f, 0.145f, 0.006f});
    keep("potion_milk");

    // fizzy pop: a can
    const int can = paint(0xd23c4e), tin = paint(0xc8ccd0);
    tube(tin, 0.040f, 0.055f, -0.11f, -0.095f);
    tube(can, 0.055f, 0.055f, -0.095f, 0.075f);
    tube(paint(0xffeed5), 0.0562f, 0.0562f, -0.03f, 0.01f);
    tube(tin, 0.055f, 0.042f, 0.075f, 0.092f);
    box(paint(0x8a9096), {-0.010f, 0.092f, -0.024f}, {0.010f, 0.099f, 0.012f});
    keep("potion_fizz");

    // flashlight and lantern models are from trixxedheart's "Lights n' Stuff"
    auto model = [&](int material, const auto& points, const auto& index) {
        Surface& s = surface(material);
        const std::uint32_t base = std::uint32_t(s.vertices.size());
        for (const auto& p : points) s.vertices.push_back({{p[0], p[1], p[2]}, {p[3], p[4], p[5]}, {0, 0}, 0xffffffffu});
        for (const std::uint16_t i : index) s.indices.push_back(base + i);
    };
    model(paint(0x7b0020), mod_models::kTorchPoints0, mod_models::kTorchIndex0);
    model(paint(0xffe7ac, true), mod_models::kTorchPoints1, mod_models::kTorchIndex1);
    keep("flashlight");  // modelled as it sits in the hand, lens forward

    // two cells side by side
    tube(paint(0x1c2838), 0.030f, 0.030f, -0.08f, 0.02f, {});
    tube(paint(0xe69d00), 0.031f, 0.031f, 0.02f, 0.065f, {});
    tube(tin, 0.011f, 0.011f, 0.065f, 0.080f, {});
    keep("battery");

    // the Cannister: a red jerrycan with its handle, spout and pressed cross
    {
        const int red = paint(0xa8322a), dark = paint(0x6e1c1c), iron = paint(0x3a2f2a);
        box(red, {-0.11f, -0.16f, -0.05f}, {0.11f, 0.10f, 0.05f});
        box(red, {-0.11f, 0.10f, -0.05f}, {0.04f, 0.13f, 0.05f});
        for (const float z : {-0.056f, 0.050f}) {
            box(dark, {-0.08f, -0.04f, z}, {0.08f, -0.015f, z + 0.006f});
            box(dark, {-0.012f, -0.12f, z}, {0.012f, 0.06f, z + 0.006f});
        }
        box(iron, {-0.085f, 0.13f, -0.014f}, {-0.065f, 0.19f, 0.014f});
        box(iron, {-0.005f, 0.13f, -0.014f}, {0.015f, 0.19f, 0.014f});
        box(iron, {-0.085f, 0.17f, -0.014f}, {0.015f, 0.19f, 0.014f});
        tube(iron, 0.024f, 0.018f, 0.10f, 0.19f, {0.078f, 0, 0}, 6);
        keep("oil");
        meshes_.back().offset = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.035f, -0.18f, 0}};  // hung by its handle
    }
    // a clod of the earth the detector turns up (metal_spawn.tscn Particles)
    {
        tube(paint(0x3b2417), 0.12f, 0.2f, -0.2f, 0.0f, {}, 8);
        tube(paint(0x3b2417), 0.2f, 0.12f, 0.0f, 0.2f, {}, 8);
        mesh.bone = -2;
        meshes_.push_back(std::move(mesh));
        mesh = {};
        props_["dirt_clod"] = {int(meshes_.size()) - 1};
    }

    // the oil lantern, standing on y = 0. lit, its glass gives its own light
    for (const bool lit : {true, false}) {
        const int iron = paint(0x585858);
        int glass = paint(0x4a3a30);
        if (lit) {
            materials_.push_back({{1.0f, 0.906f, 0.675f, 1}, -1, false, true, false, false, true});
            glass = int(materials_.size()) - 1;
        }
        model(iron, mod_models::kLampPoints0, mod_models::kLampIndex0);
        model(glass, mod_models::kLampPoints1, mod_models::kLampIndex1);
        const char* id = lit ? "lantern" : "lantern_out";
        mesh.bone = -2;
        constexpr float kBig = 1.6f;
        meshes_.push_back(mesh);
        meshes_.back().offset = {{kBig, 0, 0}, {0, kBig, 0}, {0, 0, kBig}, {}};
        props_[id] = {int(meshes_.size()) - 1};
        keep(id);
        // held by the handle, at its top
        meshes_.back().offset = {{kBig, 0, 0}, {0, kBig, 0}, {0, 0, kBig}, {0, -mod_models::kLampTop * kBig, 0}};
    }
    held_["flashlight_dead"] = held_.at("flashlight");

    // the bait station in the hand is the one that gets put down, made small
    if (const auto prop = props_.find("portable_bait"); prop != props_.end() && !held_.count("portable_bait")) {
        float reach = 0.01f;
        for (const int m : prop->second)
            for (const Surface& s : meshes_[std::size_t(m)].surfaces)
                for (const Vertex& v : s.vertices)
                    reach = std::max(reach, length({v.position[0], v.position[1], v.position[2]}));
        Held& station = held_["portable_bait"];
        const float k = 0.22f / reach;
        for (const int m : prop->second) {
            Mesh copy = meshes_[std::size_t(m)];
            const Xform shrink{{k, 0, 0}, {0, k, 0}, {0, 0, k}, {0, -0.05f, 0}};
            copy.offset = copy.bone == -2 ? shrink * copy.offset : shrink;
            copy.bone = -2;
            meshes_.push_back(std::move(copy));
            station.meshes.push_back(int(meshes_.size()) - 1);
        }
    }

    // the Nexus pack's earrings and collars: skinned to the body like any accessory
    const auto skinned = [&](const nexus_models::Mesh& from) {
        Mesh made;
        made.bone = -1;
        for (const nexus_models::Bind& b : nexus_models::kBinds) {
            int to = 0;
            for (std::size_t i = 0; i < bones_.size(); ++i) {
                std::string name = bones_[i].name;
                std::erase(name, '.');
                if (name == b.bone) to = int(i);
            }
            const float* m = b.columns;
            made.binds.emplace_back(to, Xform{{m[0], m[1], m[2]}, {m[3], m[4], m[5]}, {m[6], m[7], m[8]},
                                              {m[9], m[10], m[11]}});
        }
        for (int s = 0; s < from.count; ++s) {
            const nexus_models::Surface& in = from.surfaces[s];
            Surface out{paint(in.colour), {}, {}, {}};
            for (int i = 0; i < in.point_count; ++i) {
                const nexus_models::Point& p = in.points[i];
                out.vertices.push_back({{p.position[0], p.position[1], p.position[2]},
                                        {p.normal[0], p.normal[1], p.normal[2]}, {0, 0}, 0xffffffffu});
                out.skin.push_back({{p.bone[0], p.bone[1], p.bone[2], p.bone[3]},
                                    {p.weight[0], p.weight[1], p.weight[2], p.weight[3]}});
            }
            out.indices.assign(in.index, in.index + in.index_count);
            made.surfaces.push_back(std::move(out));
        }
        meshes_.push_back(std::move(made));
        return int(meshes_.size()) - 1;
    };
    for (const nexus_models::Item& from : nexus_models::kItems)
        items_[from.id] = {"accessory", "", {1, 1, 1}, {skinned(from.cat), skinned(from.dog)},
                           {-1, -1, -1}, -1, -1, -1, false};
}

}  // namespace chicago
