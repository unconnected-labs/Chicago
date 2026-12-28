// the rabbit species pack (eng.rabbit) and the fur and cap pack (twi.IVoated)
#include <algorithm>
#include <stdexcept>
#include <fstream>
#include <cmath>
#include <string>

#include "player/character.hpp"
#include "save/wardrobe.hpp"
#include "player/pack_models.hpp"
#include "player/skate_anim.hpp"
#include "physics/level.hpp"

namespace chicago {

void Characters::add_packs(const std::filesystem::path& game) {
    const auto dir = game / "engine/assets/mods";
    const auto picture = [&](const std::string& name, std::uint32_t flags) {
        textures_.push_back({flags, 16, 16});
        texture_files_.push_back(dir / (name + ".png"));
        return int(textures_.size()) - 1;
    };
    const auto plain = [&](const char* id, const char* category, float r, float g, float b) -> Item& {
        return items_[id] = {category, "", {r, g, b}, {-1, -1}, {-1, -1, -1}, -1, -1, -1, false};
    };

    // the rabbit pack's meshes, skinned to the body
    const auto build = [&](const char* name, const Mesh* like) {
        Mesh made;
        made.bone = -1;
        for (const pack_models::Bind& b : pack_models::kBinds) {
            int to = 0;
            for (std::size_t i = 0; i < bones_.size(); ++i) {
                std::string bone = bones_[i].name;
                std::erase(bone, '.');
                if (bone == b.bone) to = int(i);
            }
            const float* m = b.columns;
            made.binds.emplace_back(to, Xform{{m[0], m[1], m[2]}, {m[3], m[4], m[5]}, {m[6], m[7], m[8]},
                                              {m[9], m[10], m[11]}});
        }
        for (const pack_models::Mesh& from : pack_models::kMeshes) {
            if (std::string_view(from.name) != name) continue;
            for (int s = 0; s < from.count; ++s) {
                const pack_models::Surface& in = from.surfaces[s];
                Surface out{-1, {}, {}, {}};  // -1: fur
                if (like && !like->surfaces.empty())
                    out.material = like->surfaces[std::min(std::size_t(s), like->surfaces.size() - 1)].material;
                for (int i = 0; i < in.point_count; ++i) {
                    const pack_models::Point& p = in.points[i];
                    out.vertices.push_back({{p.position[0], p.position[1], p.position[2]},
                                            {p.normal[0], p.normal[1], p.normal[2]},
                                            {p.uv[0], p.uv[1]}, 0xffffffffu});
                    out.skin.push_back({{p.bone[0], p.bone[1], p.bone[2], p.bone[3]},
                                        {p.weight[0], p.weight[1], p.weight[2], p.weight[3]}});
                }
                out.indices.assign(in.index, in.index + in.index_count);
                made.surfaces.push_back(std::move(out));
            }
        }
        meshes_.push_back(std::move(made));
        return int(meshes_.size()) - 1;
    };
    for (const char* kind : {"rabbit", "lop", "bunny", "lop_bunny"}) {
        const std::string id = std::string("species_") + kind;
        Item& item = plain(id.c_str(), "species", 0.0627f, 0.1098f, 0.1922f);
        item.meshes[0] = item.meshes[1] = build(("head_" + std::string(kind)).c_str(), nullptr);
        rabbits_.insert(id);
    }
    // a tail stands where the cat's does, and is not skinned
    if (const Item* cat = item("tail_cat"); cat && cat->meshes[0] >= 0) {
        const Xform place = meshes_[std::size_t(cat->meshes[0])].offset;
        for (const char* kind : {"rabbit", "bunny"}) {
            const int made = build(("tail_" + std::string(kind)).c_str(), nullptr);
            Mesh& tail = meshes_[std::size_t(made)];
            tail.bone = -2, tail.offset = place, tail.binds.clear();
            for (Surface& s : tail.surfaces) s.skin.clear();
            Item& item = plain(("tail_" + std::string(kind)).c_str(), "tail", 0.0627f, 0.1098f, 0.1922f);
            item.meshes[0] = item.meshes[1] = made;
        }
    }
    for (const auto& [id, name] : {std::pair{"accessory_bandaid", "bandaid"}, {"accessory_cig", "cig"},
                                   {"accessory_eyepatch", "eyepatch"}})
        if (const Item* found = item(id); found && found->meshes[0] >= 0) {
            const Mesh like = meshes_[std::size_t(found->meshes[0])];
            rabbit_fits_[id] = build(name, &like);
        }

    // fur, a pattern's pics lie the way the game's own do
    std::uint32_t flags = 0;
    if (const Item* calico = item("pattern_calico"); calico && calico->pattern[1] >= 0)
        flags = textures_[std::size_t(calico->pattern[1])][0];
    for (const char* name : {"collie", "tux", "spotted", "calico"})
        rabbit_fur_[std::string("pattern_") + name] = picture(std::string("rabbit_") + name, flags);
    for (const char* name : {"siamese", "wireframe"}) {
        Item& item = plain(("pattern_" + std::string(name)).c_str(), "pattern", 0, 0, 0);
        int k = 0;
        for (const char* part : {"body", "cat", "dog"})
            item.pattern[k++] = picture(std::string(name) + "_" + part, flags);
    }
    plain("pcolor_twi_cream", "primary_color", 1, 0.8706f, 0.6863f);
    plain("scolor_twi_cream", "secondary_color", 1, 0.8706f, 0.6863f);

    // the cap: the game's baseball cap with the pack's cloth on it
    for (const auto& [id, found] : items_)
        if (id.starts_with("hat_baseball_cap") && found.meshes[0] >= 0) {
            materials_.push_back({{1, 1, 1, 1}, picture("cap_joined_to_fish", 0), false, false, false});
            Item cap = found;
            for (int k = 0; k < 2; ++k) {
                Mesh copy = meshes_[std::size_t(found.meshes[k] < 0 ? found.meshes[0] : found.meshes[k])];
                for (Surface& s : copy.surfaces) s.material = int(materials_.size()) - 1;
                meshes_.push_back(std::move(copy));
                cap.meshes[k] = int(meshes_.size()) - 1;
            }
            items_["hat_twi_fishing_cap"] = cap;
            break;
        }

    add_wardrobe(game);
    add_skate(game);
}

// PennysCosmetics, the wizard hat and the HENESSY hoods
void Characters::add_wardrobe(const std::filesystem::path& game) {
    const auto dir = game / "engine/assets/mods";
    std::ifstream in(dir / "wardrobe.bin", std::ios::binary);
    if (!in) return;
    auto read = [&](void* to, std::size_t size) {
        if (!in.read(static_cast<char*>(to), std::streamsize(size))) throw std::runtime_error("short wardrobe.bin");
    };
    auto u32 = [&](std::uint32_t most) {
        std::uint32_t v = 0;
        read(&v, 4);
        if (v > most) throw std::runtime_error("bad wardrobe.bin");
        return v;
    };
    auto u8 = [&] {
        std::uint8_t v = 0;
        read(&v, 1);
        return v;
    };
    auto text = [&] {
        std::string s(u8(), '\0');
        read(s.data(), s.size());
        return s;
    };
    std::map<std::string, int> pictures;
    const auto picture = [&](const std::filesystem::path& file) {
        const auto found = pictures.find(file.string());
        if (found != pictures.end()) return found->second;
        unsigned char head[24]{};  // a face takes its size from its pic
        std::ifstream(file, std::ios::binary).read(reinterpret_cast<char*>(head), sizeof head);
        auto big = [&](int at) { return std::uint32_t(head[at]) << 24 | head[at + 1] << 16 | head[at + 2] << 8 | head[at + 3]; };
        textures_.push_back({0, big(16), big(20)});
        texture_files_.push_back(file);
        return pictures[file.string()] = int(textures_.size()) - 1;
    };

    char magic[4];
    read(magic, 4);
    if (std::string_view(magic, 4) != "WRD1") throw std::runtime_error("bad wardrobe.bin");
    const int first = int(meshes_.size());
    const std::uint32_t count = u32(1024);
    for (std::uint32_t k = 0; k < count; ++k) {
        Mesh made;
        made.bone = -1;
        const bool skinned = u8() != 0;
        for (std::uint32_t left = u32(64); left > 0; --left) {
            const std::string name = text();
            float m[12];
            read(m, sizeof m);
            int to = 0;
            for (std::size_t i = 0; i < bones_.size(); ++i) {
                std::string bone = bones_[i].name;
                std::erase(bone, '.');
                if (bone == name) to = int(i);
            }
            made.binds.emplace_back(to, Xform{{m[0], m[1], m[2]}, {m[3], m[4], m[5]}, {m[6], m[7], m[8]},
                                              {m[9], m[10], m[11]}});
        }
        for (std::uint32_t left = u32(16); left > 0; --left) {
            float colour[4];
            read(colour, sizeof colour);
            const std::string tex = text();
            const bool fur = u8() != 0, cull = u8() != 0;
            Surface out{-1, {}, {}, {}};
            if (!fur) {
                const int shown = tex.empty() ? -1 : picture(dir / tex);
                materials_.push_back({{colour[0], colour[1], colour[2], colour[3]}, shown, cull, false, false});
                out.material = int(materials_.size()) - 1;
            }
            out.vertices.resize(u32(65535));
            if (skinned) out.skin.resize(out.vertices.size());
            for (std::size_t i = 0; i < out.vertices.size(); ++i) {
                Vertex& v = out.vertices[i];
                read(v.position, 12);
                read(v.normal, 12);
                read(v.uv, 8);
                read(&v.color, 4);
                if (!skinned) continue;
                std::uint8_t bone[4];
                read(bone, 4);
                for (int j = 0; j < 4; ++j) {
                    if (bone[j] >= made.binds.size()) throw std::runtime_error("bad wardrobe skin");
                    out.skin[i].bone[std::size_t(j)] = bone[j];
                }
                read(out.skin[i].weight.data(), 16);
            }
            out.indices.resize(u32(1 << 20));
            for (std::uint32_t& index : out.indices) {
                std::uint16_t v = 0;
                read(&v, 2);
                if (v >= out.vertices.size()) throw std::runtime_error("bad wardrobe index");
                index = v;
            }
            made.surfaces.push_back(std::move(out));
        }
        meshes_.push_back(std::move(made));
    }

    const auto mesh = [&](const std::string& field) {
        const int m = std::atoi(field.c_str());
        return m < 0 || m >= int(count) ? -1 : first + m;
    };
    const Item* cat_tail = item("tail_cat");
    const Xform tail_place = cat_tail && cat_tail->meshes[0] >= 0 ? meshes_[std::size_t(cat_tail->meshes[0])].offset : Xform{};
    for (const auto& f : wardrobe_lines(game)) {
        if (f[0] == "hood") {
            hoods_[f[1]] = {mesh(f[2]), mesh(f[3])};
        } else if (f[0] == "item") {
            Item made{f[2], "", {std::strtof(f[7].c_str(), nullptr), std::strtof(f[8].c_str(), nullptr),
                                std::strtof(f[9].c_str(), nullptr)}, {mesh(f[10]), mesh(f[11])}, {-1, -1, -1},
                      -1, -1, -1, f[13] == "1"};
            const std::string &how = f[14], &face = f[15];
            if (how == "face" || how == "stare") {
                made.icon = picture(game / face);
                if (f[12] != "-") made.alt = picture(game / f[12]);
                if (how == "stare") made.blink = made.icon;  // nothing to shut
            } else if (how == "tail" && made.meshes[0] >= 0) {
                Mesh& tail = meshes_[std::size_t(made.meshes[0])];
                tail.bone = -2, tail.offset = tail_place, tail.binds.clear();
                for (Surface& s : tail.surfaces) s.skin.clear();
            }
            items_[f[1]] = std::move(made);
        } else if (const Item* like = item("overshirt_sweatshirt_red"); like && like->meshes[0] >= 0) {
            // a hoodie in a colour of its own: the game's, dyed
            Item made = *like;
            for (int c = 0; c < 3; ++c) made.color[c] = std::strtof(f[7 + c].c_str(), nullptr);
            for (int k = 0; k < 2; ++k) {
                Mesh copy = meshes_[std::size_t(like->meshes[k] < 0 ? like->meshes[0] : like->meshes[k])];
                for (std::size_t s = 0; s < copy.surfaces.size(); ++s) {
                    const float shade = s == 0 ? 1.0f : 0.7f;  // cuffs and hem, a touch darker
                    materials_.push_back({{made.color[0] * shade, made.color[1] * shade, made.color[2] * shade, 1},
                                          -1, true, false, false});
                    copy.surfaces[s].material = int(materials_.size()) - 1;
                }
                meshes_.push_back(std::move(copy));
                made.meshes[k] = int(meshes_.size()) - 1;
            }
            items_[f[1]] = std::move(made);
        }
    }
}

namespace {

// Godot's rotation_degrees: y, then x, then Z
Xform turned(float x, float y, float z, Vec3 at = {}) {
    const float cx = std::cos(x), sx = std::sin(x), cz = std::cos(z), sz = std::sin(z);
    const Xform rx{{1, 0, 0}, {0, cx, sx}, {0, -sx, cx}, {}};
    const Xform rz{{cz, sz, 0}, {-sz, cz, 0}, {0, 0, 1}, {}};
    Xform out = Xform::yaw(y) * rx * rz;
    out.o = at;
    return out;
}

Vec3 along(const skate_anim::Track& track, float time, Vec3 none) {
    if (!track.count) return none;
    int i = 0;
    while (i < track.count && track.keys[i].time <= time) ++i;
    const skate_anim::Key& a = track.keys[std::max(i - 1, 0)];
    const skate_anim::Key& b = track.keys[std::min(i, track.count - 1)];
    const float u = b.time > a.time ? std::clamp((time - a.time) / (b.time - a.time), 0.0f, 1.0f) : 0.0f;
    return {a.v[0] + (b.v[0] - a.v[0]) * u, a.v[1] + (b.v[1] - a.v[1]) * u, a.v[2] + (b.v[2] - a.v[2]) * u};
}

// skate_jump_curve.tres: how high the body goes over the board
float hop(float at) {
    if (at <= 0 || at >= 1) return 0;
    const bool up = at < 0.501401f;
    const float x0 = up ? 0 : 0.501401f, x1 = up ? 0.501401f : 1, y0 = up ? 0 : 0.5f, y1 = up ? 0.5f : 0;
    const float t = (at - x0) / (x1 - x0), third = (x1 - x0) / 3, s = 1 - t;
    const float c0 = y0 + third * (up ? 1.071f : 0), c1 = y1 - third * (up ? 0 : -1.09222f);
    return s * s * s * y0 + 3 * s * s * t * c0 + 3 * s * t * t * c1 + t * t * t * y1;
}

}  // namespace

void Characters::add_skate(const std::filesystem::path& game) {
    const std::filesystem::path dir = game / "engine/assets/mods";
    const auto picture = [&](const std::string& name) {
        textures_.push_back({0, 16, 16});
        texture_files_.push_back(dir / (name + ".png"));
        return int(textures_.size()) - 1;
    };
    for (const char* name : {"gauge", "gauge_level"})
        if (std::filesystem::exists(dir / ("skate_" + std::string(name) + ".png")))
            skate_cards_[name] = picture("skate_" + std::string(name));

    // skate.bin, written by tools/mod_skate.py
    std::ifstream in(dir / "skate.bin", std::ios::binary);
    if (!in) return;
    auto u32 = [&](std::uint32_t most) {
        std::uint32_t v = 0;
        in.read(reinterpret_cast<char*>(&v), 4);
        if (!in || v > most) throw std::runtime_error("bad skate.bin");
        return v;
    };
    auto floats = [&](float* to, int n) {
        if (!in.read(reinterpret_cast<char*>(to), n * 4)) throw std::runtime_error("short skate.bin");
    };
    std::vector<Xform> hands(u32(16));
    for (Xform& hand : hands) {
        float m[12];
        floats(m, 12);
        hand = {{m[0], m[1], m[2]}, {m[3], m[4], m[5]}, {m[6], m[7], m[8]}, {m[9], m[10], m[11]}};
    }
    // the pics are numbered in the file as they are on disk
    std::map<std::uint32_t, int> pictures;
    for (std::uint32_t left = u32(256); left > 0; --left) {
        std::string name(u32(64), '\0');
        in.read(name.data(), std::streamsize(name.size()));
        const std::uint32_t frames = u32(256), surfaces = u32(256);
        if (frames == 0) throw std::runtime_error("bad skate.bin");
        Model model;
        std::vector<Mesh> made(frames);
        for (Mesh& m : made) m.bone = -1;
        for (std::uint32_t s = 0; s < surfaces; ++s) {
            float colour[4];
            floats(colour, 4);
            const std::uint32_t tex = u32(0xffffffffu), flags = u32(255), count = u32(1 << 18), indices = u32(1 << 20);
            if (tex != 0xffffffffu && !pictures.count(tex)) pictures[tex] = picture("skate_tex_" + std::to_string(tex));
            materials_.push_back({{colour[0], colour[1], colour[2], colour[3]}, tex == 0xffffffffu ? -1 : pictures[tex],
                                  (flags & 4) == 0, (flags & 1) != 0, false});
            model.blend.push_back((flags & 2) != 0);
            Surface base{int(materials_.size()) - 1, std::vector<Vertex>(count), {}, {}};
            std::vector<Surface> each(frames, base);
            for (Surface& surface : each)
                for (Vertex& v : surface.vertices) {
                    floats(v.position, 3);
                    floats(v.normal, 3);
                    v.color = 0xffffffffu;
                }
            for (std::uint32_t i = 0; i < count; ++i) {
                float uv[2];
                floats(uv, 2);
                for (Surface& surface : each) surface.vertices[i].uv[0] = uv[0], surface.vertices[i].uv[1] = uv[1];
            }
            std::vector<std::uint32_t> index(indices);
            for (std::uint32_t& i : index) i = u32(count ? count - 1 : 0);
            for (std::uint32_t f = 0; f < frames; ++f) {
                each[f].indices = index;
                made[f].surfaces.push_back(std::move(each[f]));
            }
        }
        for (Mesh& m : made) {
            meshes_.push_back(std::move(m));
            model.frames.push_back(int(meshes_.size()) - 1);
        }
        // a park piece is a prop like any other
        if (name.rfind("skate_", 0) == 0) props_[name] = {model.frames[0]};
        if (name.rfind("board", 0) == 0 && name.size() == 6) {
            const int b = name[5] - '0';
            if (b >= 0 && b < 5 && std::size_t(b) < hands.size()) {
                Mesh held = meshes_[std::size_t(model.frames[0])];
                held.bone = -2;
                held.offset = hands[std::size_t(b)];
                meshes_.push_back(std::move(held));
                held_[kBoardIds[b]] = {false, {int(meshes_.size()) - 1}, {}};
            }
        }
        skate_models_[name] = std::move(model);
    }
}

void Characters::draw_model(FrameMesh& out, const std::string& name, const Xform& place, int frame) const {
    const auto found = skate_models_.find(name);
    if (found == skate_models_.end()) return;
    const Model& model = found->second;
    const std::size_t first = out.draws.size();
    add_mesh(out, model.frames[std::size_t(std::max(frame, 0)) % model.frames.size()], {}, place, {});
    for (std::size_t i = 0; i < model.blend.size() && first + i < out.draws.size(); ++i)
        if (model.blend[i]) out.draws[first + i].blend = true;
}

void Characters::draw_card(FrameMesh& out, const std::string& name, Vec3 at, float wide, float tall) const {
    const auto found = skate_cards_.find(name);
    if (found == skate_cards_.end()) return;
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    const Vec3 r = view_right_ * wide, u = view_up_ * tall;
    const Vec3 n{view_right_.y * view_up_.z - view_right_.z * view_up_.y,
                 view_right_.z * view_up_.x - view_right_.x * view_up_.z,
                 view_right_.x * view_up_.y - view_right_.y * view_up_.x};
    for (int c = 0; c < 4; ++c) {
        const float x = c == 0 || c == 3 ? -0.5f : 0.5f, y = c < 2 ? 0.5f : -0.5f;
        const Vec3 p = at + r * x + u * y;
        out.vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {x + 0.5f, 0.5f - y}, 0xffffffffu});
    }
    out.draws.push_back({std::uint32_t(out.indices.size()), 6, std::uint32_t(out.materials.size()), false});
    for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + k);
    out.materials.push_back(material({{1, 1, 1, 1}, found->second, false, true}));
}

