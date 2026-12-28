#include "player/character.hpp"
#include "player/mod_models.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

namespace chicago {
namespace {

constexpr float kPi = 3.14159265f;

float linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
Vec3 normalised(Vec3 v) {
    const float l = length(v);
    return l > 1e-6f ? v * (1 / l) : v;
}

void mix(BonePose& a, const BonePose& b, float t) {
    a.position = lerp(a.position, b.position, t);
    a.scale = lerp(a.scale, b.scale, t);
    float d = 0;
    for (int i = 0; i < 4; ++i) d += a.rotation[i] * b.rotation[i];
    const float sign = d < 0 ? -1.0f : 1.0f;
    float l = 0;
    for (int i = 0; i < 4; ++i) {
        a.rotation[i] += (b.rotation[i] * sign - a.rotation[i]) * t;
        l += a.rotation[i] * a.rotation[i];
    }
    for (float& v : a.rotation) v /= std::sqrt(l);
}

Xform from_pose(const BonePose& p) {
    const float x = p.rotation[0], y = p.rotation[1], z = p.rotation[2], w = p.rotation[3];
    return {Vec3{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)} * p.scale.x,
            Vec3{2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)} * p.scale.y,
            Vec3{2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)} * p.scale.z, p.position};
}

// rotation from Godot's rotation_degrees (applied z, then x, then Y)
Xform euler(float x, float y, float z, Vec3 at) {
    const float cx = std::cos(x), sx = std::sin(x), cz = std::cos(z), sz = std::sin(z);
    const Xform rx{{1, 0, 0}, {0, cx, sx}, {0, -sx, cx}, {}};
    const Xform rz{{cz, sz, 0}, {-sz, cz, 0}, {0, 0, 1}, {}};
    Xform out = Xform::yaw(y) * rx * rz;
    out.o = at;
    return out;
}

struct Reader {
    std::ifstream in;
    void bytes(void* to, std::size_t n) {
        if (!in.read(static_cast<char*>(to), std::streamsize(n))) throw std::runtime_error("short character pack");
    }
    std::uint32_t u32(std::uint32_t limit = 0xffffffffu) {
        std::uint32_t v = 0;
        bytes(&v, 4);
        if (limit != 0xffffffffu && v > limit) throw std::runtime_error("bad character pack");
        return v;
    }
    int i32() { return int(u32()); }
    float f32() { float v; bytes(&v, 4); return v; }
    Vec3 vec3() { const float x = f32(), y = f32(), z = f32(); return {x, y, z}; }
    Xform xform() { const Vec3 x = vec3(), y = vec3(), z = vec3(), o = vec3(); return {x, y, z, o}; }
    std::string text() {
        std::string s(u32(4096), '\0');
        bytes(s.data(), s.size());
        return s;
    }
};

}  // namespace

Xform Xform::yaw(float a, Vec3 at) {
    const float c = std::cos(a), s = std::sin(a);
    return {{c, 0, -s}, {0, 1, 0}, {s, 0, c}, at};
}

Appearance Appearance::from(const Variant& v) {
    Appearance a;
    auto read = [&](const char* key, std::string& out) {
        if (const Variant* found = v.find(key); found && found->type() == Variant::kString)
            out = found->as_string();
    };
    read("species", a.species), read("pattern", a.pattern), read("primary_color", a.primary);
    read("secondary_color", a.secondary), read("hat", a.hat), read("undershirt", a.undershirt);
    read("overshirt", a.overshirt), read("legs", a.legs), read("tail", a.tail), read("bobber", a.bobber);
    read("eye", a.eye), read("nose", a.nose), read("mouth", a.mouth), read("title", a.title);
    if (const Variant* list = v.find("accessory"); list && list->is_array())
        for (const Variant& id : list->items())
            if (a.accessory.size() < 8) a.accessory.push_back(id.as_string());
    if (const Variant* hood = v.find("hood"); hood && hood->type() == Variant::kString) a.hood = hood->as_string() == "up";
    return a;
}

void Animator::step(const AnimInput& in) {
    constexpr float h = 1.0f / 60.0f;
    auto ease = [](float& value, float to) { value += (to - value) * 0.4f; };
    sit += ((in.sitting ? 1.0f : 0.0f) - sit) * 0.4f;
    const int state = in.emote.empty() ? 0 : in.full ? 2 : 1;
    if (in.emote != emote) {
        emote = in.emote;
        emote_time = 0;
    }
    ease(movement, in.moving != 0);
    ease(run, float(in.moving == 2) - float(in.moving == 3));
    ease(dive, in.diving);
    ease(emote_full, state == 2);
    ease(emote_half, state == 1);
    ease(arms, state == 0);
    ease(thinking, in.busy && state == 0);
    lean_x += (in.slope_x - lean_x) * 0.15f;
    lean_z += (in.slope_z - lean_z) * 0.15f;
    land += (0 - land) * 0.04f;
    // _sync_talk: each letter asks for 0.4, which dies away
    if (in.talk > 0) talk_goal = 0.4f;
    talk_goal += (0 - talk_goal) * 0.1f;
    talk += (talk_goal - talk) * 0.2f;
    const float speed = in.slow ? 0.7f : in.moving == 2 ? 1.15f : 1.25f;
    idle_time += h;
    sneak_time += h;
    walk_time += h * speed;
    run_time += h * speed;
    emote_time += h * (emote == "equip" ? 1.5f : emote == "rod_reel" && in.hurry ? 2.2f : 1.0f);
    clock += h;
    if (blink > 0) --blink;
    if (--next_blink <= 0) {
        // player_face.gd: every 2 to 10 seconds, sometimes twice
        seed = (seed ^ (seed >> 15)) * 2246822519u + 1;
        const unsigned r = seed >> 3;
        const bool twice = r % 100 < 15;
        blink = twice ? 6 : 15;
        next_blink = twice ? 12 : 120 + int((r >> 8) % 480);
    }
}