void Characters::draw_ring(FrameMesh& out, Vec3 at, float radius, float spin, Color color) const {
    constexpr int kSides = 16;
    if (radius <= 0 || color.a <= 0) return;
    const std::uint32_t base = std::uint32_t(out.vertices.size());
    for (int i = 0; i < kSides; ++i) {
        const float a = spin + float(i) * 6.2831853f / kSides;
        for (const float r : {radius * 0.72f, radius}) {
            const Vec3 p = at + Vec3{std::cos(a) * r, 0, std::sin(a) * r};
            out.vertices.push_back({{p.x, p.y, p.z}, {0, 1, 0}, {0, 0}, 0xffffffffu});
        }
    }
    const std::uint32_t first = std::uint32_t(out.indices.size());
    for (int i = 0; i < kSides; ++i) {
        const std::uint32_t a = base + std::uint32_t(i) * 2, b = base + std::uint32_t((i + 1) % kSides) * 2;
        for (const std::uint32_t k : {a, a + 1, b + 1, a, b + 1, b}) out.indices.push_back(k);
    }
    out.draws.push_back({first, kSides * 6, std::uint32_t(out.materials.size()), true});
    out.materials.push_back(material({{color.r, color.g, color.b, color.a}, -1, false, true}));
}

void skate_ease(SkatePose& p) {
    constexpr float kDegree = 3.14159265f / 180, kQuarter = 1.5707963f;
    const bool left = p.move == SkateMove::WallLeft, right = p.move == SkateMove::WallRight;
    const bool wall = left || right, rail = p.move == SkateMove::GrindSide, flying = p.air >= 0;
    const bool manual = p.move == SkateMove::Manual && !flying;
    const auto to = [](float& value, float want, float by) { value += (want - value) * by; };
    // side on to the way, on a wall, to whichever side the wall is
    to(p.facing, left ? kQuarter : -kQuarter, 0.16f);
    // the knees: a pop off the ground, tucked up through the air
    const float bend = flying && !wall ? (p.air < 0.08f ? 0.15f : p.air < 0.5f ? 1.0f : 0.45f)
                       : wall          ? 0.7f
                       : rail          ? 0.55f
                       : manual        ? 0.35f
                                       : 0.12f;
    // getting on: knees up until the board is there, then down into them
    const bool boarding = (p.move == SkateMove::Mount || p.move == SkateMove::StepOn) && p.since < kMountTime * 0.7f;
    to(p.crouch, boarding ? 1.0f : std::min(1.0f, bend + p.squash * 1.4f), 0.3f);
    to(p.spread, rail || wall ? 0.9f : manual ? 1.0f : flying ? 0.8f : 0.2f, 0.14f);
    to(p.twist, left ? -1.0f : 1.0f, 0.16f);  // head to the front
    // feet to the wall, head out from it
    to(p.roll, right ? 52 * kDegree : left ? -52 * kDegree : 0.0f, 0.22f);
    to(p.side, right ? 0.25f : left ? -0.25f : 0.0f, 0.22f);
    to(p.pitch, manual ? (18 + p.teeter * 10) * kDegree : 0.0f, 0.25f);
    to(p.back, manual ? 0.15f : 0.0f, 0.25f);
    to(p.lift, rail ? 0.22f : manual ? 0.3f : 0.12f, 0.2f);
}

void Characters::draw_skater(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input,
                             Vec3 at, float yaw, int board, const SkatePose& pose,
                             bool rider_shown) const {
    constexpr float kDegree = 3.14159265f / 180;
    const bool left = pose.move == SkateMove::WallLeft, right = pose.move == SkateMove::WallRight;
    const bool manual = pose.move == SkateMove::Manual && pose.air < 0;
    // where the body goes over the board, in the player's own space
    Vec3 body{0, pose.lift + std::sin(anim.clock * 5.3f) * 0.012f - pose.squash * 0.07f, pose.back};
    if (pose.move == SkateMove::StepOn) {  // from beside it, with a little hop
        const float u = std::clamp((pose.since / kMountTime - 0.35f) / 0.65f, 0.0f, 1.0f);
        body.x -= 0.45f * (1 - u * u * (3 - 2 * u));
        body.y += 0.3f * std::sin(u * 3.14159265f) - pose.lift * (1 - u);
    }
    if (pose.air >= 0 && !left && !right) body.y += 0.1f + hop(pose.air * 60 / 40);  // not off a wall
    // the whole of it leans into a turn or over to a wall, about the feet
    const Vec3 feet{0, -kFeet, 0};
    const Xform lean = Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, feet + Vec3{pose.side, 0, 0}} *
                       turned(0, 0, pose.lean + pose.roll) * Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, feet * -1.0f};
    // our own, off a mushroom: a backflip with a full turn
    const bool big = pose.move == SkateMove::BigAir, mount = pose.move == SkateMove::Mount;
    const bool step = pose.move == SkateMove::StepOn;
    const float through = std::clamp(pose.since / (big ? 1.2f : kMountTime), 0.0f, 1.0f);
    const float eased = through * through * (3 - 2 * through);
    const float whole = 6.2831853f * eased;
    const Vec3 middle = feet + Vec3{0, 0.75f, 0};
    const Xform flip = big ? Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, middle} * turned(whole, 0, 0) *
                                 Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, middle * -1.0f}
                           : Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
    const Xform rider = lean * flip * Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, body + feet} *
                        turned(pose.pitch, 0, 0) * turned(0, pose.facing + (big ? whole : 0.0f), 0) * Xform{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, feet * -1.0f};
    AnimInput stood = input;
    stood.crouch = pose.crouch, stood.spread = pose.spread, stood.twist = pose.twist;
    stood.kick = -1;
    if (rider_shown) draw(out, look, anim, stood, at, yaw, {}, rider);

    if (board < 0 || board >= 5) return;
    // sliding or riding a wall the board stays in line with the way
    const bool along_way = left || right || pose.move == SkateMove::GrindSide;
    const skate_anim::BoardAnim& play = skate_anim::kBoard[int(along_way || big || mount || step ? SkateMove::Roll : pose.move)];
    const float time = play.loop && play.length > 0 ? std::fmod(pose.since, play.length)
                                                    : std::min(pose.since, play.length);
    Vec3 where = along(play.move, time, {0, -1.1f, 0});
    Vec3 angles = along(play.turn, time, {0, 0, 0}) * kDegree;
    if (manual) angles.x += pose.teeter * 10 * kDegree;
    where.y += 1.1f - kFeet;  // its wheels on the ground, where the mod sinks them
    if (big) {
        angles.y += whole, angles.z += 2 * whole;
        where.y -= 0.5f * std::sin(through * 3.14159265f);  // kicked well away, and caught
    } else if (mount || step) {
        // out of the hand in front of them, on edge
        const float u = std::clamp(through / (step ? 0.45f : 0.65f), 0.0f, 1.0f);
        const float held = 1 - u * u;
        where.x += 0.45f * held, where.y += (step ? 0.7f : 0.55f) * held;
        angles.z += 1.45f * held;
        angles.x -= 0.35f * held;
    }
    Xform deck = turned(angles.x, angles.y, angles.z, where);
    deck.x = deck.x * 2, deck.y = deck.y * 2, deck.z = deck.z * 2;  // SkateboardMesh is twice the size
    draw_model(out, "board" + std::to_string(board), stance(anim, input, at, yaw) * lean * deck);
}

}  // namespace chicago