Characters::Characters(const std::filesystem::path& dir) {
    Reader r{std::ifstream(dir / "character.bin", std::ios::binary)};
    if (!r.in)
        throw std::runtime_error("missing " + (dir / "character.bin").string() +
                                 " (see tools/godot_export_character.gd)");
    if (r.u32() != 0x31524843) throw std::runtime_error("not a Chicago character pack");
    for (std::uint32_t i = 0, n = r.u32(1024); i < n; ++i) {
        const std::uint32_t flags = r.u32(), w = r.u32(), h = r.u32();
        textures_.push_back({flags, w, h});
        texture_files_.push_back(dir / ("t" + std::to_string(i) + ".png"));
    }
    auto texture = [&](int t) {
        if (t < -1 || t >= int(textures_.size())) throw std::runtime_error("bad character texture");
        return t;
    };
    for (std::uint32_t i = 0, n = r.u32(4096); i < n; ++i) {
        PackMaterial m{};
        r.bytes(m.color, 16);
        m.tex = texture(r.i32());
        m.cull = r.u32() != 0;
        const std::uint32_t look = r.u32();
        m.unshaded = look == 1;
        m.flag = look == 2;
        m.water = look == 3;
        materials_.push_back(m);
    }
    for (std::uint32_t i = 0, n = r.u32(256); i < n; ++i) {
        Bone b;
        b.name = r.text();
        b.parent = r.i32();
        b.rest = r.xform();
        if (b.parent >= int(i)) throw std::runtime_error("bones are not in order");
        bones_.push_back(std::move(b));
    }
    auto bone = [&](int b) {
        if (b < 0 || b >= int(bones_.size())) throw std::runtime_error("bad character bone");
        return b;
    };
    to_player_ = r.xform();
    for (std::uint32_t i = 0, n = r.u32(256); i < n; ++i) {
        const std::string name = r.text();
        Animation a;
        a.length = r.f32();
        a.loop = r.u32() != 0;
        for (std::uint32_t t = 0, tracks = r.u32(256); t < tracks; ++t) {
            const int b = bone(r.i32());
            std::vector<Key> keys(r.u32(100000));
            for (Key& k : keys) {
                k.time = r.f32();
                k.pose.position = r.vec3();
                for (float& q : k.pose.rotation) q = r.f32();
                k.pose.scale = r.vec3();
            }
            if (!keys.empty()) a.tracks.emplace_back(b, std::move(keys));
        }
        // equip is saved looping but player.gd stops it after once. whoever we lost word from must too
        if (name == "equip") a.loop = false;
        animations_[name] = std::move(a);
    }
    for (std::uint32_t i = 0, n = r.u32(4096); i < n; ++i) {
        Mesh mesh;
        mesh.bone = r.i32();
        mesh.offset = r.xform();
        for (std::uint32_t b = 0, binds = r.u32(256); b < binds; ++b) {
            const int to = bone(r.i32());
            mesh.binds.emplace_back(to, r.xform());
        }
        for (std::uint32_t s = 0, surfaces = r.u32(64); s < surfaces; ++s) {
            Surface surface;
            surface.material = r.i32();
            if (surface.material >= int(materials_.size())) throw std::runtime_error("bad character material");
            const bool skinned = r.u32() != 0;
            surface.vertices.resize(r.u32(1 << 20));
            for (Vertex& v : surface.vertices) {
                r.bytes(v.position, 12);
                r.bytes(v.normal, 12);
                r.bytes(v.uv, 8);
                v.color = 0xffffffffu;
            }
            if (skinned) {
                surface.skin.resize(surface.vertices.size());
                for (Skin& k : surface.skin) r.bytes(k.bone.data(), 16);
                for (Skin& k : surface.skin) r.bytes(k.weight.data(), 16);
                for (const Skin& k : surface.skin)
                    for (const std::uint32_t b : k.bone)
                        if (b >= mesh.binds.size()) throw std::runtime_error("bad character skin");
            }
            surface.indices.resize(r.u32(1 << 22));
            r.bytes(surface.indices.data(), surface.indices.size() * 4);
            for (const std::uint32_t v : surface.indices)
                if (v >= surface.vertices.size()) throw std::runtime_error("bad character index");
            mesh.surfaces.push_back(std::move(surface));
        }
        meshes_.push_back(std::move(mesh));
    }
    auto mesh_index = [&](int m) {
        if (m < -1 || m >= int(meshes_.size())) throw std::runtime_error("bad character mesh");
        return m;
    };
    body_ = mesh_index(r.i32());
    line_ = mesh_index(r.i32());
    for (int& m : rod_) m = mesh_index(r.i32());
    for (Vec3& tip : tips_) tip = r.vec3();
    hand_ = bone(r.i32());
    head_ = bone(r.i32());
    pelvis_ = bone(r.i32());
    tail_holder_ = r.xform();
    tail_rot_ = r.xform();
    for (auto& species : faces_)
        for (FacePart& p : species) {
            p.xf = r.xform();
            p.flip = r.u32() != 0;
            p.offset_x = r.f32();
            p.offset_y = r.f32();
            p.pixel = r.f32();
            p.frames = std::max(1, int(r.u32(16)));
            p.frame = int(r.u32(16));
        }
    for (std::uint32_t i = 0, n = r.u32(4096); i < n; ++i) {
        const std::string id = r.text();
        Item item;
        item.category = r.text();
        item.title = r.text();
        for (float& c : item.color) c = r.f32();
        for (int& m : item.meshes) m = mesh_index(r.i32());
        for (int& t : item.pattern) t = texture(r.i32());
        item.icon = texture(r.i32());
        item.alt = texture(r.i32());
        item.blink = texture(r.i32());
        item.mirror = r.u32() != 0;
        items_[id] = std::move(item);
    }
    preview_ = int(textures_.size());
    for (int i = 1; i <= 4; ++i) {
        textures_.push_back({0, 1, 1});
        texture_files_.push_back(dir.parent_path().parent_path() / "Assets/Textures" /
                                 ("bobber_preview" + std::to_string(i) + ".png"));
    }
    for (std::uint32_t n = r.u32(256); n > 0; --n) {
        const std::string code = r.text();
        std::vector<int>& meshes = props_[code];
        for (std::uint32_t i = r.u32(256); i > 0; --i) meshes.push_back(mesh_index(r.i32()));
    }
    for (std::uint32_t n = r.u32(256); n > 0; --n) {
        const std::string id = r.text();
        Held& held = held_[id];
        held.rod = r.u32() != 0;
        for (std::uint32_t i = r.u32(256); i > 0; --i) held.meshes.push_back(mesh_index(r.i32()));
        if (held.rod) {
            if (held.meshes.size() != 3) throw std::runtime_error("bad character rod");
            for (Vec3& tip : held.tips) tip = r.vec3();
        }
    }
    add_extras();
    add_packs(dir.parent_path().parent_path());
    shadow_ = int(textures_.size());
    textures_.push_back({0, 1, 1});
    texture_files_.push_back(dir.parent_path().parent_path() / "Assets/Textures/shadow.png");
    ripples_ = int(textures_.size());
    for (const char* name : {"ripple1", "ripple2", "ripple3", "ripple4", "ripple5", "wake", "ripple6"}) {
        textures_.push_back({1, 1, 1});
        texture_files_.push_back(dir.parent_path().parent_path() / "Assets/Placeholder" / (std::string(name) + ".png"));
    }
    particles_ = int(textures_.size());
    for (const char* name : {"sparkle1", "sparkle2", "sparkle3", "punch_fx1", "punch_fx2", "emotion_particles1",
                             "emotion_particles2", "emotion_particles3", "../dust",
                             "rain1", "rain2", "../circle_fade",
                             "../fly", "stink_lines1", "stink_lines2", "stink_lines3", "stink_lines4", "stink_lines5",
                             "../Guitar/music_notes1", "../Guitar/music_notes2", "../Guitar/music_notes3",
                             "../Guitar/music_notes4", "../drunk_bubble", "sparkle1", "sparkle2", "sparkle3", "../UI/arrow",
                             "../UI/trap_icon", "../UI/journal_dots2", "../UI/Fishing3Minigame/starb",
                             "../bush_leaf2"}) {
        textures_.push_back({0, 16, 16});
        texture_files_.push_back(dir.parent_path().parent_path() / "Assets/Textures/Particles" / (std::string(name) + ".png"));
    }
    // faces the game adds to the player's own (player_face.gd)
    auto add = [&](const std::string& name) {
        const auto file = dir.parent_path().parent_path() / "Assets/Textures/Face" / name;
        unsigned char head[24]{};
        std::ifstream(file, std::ios::binary).read(reinterpret_cast<char*>(head), sizeof head);
        auto big = [&](int at) { return std::uint32_t(head[at]) << 24 | head[at + 1] << 16 | head[at + 2] << 8 | head[at + 3]; };
        textures_.push_back({0, big(16), big(20)});
        texture_files_.push_back(file);
        return int(textures_.size()) - 1;
    };
    blush_ = add("../blush_marks.png");
    talk_mouths_[0] = add("mouth_base3.png");
    talk_mouths_[1] = add("mouth_base2.png");
    // the faces of the emotes, -1 keeps the palyer's own
    const struct { const char* name; int eye, mouth; } kFaces[]{
        {"love", 9, -1},        {"happy", 5, 3},   {"angry", 8, 6},  {"sad", 21, 5},   {"surprised", 10, 19},
        {"cat", -1, 20},        {"flat", -1, 7},   {"strum", 2, -1}, {"bark_ready", 5, -1}, {"bark", -1, 3},
        {"growl", -1, 28},      {"whine", -1, 6},  {"kiss", 5, 29},  {"punch", 5, -1}};
    for (const auto& f : kFaces)
        feelings_[f.name] = {f.eye < 0 ? -1 : add("eyes_base" + std::to_string(f.eye) + ".png"),
                             f.mouth < 0 ? -1 : add("mouth_base" + std::to_string(f.mouth) + ".png")};
}

void Characters::set_icons(const std::vector<std::string>& files) {
    for (const std::string& file : files)
        if (icons_.emplace(file, int(textures_.size())).second) {
            textures_.push_back({0, 16, 16});
            texture_files_.push_back(file);
        }
}

void Characters::draw_held(FrameMesh& out, const Animator& anim, const AnimInput& input, Vec3 at, float yaw,
                           const std::string& icon, int pixels, float scale, float flop, float lift, float offset,
                           float turn, float bend, Color tint) const {
    const auto found = icons_.find(icon);
    if (found == icons_.end() || pixels <= 0) return;
    const std::vector<Xform> bones = pose(anim, input);
    const Xform hand = stance(anim, input, at, yaw) * to_player_ * bones[std::size_t(hand_)];
    constexpr float kRad = 3.14159265f / 180;
    const float cb = std::cos(bend * kRad), sb = std::sin(bend * kRad);
    const float ct = std::cos(turn * kRad), st = std::sin(turn * kRad);
    const float side = float(pixels) * 0.005f;
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    for (int c = 0; c < 4; ++c) {
        const float u = c == 0 || c == 3 ? -1.0f : 1.0f, v = c < 2 ? 1.0f : -1.0f;
        const float px = u * side * scale, py = (v * side + offset * 0.01f) * scale;
        // the node's own basis: columns (0, -0.087, 0.996), (1, 0, 0), (0, 0.996, 0.087)
        Vec3 p{py, -0.087156f * px, 0.996195f * px};
        p = {ct * p.x + st * p.z, p.y, -st * p.x + ct * p.z};
        p = p + Vec3{flop, lift, 0};
        p = {cb * p.x - sb * p.y, sb * p.x + cb * p.y, p.z};
        p = hand(p);
        out.vertices.push_back({{p.x, p.y, p.z}, {0, 1, 0}, {(u + 1) / 2, (1 - v) / 2}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    out.materials.push_back(material({{tint.r, tint.g, tint.b, tint.a}, found->second, false, true}));
    out.draws.back().blend = true;
}

void Characters::draw_podium(FrameMesh& out, float top) const {
    // two eight-sided cylinders, the darker one a touch wider and lower
    struct Drum { float radius, top, color[3]; };
    const Drum drums[]{{1.0f, top, {0.27451f, 0.109804f, 0.0392157f}},
                       {1.02f, top - 0.064f, {0.141176f, 0.0705882f, 0.0470588f}}};
    for (const Drum& d : drums) {
        auto face = [&](std::initializer_list<Vec3> corners, float light) {
            const std::uint32_t base = std::uint32_t(out.vertices.size()), start = std::uint32_t(out.indices.size());
            for (const Vec3& p : corners) out.vertices.push_back({{p.x, p.y, p.z}, {0, 1, 0}, {0, 0}, 0xffffffffu});
            for (std::uint32_t k = 2; k < corners.size(); ++k)
                for (const std::uint32_t i : {0u, k - 1, k}) out.indices.push_back(base + i);
            out.draws.push_back({start, std::uint32_t(out.indices.size()) - start,
                                 std::uint32_t(out.materials.size()), false});
            out.materials.push_back(
                material({{d.color[0] * light, d.color[1] * light, d.color[2] * light, 1}, -1, false, true}));
        };
        auto rim = [&](int i, float y) {
            const float a = float(i) * 0.785398f;
            return Vec3{std::sin(a) * d.radius, y, std::cos(a) * d.radius};
        };
        for (int i = 0; i < 8; ++i)
            face({rim(i, d.top), rim(i + 1, d.top), rim(i + 1, d.top - 0.2f), rim(i, d.top - 0.2f)},
                 0.62f + 0.2f * std::max(std::cos(float(i) * 0.785398f - 0.4f), 0.0f));
        face({rim(0, d.top), rim(1, d.top), rim(2, d.top), rim(3, d.top), rim(4, d.top), rim(5, d.top),
              rim(6, d.top), rim(7, d.top)}, 1.0f);
    }
}

void Characters::draw_card(FrameMesh& out, const std::string& icon, int pixels, Vec3 at, float yaw, float scale,
                           Color tint) const {
    const auto found = icons_.find(icon);
    if (found == icons_.end() || pixels <= 0) return;
    const float half = float(pixels) * 0.005f * scale;
    const Vec3 right{std::cos(yaw) * half, 0, -std::sin(yaw) * half}, up{0, half, 0};
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    for (int c = 0; c < 4; ++c) {
        const float u = c == 0 || c == 3 ? -1.0f : 1.0f, v = c < 2 ? 1.0f : -1.0f;
        const Vec3 p = at + right * u + up * v;
        out.vertices.push_back({{p.x, p.y, p.z}, {0, 1, 0}, {(u + 1) / 2, (1 - v) / 2}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    out.materials.push_back(material({{tint.r, tint.g, tint.b, tint.a}, found->second, false, true}));
    out.draws.back().blend = true;
}

void Characters::draw_icon(FrameMesh& out, const std::string& icon, Vec3 at, float half_w, float half_h,
                           Color tint) const {
    const auto found = icons_.find(icon);
    if (found == icons_.end()) return;
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    for (int c = 0; c < 4; ++c) {
        const float u = c == 0 || c == 3 ? -1.0f : 1.0f, v = c < 2 ? 1.0f : -1.0f;
        const Vec3 p = at + view_right_ * (u * half_w) + view_up_ * (v * half_h);
        out.vertices.push_back({{p.x, p.y, p.z}, {0, 1, 0}, {(u + 1) / 2, (1 - v) / 2}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    out.materials.push_back(material({{tint.r, tint.g, tint.b, tint.a}, found->second, false, true}));
    out.draws.back().blend = true;
}

void Characters::add_textures(WorldData& world) {
    has_water_ = false;
    for (const Material& m : world.materials)
        if (m.kind == std::uint32_t(Kind::Water)) {
            water_ = m, has_water_ = true;
            water_.flags |= kPool;
            water_.uv_offset[0] = 0.02f;                         // barely heaves
            water_.uv_scale[2] = 0.02f, water_.uv_scale[3] = 0.05f;  // and foams only at its very rim
            break;
        }
    texture_base_ = int(world.texture_flags.size());
    for (std::size_t i = 0; i < textures_.size(); ++i) {
        world.texture_flags.push_back(textures_[i][0]);
        world.texture_files.push_back(texture_files_[i]);
        // the renderer loads what materials name
        Material m{};
        m.kind = std::uint32_t(Kind::Plain);
        m.tex[0] = texture_base_ + int(i);
        world.materials.push_back(m);
    }
}

const Characters::Item* Characters::item(const std::string& id) const {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

Color Characters::chat_color(const Appearance& look) const {
    const Item* found = item(look.primary);
    if (!found) return {1, 1, 1, 1};
    return {found->color[0] * 0.95f, found->color[1] * 0.9f, found->color[2] * 0.9f, 1};
}

std::string Characters::title(const Appearance& look) const {
    const Item* found = item(look.title);
    return found ? found->title : std::string();
}

void Characters::draw_prop(FrameMesh& out, const std::string& code, const Xform& place) const {
    const auto found = props_.find(code);
    if (found == props_.end()) return;
    for (const int mesh : found->second) add_mesh(out, mesh, {}, place, {});
}

// spectral_shop.tscn's shader: see-through teal that wavers in its own space
void Characters::draw_ghost(FrameMesh& out, const std::string& code, const Xform& place) const {
    const std::size_t vertex = out.vertices.size(), first_material = out.materials.size(), first_draw = out.draws.size();
    draw_prop(out, code, Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}});
    for (std::size_t i = vertex; i < out.vertices.size(); ++i) {
        float* p = out.vertices[i].position;
        Vec3 at{p[0], p[1], p[2]};
        at.x += std::sin(clock_ * 0.1f * at.y) * 0.09f;
        at.y += std::sin(clock_ * 0.1f * at.z) * 0.09f;
        at.z += std::sin(clock_ * 0.1f * at.x) * 0.09f;
        at = place(at);
        p[0] = at.x, p[1] = at.y, p[2] = at.z;
    }
    for (std::size_t i = first_material; i < out.materials.size(); ++i) {
        Material& m = out.materials[i];
        m.kind = std::uint32_t(Kind::Ghost);
        m.albedo[0] = linear(0.054902f), m.albedo[1] = linear(0.678431f), m.albedo[2] = linear(0.501961f);
        m.albedo[3] = 0.8f;
        m.tex[0] = -1;
        m.flags = kUnshaded;
        m.p[0][1] = 1e-9f;  // already swayed above
    }
    for (std::size_t i = first_draw; i < out.draws.size(); ++i) out.draws[i].blend = true;
}

void Characters::draw_prop(FrameMesh& out, const std::string& code, Vec3 at, float yaw, float scale) const {
    const auto found = props_.find(code);
    if (found == props_.end()) return;
    const float c = std::cos(yaw), s = std::sin(yaw);
    const std::vector<Xform> bones;
    for (const int mesh : found->second) add_mesh(out, mesh, bones, Xform{{c * scale, 0, -s * scale}, {0, scale, 0}, {s * scale, 0, c * scale}, at}, {});
}

namespace {
void flat_quad(FrameMesh& out, Vec3 c, float h, float yaw = 1.5707963f) {
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    for (int i = 0; i < 4; ++i) {
        const float x = i == 0 || i == 3 ? -1.0f : 1.0f, z = i < 2 ? -1.0f : 1.0f;
        // +u along (sin, cos) of yaw, +v a quarter turn on
        const float s = std::sin(yaw), k = std::cos(yaw);
        out.vertices.push_back(
            {{c.x + (x * s - z * k) * h, c.y, c.z + (x * k + z * s) * h}, {0, 1, 0}, {(x + 1) / 2, (z + 1) / 2}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false, true});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
}
}  // namespace

void Characters::draw_ripple(FrameMesh& out, Vec3 at, int frame, float half, float yaw) const {
    flat_quad(out, at, half, yaw);
    out.materials.push_back(material({{1, 1, 1, 1}, ripples_ + std::clamp(frame, 0, 6), false, false}));  // 5 is the wake
    out.materials.back().flags |= kOnTop;
}

void Characters::draw_disc(FrameMesh& out, Vec3 floor, float size, Color color) const {
    flat_quad(out, floor + Vec3{0, 0.02f, 0}, size / 2);
    out.materials.push_back(material({{color.r, color.g, color.b, color.a}, shadow_, false, false}));
}

Xform inverse(const Xform& m);

Xform Characters::carriage(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const {
    const std::vector<Xform> bones = pose(anim, input), rest = pose(Animator{}, AnimInput{});
    std::size_t torso = std::size_t(pelvis_);
    for (std::size_t i = 0; i < bones_.size(); ++i)
        if (bones_[i].name == "torso") torso = i;
    return stance(anim, input, at, yaw) * to_player_ * bones[torso] * inverse(to_player_ * rest[torso]);
}

Xform Characters::held_grip(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const {
    return stance(anim, input, at, yaw) * to_player_ * pose(anim, input)[std::size_t(hand_)];
}

Xform Characters::torch_grip(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const {
    const Vec3 way = normalised(carriage(anim, input, at, yaw).turn({0, -0.22f, -1}));
    const Vec3 back = way * -1;  // the model looks down its own -x
    const Vec3 up = normalised(Vec3{0, 1, 0} - back * back.y);
    const Vec3 side{back.y * up.z - back.z * up.y, back.z * up.x - back.x * up.z, back.x * up.y - back.y * up.x};
    const Xform hand_at = stance(anim, input, at, yaw) * to_player_ * pose(anim, input)[std::size_t(hand_)];
    const float k = length(hand_at.x);
    return {back * k, up * k, side * k, hand_at.o};
}

Vec3 Characters::draw_worn(FrameMesh& out, const std::string& id, const Animator& anim, const AnimInput& input, Vec3 at,
                           float yaw) const {
    const std::vector<Xform> bones = pose(anim, input), rest = pose(Animator{}, AnimInput{});
    std::size_t torso = std::size_t(pelvis_);
    for (std::size_t i = 0; i < bones_.size(); ++i)
        if (bones_[i].name == "torso") torso = i;
    // where it sits on someone standing still: over the right shoulder
    const Vec3 spot = (to_player_ * rest[std::size_t(pelvis_)]).o + Vec3{0.33f, 0.56f, 0};
    const float k = length((to_player_ * rest[std::size_t(hand_)]).x);  // as big as it is in the hand
    const Xform worn{{0, 0, k}, {0, k, 0}, {-k, 0, 0}, spot};           // the lens forward
    // held to the torso bone from there, so it slides, dives and sits with it
    const Xform place = stance(anim, input, at, yaw) * to_player_ * bones[torso] *
                        inverse(to_player_ * rest[torso]) * worn;
    if (const auto found = held_.find(id); found != held_.end())
        for (const int mesh : found->second.meshes) add_mesh(out, mesh, bones, place, {});
    return place({mod_models::kTorchFront, 0, 0});
}

void Characters::draw_beam(FrameMesh& out, Vec3 from, Vec3 way, float strength) const {
    if (strength <= 0) return;
    const Vec3 side = normalised({-way.z, 0, way.x});
    const Vec3 up{side.y * way.z - side.z * way.y, side.z * way.x - side.x * way.z, side.x * way.y - side.y * way.x};
    auto glow = [&](float alpha, int picture) {
        Material m = material({{1.0f, 0.93f, 0.62f, alpha * strength}, picture, false, true});
        m.flags |= kGlow;
        return m;
    };
    struct Cone { float length, wide, alpha; };
    for (const Cone c : {Cone{3.6f, 0.95f, 0.07f}, Cone{2.4f, 0.40f, 0.10f}}) {
        const std::uint32_t base = std::uint32_t(out.vertices.size()), first = std::uint32_t(out.indices.size());
        constexpr int kSides = 8;  // few, and flat: the look of the rest
        auto put = [&](Vec3 p) { out.vertices.push_back({{p.x, p.y, p.z}, {0, 1, 0}, {0, 0}, 0xffffffffu}); };
        put(from);
        for (int i = 0; i < kSides; ++i) {
            const float a = 6.2831853f * float(i) / kSides;
            put(from + way * c.length + side * (std::cos(a) * c.wide) + up * (std::sin(a) * c.wide));
        }
        for (int i = 0; i < kSides; ++i)
            for (const std::uint32_t k : {0u, std::uint32_t(1 + i), std::uint32_t(1 + (i + 1) % kSides)})
                out.indices.push_back(base + k);
        out.draws.push_back({first, std::uint32_t(out.indices.size()) - first, std::uint32_t(out.materials.size()), true});
        out.materials.push_back(glow(c.alpha, -1));
        out.draws.back().blend = true;
    }
    // the twinkle at the lens
    const std::size_t before = out.materials.size();
    draw_sprite(out, from + way * 0.03f, 0.13f, 0, {1.0f, 0.95f, 0.7f, 0.9f * strength});
    for (std::size_t i = before; i < out.materials.size(); ++i) out.materials[i].flags |= kGlow;
}

void Characters::draw_streaks(FrameMesh& out, const std::vector<Vec3>& at, Vec3 right, float width, float height,
                              Color color) const {
    if (at.empty()) return;
    const std::uint32_t first = std::uint32_t(out.indices.size());
    for (const Vec3& p : at) {
        const std::uint32_t base = std::uint32_t(out.vertices.size());
        for (int i = 0; i < 4; ++i) {
            const Vec3 v = p + right * (i == 0 || i == 3 ? -width / 2 : width / 2) + Vec3{0, i < 2 ? height : 0, 0};
            out.vertices.push_back({{v.x, v.y, v.z}, {0, 1, 0}, {0, 0}, 0xffffffffu});
        }
        for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    }
    out.draws.push_back({first, std::uint32_t(out.indices.size()) - first, std::uint32_t(out.materials.size()), false,
                         false});
    out.materials.push_back(material({{color.r, color.g, color.b, color.a}, -1, false, true}));
}

void Characters::draw_shadow(FrameMesh& out, Vec3 floor, float size, float slope_x, float slope_z) const {
    if (size <= 0.01f) return;
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    const float h = size / 2;
    for (int c = 0; c < 4; ++c) {
        const float x = c == 0 || c == 3 ? -1.0f : 1.0f, z = c < 2 ? -1.0f : 1.0f;
        out.vertices.push_back(
            {{floor.x + x * h, floor.y + 0.025f + (x * slope_x + z * slope_z) * h, floor.z + z * h}, {0, 1, 0}, {(x + 1) / 2, (z + 1) / 2}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false, true});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    out.materials.push_back(material({{1, 1, 1, 0.333333f}, shadow_, false, false}));
}

void Characters::draw_puff(FrameMesh& out, Vec3 at, float radius, bool lit, bool teal, float floor) const {
    constexpr int kAround = 8, kDown = 5;
    const std::uint32_t base = std::uint32_t(out.vertices.size()), first = std::uint32_t(out.indices.size());
    for (int j = 0; j <= kDown; ++j)
        for (int i = 0; i <= kAround; ++i) {
            const float a = float(i) * 6.2831853f / kAround, b = float(j) * 3.14159265f / kDown;
            const Vec3 n{std::sin(b) * std::cos(a), std::cos(b), std::sin(b) * std::sin(a)};
            Vec3 p = at + n * radius;
            p.y = std::max(p.y, floor);
            out.vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {0, 0}, 0xffffffffu});
        }
    for (int j = 0; j < kDown; ++j)
        for (int i = 0; i < kAround; ++i) {
            const std::uint32_t a = base + std::uint32_t(j * (kAround + 1) + i), b = a + kAround + 1;
            for (const std::uint32_t k : {a, a + 1, b, a + 1, b + 1, b}) out.indices.push_back(k);
        }
    out.draws.push_back({first, std::uint32_t(out.indices.size()) - first, std::uint32_t(out.materials.size()), false});
    out.materials.push_back(material(teal ? PackMaterial{{0, 0.521569f, 0.513726f, 1}, -1, false, !lit}
                                          : PackMaterial{{1, 0.933333f, 0.835294f, 1}, -1, false, !lit}));
}

void Characters::draw_sprite(FrameMesh& out, Vec3 at, float size, int picture, Color tint, float tall) const {
    if (size <= 0.001f || picture < -1 || picture > 30) return;
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    const Vec3 r = view_right_, u = view_up_;
    const Vec3 n{r.y * u.z - r.z * u.y, r.z * u.x - r.x * u.z, r.x * u.y - r.y * u.x};
    for (int c = 0; c < 4; ++c) {
        const float x = c == 0 || c == 3 ? -0.5f : 0.5f, y = c < 2 ? 0.5f : -0.5f;
        const Vec3 p = at + view_right_ * (x * size) + (tall > 0 ? Vec3{0, y * tall, 0} : view_up_ * (y * size));
        out.vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {x + 0.5f, 0.5f - y}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    // -1: a plain square the light falls on (confetti)
    out.materials.push_back(material({{tint.r, tint.g, tint.b, tint.a}, picture < 0 ? -1 : particles_ + picture, false,
                                      picture >= 0}));
    out.draws.back().blend = true;
}

void Characters::draw_preview(FrameMesh& out, Vec3 at, int frame) const {
    Surface quad;
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    for (int c = 0; c < 4; ++c) {
        const float x = c == 0 || c == 3 ? -0.5f : 0.5f, z = c < 2 ? -0.5f : 0.5f;
        out.vertices.push_back({{at.x + x, at.y, at.z + z}, {0, 1, 0}, {x + 0.5f, z + 0.5f}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    out.materials.push_back(material({{1, 1, 1, 1}, preview_ + frame % 4, false, true}));
}

float Characters::seconds(const std::string& animation) const {
    const auto found = animations_.find(animation);
    return found == animations_.end() ? 0 : found->second.length;
}

Vec3 Characters::hand(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const {
    const std::vector<Xform> bones = pose(anim, input);
    return (stance(anim, input, at, yaw) * to_player_ * bones[std::size_t(hand_)]).o;
}

std::vector<BonePose> Characters::sample(const std::string& name, float time) const {
    std::vector<BonePose> out(bones_.size());
    const auto found = animations_.find(name);
    if (found == animations_.end()) return out;
    const Animation& a = found->second;
    time = a.loop && a.length > 0 ? std::fmod(time, a.length) : std::min(time, a.length);
    for (const auto& [bone, keys] : a.tracks) {
        const auto next = std::upper_bound(keys.begin(), keys.end(), time,
                                           [](float t, const Key& k) { return t < k.time; });
        BonePose& pose = out[std::size_t(bone)];
        pose = next == keys.begin() ? keys.front().pose : (next - 1)->pose;
        if (next != keys.begin() && next != keys.end()) {
            const Key& from = *(next - 1);
            mix(pose, next->pose, (time - from.time) / std::max(next->time - from.time, 1e-6f));
        }
    }
    return out;
}

// a skater's stance: feet apart along the deck, knees giving
void Characters::stance_bone(Xform& bone, const std::string& name, const AnimInput& in, float clock) const {
    constexpr float kDegree = 3.14159265f / 180;
    auto about = [&](int axis, float degrees) {
        const float c = std::cos(degrees * kDegree), s = std::sin(degrees * kDegree);
        for (Vec3* v : {&bone.x, &bone.y, &bone.z}) {
            const Vec3 was = *v;
            if (axis == 0) v->y = c * was.y - s * was.z, v->z = s * was.y + c * was.z;
            if (axis == 1) v->x = c * was.x + s * was.z, v->z = -s * was.x + c * was.z;
            if (axis == 2) v->x = c * was.x - s * was.y, v->y = s * was.x + c * was.y;
        }
    };
    // no stepping or kicking, the knees bend (the "leg" bone is the thigh and "foot" the shin)
    const float knee = 58 * in.crouch;
    const float sway = std::sin(clock * 2.3f) * 7 + std::sin(clock * 3.7f) * 3;
    const float side = name.size() > 2 && name.compare(name.size() - 2, 2, ".l") == 0 ? 1.0f : -1.0f;
    if (name == "pelvis") {
        bone.o.y -= 0.31f * (1 - std::cos(knee * kDegree));
    } else if (name.rfind("leg.", 0) == 0) {
        about(0, -knee);
        about(2, side * knee * 0.5f);  // knees apart, as they sit over a board
    } else if (name.rfind("foot.", 0) == 0) {
        about(2, -side * knee);
        about(0, 2 * knee);
    } else if (name == "torso") {
        about(0, 5 + 22 * in.crouch);
        about(1, 25 * in.twist);
        about(2, sway * 0.25f);
    } else if (name == "head") {
        about(0, -14 * in.crouch);
        about(1, 62 * in.twist);
    } else if (name.rfind("arm.", 0) == 0) {
        about(2, side * (14 + 66 * in.spread) + sway * (0.4f + in.spread));
        about(1, -side * 18 * in.spread);
    } else if (name.rfind("elbow.", 0) == 0) {
        about(0, -20 * in.crouch - 10);
    }
}

// the blend tree of player.tscn, output end last
std::vector<Xform> Characters::pose(const Animator& a, const AnimInput& input) const {
    static const std::set<std::string> kArms{"arm.l",  "arm.r",  "arml",      "armr",      "elbow.l", "elbow.r",
                                             "elbowl", "elbowr", "hand.l",    "hand.r",    "handl",   "handr",
                                             "item.r", "itemr",  "shoulder.l", "shoulder.r", "shoulderl",
                                             "shoulderr"};
    static const std::set<std::string> kLegs{"foot.l", "foot.r", "footl", "footr", "hip.l", "hip.r", "hipl",
                                             "hipr",   "leg.l",  "leg.r", "legl",  "legr",  "pelvis"};
    auto blend = [&](std::vector<BonePose>& to, const std::vector<BonePose>& with, float amount, auto wanted) {
        for (std::size_t i = 0; i < bones_.size(); ++i)
            if (wanted(bones_[i].name)) mix(to[i], with[i], amount);
    };
    auto all = [](const std::string&) { return true; };

    std::vector<BonePose> out = sample("idle", a.idle_time);
    if (a.movement > 0.001f) {
        std::vector<BonePose> moving = sample("walking", a.walk_time);
        if (a.run < -0.001f) blend(moving, sample("sneaking", a.sneak_time), -a.run, all);
        if (a.run > 0.001f) blend(moving, sample("run", a.run_time), a.run, all);
        blend(out, moving, a.movement, all);
    }
    if (a.emote_full > 0.001f || a.emote_half > 0.001f) {
        const std::vector<BonePose> emote = sample(a.emote, a.emote_time);
        if (!a.emote.empty()) {
            blend(out, emote, a.emote_full, all);
            blend(out, emote, a.emote_half,
                  [&](const std::string& b) { return kArms.count(b) || b == "head" || b == "torso"; });
        }
    }
    // arm_blend: a line of poses, 0.1 apart, chosen by the held item's arm_value
    constexpr const char* kHeld[]{"idle", "arms_holding_tool", "arms_holding_item", "-loop arms_holding_drink",
                                  "-loop arms_holding_guitar"};
    const float along = std::clamp((input.arm > 0 ? input.arm : input.holding_rod ? 0.1f : 0.0f) * 10, 0.0f, 4.0f);
    const int low = std::min(int(along), 3);
    std::vector<BonePose> carried = sample(kHeld[low], a.idle_time);
    blend(carried, sample(kHeld[low + 1], a.idle_time), along - float(low), all);
    blend(out, carried, a.arms, [&](const std::string& b) { return kArms.count(b) > 0; });
    if (a.thinking > 0.001f) blend(out, sample("thinking", a.clock), a.thinking, all);
    if (a.dive > 0.001f) blend(out, sample("diving", a.clock), a.dive, all);
    if (a.land > 0.001f) {
        // the dip of a strum, a punch or a landing
        std::vector<BonePose> crouch = sample("sneaking", 0);
        blend(crouch, sample("sneaking", seconds("sneaking") / 2), 0.5f, all);
        blend(out, crouch, a.land, [](const std::string& b) { return b == "head" || b == "torso"; });
    }
    if (a.talk > 0.001f)
        blend(out, sample("talking", a.clock), a.talk, [](const std::string& b) { return b == "head"; });
    // sitting is last in the tree and only moves the legs and pelvis
    if (a.sit > 0.001f)
        blend(out, sample("sit002", a.clock), a.sit, [&](const std::string& b) { return kLegs.count(b) > 0; });

    // on a board it stands, and is posed bone by bone below
    if (input.skating) out = sample("idle", a.idle_time);

    std::vector<Xform> global(bones_.size());
    Xform still;    // the pelvis as it was before a gyros hips swung it
    Vec3 gone[2]{};  // and how far each hip went
    for (std::size_t i = 0; i < bones_.size(); ++i) {
        Xform local = bones_[i].rest * from_pose(out[i]);
        if (i == 1 && input.lean > 0.01f) {
            // a custom pose of get_bone_pose().rotated(), wich lands on top of the pose itself
            const float c = std::cos(input.lean * 3.14159265f / 180), s = std::sin(input.lean * 3.14159265f / 180);
            const Xform back{{1, 0, 0}, {0, c, -s}, {0, s, c}, {}};
            local = bones_[i].rest * back * from_pose(out[i]) * from_pose(out[i]);
        }
        global[i] = bones_[i].parent < 0 ? local : global[std::size_t(bones_[i].parent)] * local;
        const std::string& name = bones_[i].name;
        const bool hung = bones_[i].parent == 0;  // the torso and the two hips
        const Vec3 hips = input.hips, neck = input.neck;
        const bool hipped = hips.x != 0 || hips.y != 0 || hips.z != 0;
        const float knees = std::min(0.55f, 0.6f * (std::abs(hips.x) + std::abs(hips.z)));
        const Vec3 swung = global[i].o;
        if (hipped && hung) global[i] = still * local;  // none of them turn with it
        if (input.skating) stance_bone(global[i], bones_[i].name, input, a.clock);
        // turns a bone about its own spot, in the players space
        auto swing = [&](const Xform& by) {
            Xform bend = inverse(to_player_) * by * to_player_;
            bend.o = global[i].o - bend.turn(global[i].o);
            global[i] = bend * global[i];
        };
        auto pitched = [](float a) { return Xform{{1, 0, 0}, {0, std::cos(a), std::sin(a)}, {0, -std::sin(a), std::cos(a)}, {}}; };
        auto tipped = [](float a) { return Xform{{std::cos(a), std::sin(a), 0}, {-std::sin(a), std::cos(a), 0}, {0, 0, 1}, {}}; };
        // the gyros hips, as littlebigplanet: only the bottom goes. it swings from the waist, the top stays
        // where it was and the legs lean after it so the feet stay put
        if (hipped && name == "pelvis") {
            // the knees give with it, so it sits that much lower
            const float leg = length(to_player_.turn(bones_[0].rest.o));
            global[i].o = global[i].o - inverse(to_player_).turn({0, leg * (1 - std::cos(knees)), 0});
            still = global[i];
            const Vec3 waist = (global[i] * bones_[1].rest).o;
            Xform by = inverse(to_player_) * Xform::yaw(hips.y, {0, 0, 0}) * pitched(hips.x) * tipped(-hips.z) * to_player_;
            by.o = waist - by.turn(waist);
            global[i] = by * global[i];
        } else if (hipped && name == "torso") {
            // the chest leans back against the hips and follows their twist a bit
            swing(Xform::yaw(0.35f * hips.y, {0, 0, 0}) * pitched(0.3f * hips.x) * tipped(-0.25f * hips.z));
        } else if (hipped && hung) {
            gone[name == "hip.r"] = swung - global[i].o;
            global[i].o = swung;  // the top of the leg goes with the hips
        } else if (hipped && name.rfind("foot.", 0) == 0) {
            swing(pitched(-2 * knees));  // the shin back under, as far again
        } else if (hipped && name.rfind("leg.", 0) == 0) {
            swing(pitched(knees));
            // sheared from the top down, so the soles end up right where they were
            const Vec3 moved = to_player_.turn(gone[name == "leg.r"]);
            const float leg = length(to_player_.turn(bones_[0].rest.o));  // the pelvis is that far up
            swing(Xform{{1, 0, 0}, {moved.x / leg, 1 + moved.y / leg, moved.z / leg}, {0, 0, 1}, {}});
        }
        // looking up or down, and the gyros neck: the torso goes part of the way and the head the rest
        const bool head = name == "head";
        if ((head || name == "torso") && (input.look != 0 || neck.x != 0 || neck.y != 0 || neck.z != 0)) {
            const Xform chest = Xform::yaw(0.35f * neck.y, {0, 0, 0}) * pitched(0.45f * input.look + 0.3f * neck.x) *
                                tipped(0.35f * neck.z);
            // the head comes with the chests turn already, so thats taken off
            swing(head ? Xform::yaw(neck.y, {0, 0, 0}) * pitched(input.look + neck.x) * tipped(neck.z) * inverse(chest)
                       : chest);
        }
    }
    return global;
}

Material Characters::material(const PackMaterial& m) const {
    Material out{};
    out.kind = std::uint32_t(Kind::Spatial);
    for (int c = 0; c < 3; ++c) out.albedo[c] = linear(m.color[c]);
    out.albedo[3] = m.color[3];
    out.tex[0] = m.tex < 0 ? -1 : texture_base_ + m.tex;
    out.flags = (m.unshaded ? kUnshaded : 0) | (m.glow ? kGlow : 0);
    return out;
}

void Characters::add_surface(FrameMesh& out, const Surface& s, const Material& m, bool cull) const {
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    out.draws.push_back({std::uint32_t(out.indices.size()), std::uint32_t(s.indices.size()),
                         std::uint32_t(out.materials.size()), cull});
    out.materials.push_back(m);
    for (const std::uint32_t i : s.indices) out.indices.push_back(base + i);
}

namespace {
// smooth noise in -1..1 that repeats every unit, eight hills across
float flutter(float u, float v) {
    const float x = (u - std::floor(u)) * 8, y = (v - std::floor(v)) * 8;
    const int i = int(x), j = int(y);
    auto at = [](int a, int b) {
        const std::uint32_t h = std::uint32_t((a & 7) * 73856093) ^ std::uint32_t((b & 7) * 19349663);
        return float((h * 2654435761u) >> 24) / 127.5f - 1.0f;
    };
    float fx = x - float(i), fy = y - float(j);
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    const float low = at(i, j) + (at(i + 1, j) - at(i, j)) * fx;
    const float high = at(i, j + 1) + (at(i + 1, j + 1) - at(i, j + 1)) * fx;
    return low + (high - low) * fy;
}
}  // namespace

// skins or places a mesh: `place` takes skeleton space
void Characters::add_mesh(FrameMesh& out, int index, const std::vector<Xform>& bones, const Xform& place,
                          const Material& fur) const {
    if (index < 0) return;
    const Mesh& mesh = meshes_[std::size_t(index)];
    std::vector<Xform> binds;
    for (const auto& [bone, bind] : mesh.binds) binds.push_back(bones[std::size_t(bone)] * bind);
    for (const Surface& s : mesh.surfaces) {
        const bool water = s.material >= 0 && materials_[std::size_t(s.material)].water && has_water_;
        add_surface(out, s, water ? water_ : s.material < 0 ? fur : material(materials_[std::size_t(s.material)]),
                    s.material < 0 || materials_[std::size_t(s.material)].cull);
        if (water) out.draws.back().blend = true;  // reads what lies under it
        const Xform rigid = mesh.bone == -2 ? place * mesh.offset : place;
        const bool flag = s.material >= 0 && materials_[std::size_t(s.material)].flag;
        for (std::size_t i = 0; i < s.vertices.size(); ++i) {
            Vertex v = s.vertices[i];
            Vec3 p{v.position[0], v.position[1], v.position[2]}, n{v.normal[0], v.normal[1], v.normal[2]};
            if (flag) {
                // the flag shader: noise scrolling accross it, held at the pole
                const float o = flutter(v.uv[0] * -0.2f + wave_time_ * 0.3f, v.uv[1] * -0.1f) * v.uv[0];
                p = p + Vec3{-0.5f * o, o, 0.5f * o};
            }
            if (!s.skin.empty()) {
                const Skin& k = s.skin[i];
                Vec3 at{}, dir{};
                for (int j = 0; j < 4; ++j) {
                    if (k.weight[std::size_t(j)] <= 0) continue;
                    const Xform& x = binds[k.bone[std::size_t(j)]];
                    at = at + x(p) * k.weight[std::size_t(j)];
                    dir = dir + x.turn(n) * k.weight[std::size_t(j)];
                }
                p = at, n = dir;
            }
            p = rigid(p);
            n = normalised(rigid.turn(n));
            v.position[0] = p.x, v.position[1] = p.y, v.position[2] = p.z;
            v.normal[0] = n.x, v.normal[1] = n.y, v.normal[2] = n.z;
            out.vertices.push_back(v);
        }
    }
}

// undoes a transform
Xform inverse(const Xform& m) {
    const auto cross = [](Vec3 a, Vec3 b) { return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    const Vec3 r0 = cross(m.y, m.z), r1 = cross(m.z, m.x), r2 = cross(m.x, m.y);
    const float d = m.x.x * r0.x + m.x.y * r0.y + m.x.z * r0.z, f = d != 0 ? 1 / d : 0;
    Xform out{{r0.x * f, r1.x * f, r2.x * f}, {r0.y * f, r1.y * f, r2.y * f}, {r0.z * f, r1.z * f, r2.z * f}, {}};
    out.o = out.turn(m.o) * -1.0f;
    return out;
}

// where a character's own space stands: on the slope underfoot, at its size
Xform Characters::stance(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) {
    Xform world = Xform::yaw(yaw, at);
    // QoL: standing square with a slope, turned about the feet
    const float steep = std::sqrt(anim.lean_x * anim.lean_x + anim.lean_z * anim.lean_z);
    if (steep > 0.01f) {
        const float angle = std::atan(steep);
        const Vec3 k{-anim.lean_z / steep, 0, anim.lean_x / steep};  // across the slope
        const float co = std::cos(angle), si = std::sin(angle);
        auto turn = [&](Vec3 v) {
            const Vec3 kxv{k.y * v.z - k.z * v.y, k.z * v.x - k.x * v.z, k.x * v.y - k.y * v.x};
            return v * co + kxv * si + k * ((k.x * v.x + k.y * v.y + k.z * v.z) * (1 - co));
        };
        const Vec3 feet = at - Vec3{0, kFeet, 0};
        world = {turn(world.x), turn(world.y), turn(world.z), feet + turn(world.o - feet)};
    }
    if (input.size != 1) {
        // grown or shrunk about the feet, one unit under the player's origin
        world.x = world.x * input.size, world.y = world.y * input.size, world.z = world.z * input.size;
        world.o.y += input.size - 1;
    }
    return world;
}

void Characters::draw(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input, Vec3 at,
                      float yaw, const Tackle& tackle, const Xform& body) const {
    const std::vector<Xform> bones = pose(anim, input);
    const Xform world = stance(anim, input, at, yaw) * body;
    const Xform skeleton = world * to_player_;
    const Item* species = item(look.species);
    const int kind = species && look.species == "species_dog" ? 1 : 0;

    const Item* primary = item(look.primary);
    const Item* secondary = item(look.secondary);
    const Item* pattern = item(look.pattern);
    auto fur = [&](int part) {
        Material m{};
        m.kind = std::uint32_t(Kind::Skin);
        const bool patterned = pattern && pattern->pattern[0] >= 0;
        const Item* second = patterned && secondary ? secondary : primary;
        for (int c = 0; c < 3; ++c) {
            m.albedo[c] = linear(primary ? primary->color[c] : 1);
            m.albedo2[c] = linear(second ? second->color[c] : 1);
        }
        m.albedo[3] = m.albedo2[3] = 1;
        m.tex[0] = patterned && pattern->pattern[part] >= 0 ? texture_base_ + pattern->pattern[part] : -1;
        return m;
    };
    add_mesh(out, body_, bones, skeleton, fur(0));
    const bool rabbit = rabbits_.count(look.species) != 0;
    if (species) {
        Material head = fur(1 + kind);
        if (rabbit) {
            const auto own = rabbit_fur_.find(look.pattern);
            if (own != rabbit_fur_.end()) head.tex[0] = texture_base_ + own->second;
        }
        add_mesh(out, species->meshes[kind], bones, skeleton, head);
    }
    auto wear = [&](const std::string& id) {
        // Chicago's dark Shades: the shades' frame, with nothing showing through
        const bool dark = id == "accessory_shades_dark";
        const Item* found = item(dark ? "accessory_shades" : id);
        if (!found) return;
        Material m{};
        m.kind = std::uint32_t(Kind::Spatial);
        for (int c = 0; c < 3; ++c) m.albedo[c] = linear(found->color[c]);
        const std::size_t first = out.draws.size();
        const auto fit = rabbit ? rabbit_fits_.find(id) : rabbit_fits_.end();
        add_mesh(out, fit != rabbit_fits_.end() ? fit->second : found->meshes[kind], bones, skeleton, m);
        // shades.tres is flags_transparent: the lenses' own alpha lets the eyes show
        if (!dark && id.starts_with("accessory_shades"))
            for (std::size_t i = first; i < out.draws.size(); ++i) out.draws[i].blend = true;
    };
    wear(look.undershirt), wear(look.overshirt), wear(look.legs);
    // a hood pulled up takes the hat's place
    constexpr std::string_view kHoodie = "overshirt_sweatshirt_";
    const auto hood = look.hood && look.overshirt.starts_with(kHoodie)
                          ? hoods_.find(look.overshirt.substr(kHoodie.size()))
                          : hoods_.end();
    if (hood != hoods_.end()) {
        Material m{};
        m.kind = std::uint32_t(Kind::Spatial);
        add_mesh(out, hood->second[std::size_t(kind)], bones, skeleton, m);
    } else {
        wear(look.hat);
    }
    for (const std::string& id : look.accessory) wear(id);

    // the tail swishes and wags (tail_root.gd)
    if (const Item* tail = item(look.tail)) {
        const float t = anim.clock * 1000, motion = float(std::min(input.moving, 2));
        const float swish = 140 + std::sin(t * 0.0005f) * 8 + std::sin(t * 0.01f) * 3 * motion;
        const float wag = std::sin(t * 0.001f) * 0.35f;
        const Xform holder = skeleton * bones[std::size_t(pelvis_)] * tail_holder_;
        const Xform rest = holder * euler(swish * kPi / 180, 0, -6 * kPi / 180, tail_rot_.o);
        const Vec3 size{length(rest.x), length(rest.y), length(rest.z)};
        const Vec3 rx = rest.x * (1 / size.x), ry = rest.y * (1 / size.y), rz = rest.z * (1 / size.z);
        // Godot's YXZ euler angles of where the tail wants to be
        float want[3]{std::asin(std::clamp(-rz.y, -1.0f, 1.0f)), std::atan2(rz.x, rz.z), std::atan2(rx.y, ry.y)};
        want[0] += input.sitting ? 0.5f : input.diving ? 1.0f : 0.0f;
        want[1] += input.wagging ? std::sin(t * 0.014f) : wag;
        constexpr float kFollow[3]{0.9f, 0.15f, 0.15f};
        const int steps = anim.tail_clock < 0 ? 0 : std::clamp(int(std::lround((anim.clock - anim.tail_clock) * 60)), 0, 30);
        for (int c = 0; c < 3; ++c) {
            if (anim.tail_clock < 0) anim.tail[c] = want[c];
            const float keep = std::pow(1 - kFollow[c], float(steps));
            anim.tail[c] += std::remainder(want[c] - anim.tail[c], 2 * kPi) * (1 - keep);
        }
        anim.tail_clock = anim.clock;
        Xform wagged = euler(anim.tail[0], anim.tail[1], anim.tail[2], rest.o);
        wagged.x = wagged.x * size.x, wagged.y = wagged.y * size.y, wagged.z = wagged.z * size.z;
        Material m{};
        m.kind = std::uint32_t(Kind::Spatial);
        for (int c = 0; c < 3; ++c) m.albedo[c] = linear(primary ? primary->color[c] : 1);
        add_mesh(out, tail->meshes[kind], bones, wagged, m);
    }

    // the face: sprites on the head (player_face.gd)
    const Item* eye = item(look.eye);
    const Item* nose = item(look.nose);
    const Item* mouth = item(look.mouth);
    const Item* closed = item("eye_closed");
    const Xform head = skeleton * bones[std::size_t(head_)];
    for (int i = 0; i < 6; ++i) {
        const FacePart& p = faces_[std::size_t(kind)][std::size_t(i)];
        const Item* shown = i < 2 ? eye : i < 4 ? mouth : nose;
        if (i == 5 ? !input.blush : !shown) continue;
        int tex = i == 5 ? blush_ : shown->icon;
        bool made = false;  // an emote's eyes: both the same, the left one flipped
        if (const auto felt = feelings_.find(input.face); felt != feelings_.end()) {
            const int other = i < 2 ? felt->second.first : i < 4 ? felt->second.second : -1;
            if (other >= 0) tex = other, made = i < 2;
        }
        if ((i == 2 || i == 3) && input.talk > 0 && talk_mouths_[input.talk - 1] >= 0)
            tex = talk_mouths_[input.talk - 1];
        bool flip = p.flip;
        if (i == 0) flip = shown->mirror;
        if (i == 1 && shown->alt >= 0 && !made) tex = shown->alt;
        if (i == 0 && made) flip = true;
        if (i < 2 && anim.blink > 0) {
            tex = shown->blink >= 0 ? shown->blink : closed ? closed->icon : tex;
            if (i == 0) flip = true;
        }
        if (tex < 0) continue;
        const float w = float(textures_[std::size_t(tex)][1]) / float(p.frames) * p.pixel, h = float(textures_[std::size_t(tex)][2]) * p.pixel;
        const Xform xf = head * p.xf;
        const Vec3 normal = normalised(xf.turn({0, 0, 1}));
        Surface quad;
        for (int c = 0; c < 4; ++c) {
            const float cx = c == 0 || c == 3 ? -0.5f : 0.5f, cy = c < 2 ? 0.5f : -0.5f;
            const float u = (float(p.frame) + ((c == 0 || c == 3) != flip ? 0.0f : 1.0f)) / float(p.frames), v = c < 2 ? 0.0f : 1.0f;
            const Vec3 at3 = xf({cx * w + p.offset_x * p.pixel, cy * h + p.offset_y * p.pixel, 0});
            out.vertices.push_back(
                {{at3.x, at3.y, at3.z}, {normal.x, normal.y, normal.z}, {u, v}, 0xffffffffu});
        }
        const std::uint32_t base = std::uint32_t(out.vertices.size()) - 4;
        out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false});
        for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
        out.materials.push_back(material({{1, 1, 1, 1}, tex, false, true}));
    }

    draw_held(out, look, anim, input, at, yaw, tackle, bones, skeleton);
}

void Characters::draw_held(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input, Vec3 at,
                           float yaw, const Tackle& tackle) const {
    draw_held(out, look, anim, input, at, yaw, tackle, pose(anim, input), stance(anim, input, at, yaw) * to_player_);
}

void Characters::draw_held(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input, Vec3 at,
                           float yaw, const Tackle& tackle, const std::vector<Xform>& bones, const Xform& skeleton) const {
    // the rod in the right hand, its bend between three baked poses
    Vec3 tip{};
    const auto in_hand = held_.find(tackle.held);
    const Held* model = in_hand == held_.end() ? nullptr : &in_hand->second;
    if (model && !model->rod) {
        const bool torch = tackle.held == "flashlight" || tackle.held == "flashlight_dead";
        const Xform grip = torch ? torch_grip(anim, input, at, yaw) : skeleton * bones[std::size_t(hand_)];
        for (const int mesh : model->meshes) add_mesh(out, mesh, bones, grip, {});
    }
    if (tackle.rod) {
        const bool own = model && model->rod;
        const Xform hand = skeleton * bones[std::size_t(hand_)];
        const float bend = std::clamp(tackle.bend, -1.0f, 1.0f);
        const int other = bend < 0 ? 0 : 2;
        const Mesh& straight = meshes_[std::size_t(own ? model->meshes[1] : rod_[1])];
        const Mesh& bent = meshes_[std::size_t(own ? model->meshes[std::size_t(other)] : rod_[other])];
        const float t = std::abs(bend);
        const std::size_t first_draw = out.draws.size(), first_material = out.materials.size();
        for (std::size_t s = 0; s < straight.surfaces.size() && s < bent.surfaces.size(); ++s) {
            const Surface& a = straight.surfaces[s];
            const Surface& b = bent.surfaces[s];
            add_surface(out, a, material(materials_[std::size_t(std::max(a.material, 0))]), false);
            for (std::size_t i = 0; i < a.vertices.size() && i < b.vertices.size(); ++i) {
                Vertex v = a.vertices[i];
                const Vertex& w = b.vertices[i];
                Vec3 local = lerp({v.position[0], v.position[1], v.position[2]},
                                  {w.position[0], w.position[1], w.position[2]}, t);
                if (tackle.held == "fishing_rod_skeleton") {
                    // ghostly.tres's vertex(), in the mesh's own space, so walking does not stir it
                    const Vec3 at = local + Vec3{23, 29, 31};
                    local.x += std::sin(clock_ * 0.1f * at.y) * 0.025f;
                    local.y += std::sin(clock_ * 0.1f * at.z) * 0.025f;
                    local.z += std::sin(clock_ * 0.1f * at.x) * 0.025f;
                }
                const Vec3 p = hand(local);
                const Vec3 n = normalised(hand.turn({v.normal[0], v.normal[1], v.normal[2]}));
                v.position[0] = p.x, v.position[1] = p.y, v.position[2] = p.z;
                v.normal[0] = n.x, v.normal[1] = n.y, v.normal[2] = n.z;
                out.vertices.push_back(v);
            }
        }
        if (tackle.held == "fishing_rod_skeleton") {
            // ghostly.tres: see-through teal that glows and wavers
            for (std::size_t i = first_material; i < out.materials.size(); ++i) {
                Material& m = out.materials[i];
                m.kind = std::uint32_t(Kind::Ghost);
                m.albedo[0] = linear(0.054902f), m.albedo[1] = linear(0.678431f), m.albedo[2] = linear(0.501961f);
                m.albedo[3] = 0.46f;  // a little less see-through than the original
                m.tex[0] = -1;
                m.flags = kUnshaded;
                m.p[0][1] = 1e-9f;  // already swayed above
            }
            for (std::size_t i = first_draw; i < out.draws.size(); ++i) out.draws[i].blend = true;
        }
        const Vec3* ends = own ? model->tips : tips_;
        tip = hand(lerp(ends[1], ends[std::size_t(other)], t));
        if (tackle.held == "fishing_rod_skeleton") {
            // skeleton_rod.tscn "ghostly": twelve motes, four seconds each
            const Vec3 grip = hand({0, 0, 0});
            for (int i = 0; i < 12; ++i) {
                const float life = clock_ / 4 + float(i) / 12;
                const long cycle = long(life);
                Tackle::Mote& mote = tackle.motes[std::size_t(i)];
                const std::uint32_t seed = std::uint32_t(cycle) * 12u + std::uint32_t(i);
                auto roll = [&](std::uint32_t k) { return float((seed * 2654435761u + k * 40503u) * 2246822519u >> 8) / 16777216.0f; };
                if (mote.cycle != cycle) {
                    mote.cycle = cycle;
                    // spread from the grip to past the tip, a turn each so they never bunch up
                    const float along = (float((int(cycle % 12) * 5 + i * 7) % 12) + roll(1)) / 12;
                    mote.from = lerp(grip, tip, along * 1.15f - 0.05f) +
                                Vec3{roll(2) - 0.5f, roll(3) - 0.5f, roll(8) - 0.5f} * 0.45f;
                    const Vec3 way = normalised({roll(4) - 0.5f, roll(5) - 0.5f, roll(6) - 0.5f});
                    mote.drift = way * (0.04f * (1 - 0.7f * roll(7)));
                }
                const float age = life - std::floor(life);
                const float grown = age < 0.17f ? age / 0.17f : age < 0.755f ? 1.0f : (1 - age) / 0.245f;
                draw_sprite(out, mote.from + mote.drift * (age * 4), 0.04f * grown, 0,
                            {0.627451f, 1, 0.996078f, 0.25f});
            }
        }
    }

    if (!tackle.bobber) return;
    const Item* bobber = item(look.bobber);
    if (!bobber || bobber->meshes[0] < 0) bobber = item("bobber_default");
    if (bobber) add_mesh(out, bobber->meshes[0], bones, Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, tackle.bobber_at}, {});
    if (tackle.ripple >= 0 && tackle.ripple < 6)
        draw_ripple(out, tackle.bobber_at + Vec3{0, 0.051f, 0}, tackle.ripple, 1.28f, yaw);
    if (!tackle.rod) return;
    // fishing_line.gd: eight stretched segments along a sagging curve
    const Vec3 start = tackle.bobber_at + Vec3{0, 0.2f, 0};
    const Vec3 step = (start - tip) * (1.0f / 8);
    constexpr float kSag[]{0.0f, 0.15f, 0.25f, 0.32f, 0.35f, 0.32f, 0.25f, 0.15f, 0.0f};
    for (int i = 0; i < 8; ++i) {
        const Vec3 a = start - step * float(i) + Vec3{0, kSag[i] * tackle.line_drop, 0};
        const Vec3 b = i == 7 ? tip : start - step * float(i + 1) + Vec3{0, kSag[i + 1] * tackle.line_drop, 0};
        // the segment's +y runs from a to b, stretched to the distance
        const Vec3 up = b - a;
        const float len = length(up);
        if (len < 1e-4f) continue;
        const Vec3 along = up * (1 / len);
        Vec3 side = std::abs(along.y) < 0.99f ? normalised({along.z, 0, -along.x}) : Vec3{1, 0, 0};
        const Vec3 front{side.y * along.z - side.z * along.y, side.z * along.x - side.x * along.z,
                         side.x * along.y - side.y * along.x};
        // the mesh is scaled by a tenth, but its lenght is set outright
        const Xform segment{side, along * (len * 10), front, a};
        add_mesh(out, line_, bones, segment, {});
    }
}

}  // namespace chicago
