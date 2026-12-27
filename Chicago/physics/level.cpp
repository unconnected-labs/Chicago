#include "physics/level.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace chicago {
namespace {

constexpr float kCell = 4.0f;
constexpr float kFloor = 0.7f;  // normal.y of the steepest floor (45 degrees)
constexpr float kSnap = 0.4f;   // the original's snap vector

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// the point of a triangle closest to p (Ericson, real-time collision Detection)
Vec3 closest(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const Vec3 bp = p - b;
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const Vec3 cp = p - c;
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float denom = 1 / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

}  // namespace

float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(Vec3 v) { return std::sqrt(dot(v, v)); }

bool Box::contains(Vec3 p, float margin) const {
    return p.x >= lo.x - margin && p.y >= lo.y - margin && p.z >= lo.z - margin && p.x <= hi.x + margin &&
           p.y <= hi.y + margin && p.z <= hi.z + margin;
}

Level::Level(const std::filesystem::path& zone_txt) {
    std::ifstream in(zone_txt);
    if (!in) throw std::runtime_error("missing " + zone_txt.string());
    auto vec = [](std::istream& s) { Vec3 v; s >> v.x >> v.y >> v.z; return v; };
    const std::string here = zone_txt.parent_path().filename().string();
    // QoL: the void's floor is wider than the original's 30, out to 50
    constexpr Vec3 kVoid{-295.243f, 0, -399.407f};
    const auto widened = [&](Vec3 p) {
        if (here != "void_zone") return p;
        return Vec3{kVoid.x + (p.x - kVoid.x) * 5 / 3, p.y, kVoid.z + (p.z - kVoid.z) * 5 / 3};
    };
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        std::string tag, name;
        s >> tag;
        if (tag == "solid") {
            const Vec3 a = vec(s), b = vec(s), c = vec(s);
            add_triangle(widened(a), widened(b), widened(c));
        } else if (tag == "ground") {
            s >> name;
            const Vec3 a = vec(s), b = vec(s), c = vec(s);
            add_ground(name == "gravel" ? Ground::Gravel : name == "wood" ? Ground::Wood
                       : name == "stone" ? Ground::Stone : Ground::Sand, a, b, c);
        } else if (tag == "cam") {
            const Vec3 a = vec(s), b = vec(s), c = vec(s);
            add_camera_triangle(a, b, c);
        } else if (tag == "bob") {
            const Vec3 a = vec(s), b = vec(s), c = vec(s);
            add_water_triangle(a, b, c);
        } else if (tag == "water") {
            const Vec3 lo = vec(s), hi = vec(s);
            water.push_back({lo, hi});
        } else if (tag == "spawn") {
            s >> name;
            spawns[name] = vec(s);
        } else if (tag == "npc") {
            s >> name;
            npcs.push_back({name, vec(s)});
        } else if (tag == "npccam" && !npcs.empty()) {
            npcs.back().filmed = true;
            npcs.back().cam = vec(s), npcs.back().look = vec(s);
        } else if (tag == "depot" && !npcs.empty()) {
            npcs.back().popup = true;
            for (Vec3& column : npcs.back().base) column = vec(s);
        } else if (tag == "part") {
            Part part;
            s >> part.id;
            for (Vec3& column : part.base) column = vec(s);
            parts.push_back(part);
        } else if (tag == "head" && !parts.empty()) {
            parts.back().neck = vec(s), parts.back().neck_scale = vec(s);
        } else if (tag == "sign") {
            Sign sign{vec(s), {}};
            std::getline(s >> std::ws, name);
            std::istringstream lines(name);
            for (std::string part; std::getline(lines, part, '|');) sign.lines.push_back(part);
            signs.push_back(sign);
        } else if (tag == "fish") {
            FishArea area;
            area.box.lo = vec(s);
            area.box.hi = vec(s);
            s >> area.type >> area.boost >> area.junk >> area.quality >> area.alt >> area.alt_chance >> area.locked;
            fishing.push_back(area);
        } else if (tag == "bush") {
            Bush bush{vec(s), 1};
            s >> bush.scale;
            bushes.push_back(bush);
        } else if (tag == "bounce") {
            Box box;
            box.lo = vec(s);
            box.hi = vec(s);
            bouncers.push_back(box);
        } else if (tag == "popup") {
            Popup p;
            p.at = vec(s);
            s >> p.pixel;
            popups.push_back(p);
        } else if (tag == "fall") {
            Fall fall;
            fall.at = vec(s), fall.x = vec(s), fall.z = vec(s);
            falls.push_back(fall);
        } else if (tag == "chalk") {
            Canvas canvas{};
            s >> canvas.id;
            canvas.at = vec(s);
            s >> canvas.radius;
            canvases.push_back(canvas);
        } else if (tag == "roar") {
            roars.push_back(vec(s));
        } else if (tag == "point") {
            std::string group;
            s >> group;
            (group == "fish_spawn"      ? fish_points
             : group == "tank"           ? tank_points
             : group == "aqua_spawn_loc" ? swim_points
             : group == "trash_point"    ? trash_points
             : group == "shoreline_point" ? shore_points
                                         : hidden_points)
                .push_back(vec(s));
        } else if (tag == "exit") {
            Exit e;
            e.box.lo = vec(s);
            e.box.hi = vec(s);
            s >> e.zone >> e.spawn >> e.cash;
            std::getline(s >> std::ws, e.text);
            exits.push_back(e);
        }
    }
    // ours: the original's lighthouse door only goes up
    const auto top = spawns.find("lighthouse_spawn");
    const auto door = std::find_if(exits.begin(), exits.end(), [](const Exit& e) { return e.spawn == "lighthouse_spawn"; });
    if (top != spawns.end() && door != exits.end()) {
        Exit down = *door;
        down.box.lo = top->second - Vec3{1.8f, 1.5f, 1.8f};
        down.box.hi = top->second + Vec3{1.8f, 1.5f, 1.8f};
        down.spawn = "lighthouse_foot";
        down.text = "CLIMB DOWN";
        const Vec3 lo = door->box.lo, hi = door->box.hi;
        // the door faces west: the middle of its box is in the wall
        spawns["lighthouse_foot"] = {lo.x - 0.8f, lo.y + 2.0f, (lo.z + hi.z) / 2};
        exits.push_back(down);
    }
    if (here == "hub_building_zone" || here == "aquarium_zone")
        transport = {"void_zone", "void_entrance", "you feel a light breeze..."};
    else if (here == "void_zone") {
        transport = {"main_zone", "tutorial_spawn", "you feel warm once again..."};
        // the sea is under the void too: a bobber goes through the floor to it
        through_floor = true;
        const Vec3 a = kVoid + Vec3{-60, -1.2f, -60}, b = kVoid + Vec3{60, -1.2f, -60};
        const Vec3 c = kVoid + Vec3{60, -1.2f, 60}, d = kVoid + Vec3{-60, -1.2f, 60};
        add_water_triangle(a, b, c);
        add_water_triangle(a, c, d);
    }
    // ours: some of the orignal's fish spots lie on the river's stones and under its bridges,
    // ringed where no bobber can go
    std::erase_if(fish_points, [&](Vec3 p) {
        for (int i = 0; i < 9; ++i) {
            const float turn = float(i) * 0.785398f, out = i == 8 ? 0.0f : 1.0f;
            const float x = p.x + std::cos(turn) * out, z = p.z + std::sin(turn) * out;
            float surface = 0, ground = 0;
            if (!casts_into(x, z, p.y + 3, surface)) return true;
            if (floor_below(x, z, p.y + 4, ground) && ground > surface - 0.4f) return true;  // a stone, or all but one
        }
        return false;
    });
    fixed_[0] = triangles_.size(), fixed_[1] = casting_.size(), fixed_[2] = water.size(), fixed_[3] = fishing.size();
}

void Level::add_triangle(Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 n = cross(b - a, c - a);
    const float size = length(n);
    if (size < 1e-8f) return;
    const int index = int(triangles_.size());
    triangles_.push_back({a, b, c, std::abs(n.y) / size, std::max({a.y, b.y, c.y})});
    const int x0 = int(std::floor(std::min({a.x, b.x, c.x}) / kCell)), x1 = int(std::floor(std::max({a.x, b.x, c.x}) / kCell));
    const int z0 = int(std::floor(std::min({a.z, b.z, c.z}) / kCell)), z1 = int(std::floor(std::max({a.z, b.z, c.z}) / kCell));
    for (int x = x0; x <= x1; ++x)
        for (int z = z0; z <= z1; ++z) grid_[cell(x, z)].push_back(index);
}

void Level::Columns::add(int index, Vec3 a, Vec3 b, Vec3 c) {
    const int x0 = int(std::floor(std::min({a.x, b.x, c.x}) / kCell)), x1 = int(std::floor(std::max({a.x, b.x, c.x}) / kCell));
    const int z0 = int(std::floor(std::min({a.z, b.z, c.z}) / kCell)), z1 = int(std::floor(std::max({a.z, b.z, c.z}) / kCell));
    if (std::int64_t(x1 - x0 + 1) * (z1 - z0 + 1) > 64) return wide.push_back(index);
    for (int x = x0; x <= x1; ++x)
        for (int z = z0; z <= z1; ++z) cells[cell(x, z)].push_back(index);
}

void Level::Columns::trim(std::size_t count) {
    auto added = [count](int i) { return std::size_t(i) >= count; };
    for (auto& [at, list] : cells) std::erase_if(list, added);
    std::erase_if(wide, added);
}

template <class F> bool Level::Columns::any(float x, float z, F&& test) const {
    if (std::any_of(wide.begin(), wide.end(), test)) return true;
    const auto found = cells.find(cell(int(std::floor(x / kCell)), int(std::floor(z / kCell))));
    return found != cells.end() && std::any_of(found->second.begin(), found->second.end(), test);
}

void Level::add_ground(Ground kind, Vec3 a, Vec3 b, Vec3 c) {
    ground_columns_.add(int(grounds_.size()), a, b, c);
    grounds_.push_back({a, b, c, kind});
}

void Level::add_water_triangle(Vec3 a, Vec3 b, Vec3 c) {
    water_columns_.add(int(casting_.size()), a, b, c);
    casting_.push_back({a, b, c});
}

void Level::add_camera_triangle(Vec3 a, Vec3 b, Vec3 c) {
    camera_columns_.add(int(camera_.size()), a, b, c);
    camera_.push_back({a, b, c});
}

bool Level::floor_below(float x, float z, float from, float& height) const {
    const auto found = grid_.find(cell(int(std::floor(x / kCell)), int(std::floor(z / kCell))));
    if (found == grid_.end()) return false;
    bool any = false;
    for (const int i : found->second) {
        const Triangle& t = triangles_[std::size_t(i)];
        if (t.up < kFloor) continue;
        const float d = (t.b.z - t.c.z) * (t.a.x - t.c.x) + (t.c.x - t.b.x) * (t.a.z - t.c.z);
        const float u = ((t.b.z - t.c.z) * (x - t.c.x) + (t.c.x - t.b.x) * (z - t.c.z)) / d;
        const float v = ((t.c.z - t.a.z) * (x - t.c.x) + (t.a.x - t.c.x) * (z - t.c.z)) / d;
        if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
        const float y = u * t.a.y + v * t.b.y + (1 - u - v) * t.c.y;
        if (y <= from && (!any || y > height)) {
            height = y;
            any = true;
        }
    }
    return any;
}

bool Level::overhead(Vec3 at) const {
    const auto found = grid_.find(cell(int(std::floor(at.x / kCell)), int(std::floor(at.z / kCell))));
    if (found == grid_.end()) return false;
    for (const int i : found->second) {
        const Triangle& t = triangles_[std::size_t(i)];
        const float d = (t.b.z - t.c.z) * (t.a.x - t.c.x) + (t.c.x - t.b.x) * (t.a.z - t.c.z);
        if (std::abs(d) < 1e-6f) continue;  // a wall, edge on
        const float u = ((t.b.z - t.c.z) * (at.x - t.c.x) + (t.c.x - t.b.x) * (at.z - t.c.z)) / d;
        const float v = ((t.c.z - t.a.z) * (at.x - t.c.x) + (t.a.x - t.c.x) * (at.z - t.c.z)) / d;
        if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
        if (u * t.a.y + v * t.b.y + (1 - u - v) * t.c.y > at.y) return true;
    }
    return false;
}

void Level::add_mark(Vec3 a, Vec3 b, Vec3 c) {
    const int index = int(marks_.size());
    marks_.push_back({a, b, c});
    const int x0 = int(std::floor(std::min({a.x, b.x, c.x}) / kCell)), x1 = int(std::floor(std::max({a.x, b.x, c.x}) / kCell));
    const int z0 = int(std::floor(std::min({a.z, b.z, c.z}) / kCell)), z1 = int(std::floor(std::max({a.z, b.z, c.z}) / kCell));
    for (int x = x0; x <= x1; ++x)
        for (int z = z0; z <= z1; ++z) mark_grid_[cell(x, z)].push_back(index);
}

void Level::load_marks(const std::filesystem::path& file) {
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        std::string tag;
        Vec3 v[3];
        s >> tag;
        for (Vec3& p : v) s >> p.x >> p.y >> p.z;
        if (tag == "map" && s) add_mark(v[0], v[1], v[2]);
    }
    fixed_marks_ = marks_.size();
    charted_ = !marks_.empty();
}

int Level::rail_under(Vec3 feet) const {
    int found = -1;
    float nearest = 1.0f;
    for (std::size_t i = 0; i < rails.size(); ++i) {
        const Vec3 d = rails[i].b - rails[i].a;
        const float t = dot(feet - rails[i].a, d) / std::max(dot(d, d), 1e-6f);
        if (t < 0 || t > 1) continue;
        const Vec3 p = rails[i].a + d * t;
        const float flat = std::hypot(feet.x - p.x, feet.z - p.z), up = feet.y - p.y;
        if (flat < nearest && up > -0.6f && up < 0.9f) nearest = flat, found = int(i);
    }
    return found;
}

int Level::rail_after(int from, Vec3 end) const {
    for (std::size_t i = 0; i < rails.size(); ++i)
        if (int(i) != from && (length(rails[i].a - end) < 0.3f || length(rails[i].b - end) < 0.3f)) return int(i);
    return -1;
}

bool Level::plain_floor(Vec3 feet) const {
    const auto found = mark_grid_.find(cell(int(std::floor(feet.x / kCell)), int(std::floor(feet.z / kCell))));
    if (found != mark_grid_.end())
        for (const int i : found->second) {
            const Mark& t = marks_[std::size_t(i)];
            const float d = (t.b.z - t.c.z) * (t.a.x - t.c.x) + (t.c.x - t.b.x) * (t.a.z - t.c.z);
            if (std::abs(d) < 1e-8f) continue;
            const float u = ((t.b.z - t.c.z) * (feet.x - t.c.x) + (t.c.x - t.b.x) * (feet.z - t.c.z)) / d;
            const float v = ((t.c.z - t.a.z) * (feet.x - t.c.x) + (t.a.x - t.c.x) * (feet.z - t.c.z)) / d;
            if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
            const float y = u * t.a.y + v * t.b.y + (1 - u - v) * t.c.y;
            if (std::abs(y - feet.y) < 0.25f) return true;
        }
    if (charted_) return false;
    // an unmarked zone is all plain, but for what has been set down in it
    for (std::size_t i = fixed_[0]; i < triangles_.size(); ++i) {
        const Triangle& t = triangles_[i];
        const Vec3 m = (t.a + t.b + t.c) * (1.0f / 3);
        if (length(Vec3{m.x - feet.x, 0, m.z - feet.z}) < 1.5f && std::abs(m.y - feet.y) < 0.25f) return false;
    }
    return true;
}

bool Level::plain_wall(Vec3 from, Vec3 to, Vec3* out) const {
    const Vec3 way = to - from;
    for (const float f : {0.0f, 1.0f}) {
        const Vec3 p = from + way * f;
        const auto found = mark_grid_.find(cell(int(std::floor(p.x / kCell)), int(std::floor(p.z / kCell))));
        if (found == mark_grid_.end()) continue;
        for (const int i : found->second) {
            const Mark& t = marks_[std::size_t(i)];
            const Vec3 e1 = t.b - t.a, e2 = t.c - t.a, n = cross(e1, e2);
            const float size = length(n);
            if (size < 1e-8f || std::abs(n.y) / size > 0.4f) continue;  // floors and roofs
            const Vec3 h = cross(way, e2);
            const float det = dot(e1, h);
            if (std::abs(det) < 1e-8f) continue;
            const Vec3 s = from - t.a, q = cross(s, e1);
            const float u = dot(s, h) / det, v = dot(way, q) / det, along = dot(e2, q) / det;
            if (u >= 0 && v >= 0 && u + v <= 1 && along >= 0 && along <= 1) {
                if (out) {
                    Vec3 flat{n.x, 0, n.z};
                    flat = flat * (1 / std::max(length(flat), 1e-6f));
                    *out = dot(flat, way) > 0 ? flat * -1.0f : flat;
                }
                return true;
            }
        }
    }
    return false;
}

bool Level::in_area(Vec3 at, int kind) const {
    for (const Area& a : areas_) {
        if (a.kind != kind) continue;
        const Vec3 d = at - a.at;
        auto inside = [&](Vec3 axis) {
            const float size = dot(axis, axis);
            return size > 1e-8f && std::abs(dot(d, axis)) <= size + 0.3f * std::sqrt(size);  // and the rider's own width
        };
        if (inside(a.x) && inside(a.y) && inside(a.z)) return true;
    }
    return false;
}

void Level::clear_added() {
    for (auto& [at, list] : grid_) std::erase_if(list, [&](int i) { return std::size_t(i) >= fixed_[0]; });
    triangles_.resize(fixed_[0]);
    casting_.resize(fixed_[1]);
    water_columns_.trim(fixed_[1]);
    water.resize(fixed_[2]);
    fishing.resize(fixed_[3]);
    for (auto& [at, list] : mark_grid_) std::erase_if(list, [&](int i) { return std::size_t(i) >= fixed_marks_; });
    marks_.resize(fixed_marks_);
    areas_.clear(), rails.clear();  // only pieces set down have any
}

void Level::add_shape(const std::string& line, Vec3 at, float yaw) {
    std::istringstream s(line);
    std::string tag;
    s >> tag;
    const float c = std::cos(yaw), n = std::sin(yaw);
    auto placed = [&] {
        Vec3 v;
        s >> v.x >> v.y >> v.z;
        return at + Vec3{v.x * c + v.z * n, v.y, v.z * c - v.x * n};
    };
    if (tag == "solid" || tag == "bob") {
        const Vec3 a = placed(), b = placed(), d = placed();
        tag == "solid" ? add_triangle(a, b, d) : add_water_triangle(a, b, d);
        return;
    }
    if (tag == "map") {  // part of a park piece that counts as plain ground
        const Vec3 a = placed(), b = placed(), d = placed();
        add_triangle(a, b, d);
        add_mark(a, b, d);
        return;
    }
    if (tag == "rail") {
        const Vec3 a = placed(), b = placed();
        rails.push_back({a, b});
        return;
    }
    if (tag == "boost" || tag == "jump") {
        const Vec3 middle = placed();
        const Vec3 x = placed() - at, y = placed() - at, z = placed() - at;
        areas_.push_back({middle, x, y, z, tag == "boost" ? 1 : 2});
        return;
    }
    Vec3 lo, hi;
    s >> lo.x >> lo.y >> lo.z >> hi.x >> hi.y >> hi.z;
    // round things: the box stays square to the world
    const Vec3 m = (lo + hi) * 0.5f, half = (hi - lo) * 0.5f;
    const Vec3 to = at + Vec3{m.x * c + m.z * n, m.y, m.z * c - m.x * n};
    const Box box{to - half, to + half};
    if (tag == "water") water.push_back(box);
    if (tag == "fish") fishing.push_back({box});  // fish_zone.gd's defaults
}

bool Level::blocked(Vec3 centre, Vec3 half) const {
    // triangle against box, by separating axes
    auto apart = [&](Vec3 axis, const Vec3 (&v)[3]) {
        const float a = dot(axis, v[0]), b = dot(axis, v[1]), d = dot(axis, v[2]);
        const float reach = std::abs(axis.x) * half.x + std::abs(axis.y) * half.y + std::abs(axis.z) * half.z;
        return std::min({a, b, d}) > reach || std::max({a, b, d}) < -reach;
    };
    auto cross3 = [](Vec3 a, Vec3 b) { return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    for (const Triangle& t : triangles_) {
        const Vec3 v[3]{t.a - centre, t.b - centre, t.c - centre};
        const Vec3 edges[3]{v[1] - v[0], v[2] - v[1], v[0] - v[2]}, axes[3]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        bool out = apart(cross3(edges[0], edges[1]), v);
        for (const Vec3& a : axes) {
            out = out || apart(a, v);
            for (const Vec3& e : edges) out = out || apart(cross3(a, e), v);
        }
        if (!out) return true;
    }
    return false;
}

bool Level::crosses(Vec3 from, Vec3 to, Vec3& normal) const {
    const Vec3 d = to - from;
    if (dot(d, d) < 1e-12f) return false;
    const int x0 = int(std::floor(from.x / kCell)), x1 = int(std::floor(to.x / kCell));
    const int z0 = int(std::floor(from.z / kCell)), z1 = int(std::floor(to.z / kCell));
    for (int x = std::min(x0, x1); x <= std::max(x0, x1); ++x)
        for (int z = std::min(z0, z1); z <= std::max(z0, z1); ++z) {
            const auto found = grid_.find(cell(x, z));
            if (found == grid_.end()) continue;
            for (const int i : found->second) {
                // moller-trumbore, both faces
                const Triangle& t = triangles_[std::size_t(i)];
                const Vec3 e1 = t.b - t.a, e2 = t.c - t.a, p = cross(d, e2);
                const float det = dot(e1, p);
                if (std::abs(det) < 1e-10f) continue;
                const Vec3 s = from - t.a;
                const float u = dot(s, p) / det;
                if (u < -1e-5f || u > 1.00001f) continue;
                const Vec3 q = cross(s, e1);
                const float v = dot(d, q) / det;
                if (v < -1e-5f || u + v > 1.00001f) continue;
                const float k = dot(e2, q) / det;
                if (k <= 0 || k > 1) continue;
                normal = cross(e1, e2);
                normal = normal * (1 / length(normal));
                if (dot(normal, d) > 0) normal = normal * -1;
                return true;
            }
        }
    return false;
}

void Level::move(Body& body, float dt) const {
    // short steps, so the thin capsule cannot pass through a wall
    const int steps = std::max(1, int(std::ceil(length(body.velocity) * dt / (kRadius * 0.5f))));
    const float h = dt / float(steps);
    for (int step = 0; step < steps; ++step) {
        Vec3& p = body.position;
        const Vec3 start = p;
        p = p + body.velocity * h;

        // walls, ceilings and slopes too steep to stand on
        const int cx = int(std::floor(p.x / kCell)), cz = int(std::floor(p.z / kCell));
        for (int x = cx - 1; x <= cx + 1; ++x)
            for (int z = cz - 1; z <= cz + 1; ++z) {
                // only cells the capsule reaches
                if (p.x + kRadius < float(x) * kCell || p.x - kRadius > float(x + 1) * kCell ||
                    p.z + kRadius < float(z) * kCell || p.z - kRadius > float(z + 1) * kCell)
                    continue;
                const auto found = grid_.find(cell(x, z));
                if (found == grid_.end()) continue;
                for (const int i : found->second) {
                    const Triangle& t = triangles_[std::size_t(i)];
                    // low steps and the floor underfoot are the ground ray's business
                    const bool floor = t.up >= kFloor;
                    if (!floor && body.on_floor && t.top < p.y - kFeet + 0.12f) continue;
                    // the capsule's axis: find its point nearest the triangle
                    const float half = kFeet - kRadius;
                    Vec3 axis = p, hit = closest(p, t.a, t.b, t.c);
                    for (int k = 0; k < 3; ++k) {
                        axis.y = std::clamp(hit.y, p.y - half, p.y + half);
                        hit = closest(axis, t.a, t.b, t.c);
                    }
                    // QoL: the search above creeps along a leaning wall and stops long before the
                    // feet
                    if (!floor)
                        for (const float end : {-half, half}) {
                            const Vec3 tip = p + Vec3{0, end, 0}, near = closest(tip, t.a, t.b, t.c);
                            if (length(tip - near) < length(axis - hit)) axis = tip, hit = near;
                        }
                    const Vec3 away = axis - hit;
                    const float distance = length(away);
                    if (distance >= kRadius || distance < 1e-6f) continue;
                    // a walkable surface met above the knee is the underside or the end of a ramp
                    if (floor && hit.y < p.y - kFeet + 0.35f) continue;
                    Vec3 push = away * ((kRadius - distance) / distance);
                    // QoL: feet that slipped behind a leaning wall come back out on the body's side
                    // of it
                    if (!floor) {
                        Vec3 n = cross(t.b - t.a, t.c - t.a);
                        n = n * (1 / std::max(length(n), 1e-9f));
                        if (dot(start - t.a, n) < 0) n = n * -1;
                        const float side = dot(away, n);
                        if (side < 0 && -side > 0.9f * distance) push = n * (kRadius + distance);
                    }
                    if (body.on_floor) push.y = 0;
                    p = p + push;
                    if (push.y < 0 && body.velocity.y > 0) body.velocity.y = 0;
                }
            }

        // the ground under the middle of the capsule
        const float feet = p.y - kFeet;
        float ground = 0;
        const bool rising = body.velocity.y > 0.01f;
        if (!rising && floor_below(p.x, p.z, feet + 0.3f, ground) && feet - ground <= (body.on_floor ? kSnap : 0.001f)) {
            p.y = ground + kFeet;
            body.velocity.y = 0;
            body.on_floor = true;
        } else if (floor_below(p.x, p.z, p.y - 0.3f, ground) && ground - feet > 0.3f) {
            // gone into a hillside (jumping up into it): back on top of it
            p.y = ground + kFeet;
            body.velocity.y = 0;
            body.on_floor = true;
        } else {
            body.on_floor = false;
        }

        // hanging on an edge or in a crease the ground ray misses
        if (!body.on_floor && body.velocity.y < -kHung && length(p - start) < 0.15f * -body.velocity.y * h)
            body.velocity.y = 0, body.on_floor = true;

        // QoL: whatever the pushes and snaps above came to
        const Vec3 knee{0, kFeet - 0.4f, 0};
        Vec3 normal;
        auto through = [&](Vec3 to) { return crosses(start - knee, to - knee, normal) || crosses(start, to, normal); };
        if (through(p)) {
            // along the surface instead, if that is clear
            Vec3 way = body.velocity - normal * std::min(0.0f, dot(body.velocity, normal));
            // a slope too steep to stand on gives no lift
            if (std::abs(normal.y) < kFloor) way.y = std::min(way.y, std::max(body.velocity.y, 0.0f));
            const Vec3 along = start + way * h;
            if (!through(along)) {
                p = along;
                body.velocity = way;
                body.on_floor = false;
            } else {
                p = start;
                // Wedged: smth to jump out of
                if (body.velocity.y < -kHung) body.velocity.y = 0, body.on_floor = true;
            }
        }
    }
}

void Level::enclose_camera() {
    Box room{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
    float top = 1e9f;  // of the lowest wall: some go far up out of sight
    for (const Triangle& t : triangles_) {
        // walls, not furniture: upright and taller than anything stood in a room
        if (t.up > 0.1f || t.top - std::min({t.a.y, t.b.y, t.c.y}) < 4) continue;
        add_camera_triangle(t.a, t.b, t.c);
        top = std::min(top, t.top);
        for (const Vec3& p : {t.a, t.b, t.c})
            room.lo = {std::min(room.lo.x, p.x), std::min(room.lo.y, p.y), std::min(room.lo.z, p.z)},
            room.hi = {std::max(room.hi.x, p.x), std::max(room.hi.y, p.y), std::max(room.hi.z, p.z)};
    }
    if (room.hi.y < room.lo.y) return;
    // a ceiling under the walls' tops, and a floor
    float floor = room.lo.y;
    for (const auto& [name, at] : spawns) floor_below(at.x, at.z, at.y, floor);
    for (const float y : {top - 0.3f, floor + 0.15f}) {
        const Vec3 a{room.lo.x, y, room.lo.z}, b{room.hi.x, y, room.lo.z}, c{room.hi.x, y, room.hi.z}, d{room.lo.x, y, room.hi.z};
        add_camera_triangle(a, b, c), add_camera_triangle(a, c, d);
    }
}

namespace {
// Moller-Trumbore: how far the ray goes before the triangle, at most `most`
float stopped(Vec3 from, Vec3 way, float most, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 e1 = b - a, e2 = c - a, p = cross(way, e2);
    const float det = dot(e1, p);
    if (std::abs(det) < 1e-8f) return most;
    const Vec3 t = from - a, q = cross(t, e1);
    const float u = dot(t, p) / det, v = dot(way, q) / det, d = dot(e2, q) / det;
    return u >= 0 && v >= 0 && u + v <= 1 && d >= 0 && d < most ? d : most;
}
}  // namespace

const Level::Cave* Level::under(Vec3 from) const {
    for (const Cave& cave : caves_) {
        if (!cave.where.contains(from)) continue;
        float roof = 4;  // nothing this close overhead: out in the open
        for (const Triangle& t : triangles_) roof = stopped(from, {0, 1, 0}, roof, t.a, t.b, t.c);
        if (roof < 4) return &cave;
    }
    return nullptr;
}

float Level::camera_lid(Vec3 from) const {
    const Cave* cave = under(from);
    return cave ? cave->lid : 1e9f;
}

float Level::camera_reach(Vec3 from, Vec3 direction, float length) const {
    // the few triangles on the camera's layer
    float nearest = length;
    for (const auto& [a, b, c] : camera_) nearest = stopped(from, direction, nearest, a, b, c);
    if (under(from))
        for (const Triangle& t : triangles_) nearest = stopped(from, direction, nearest, t.a, t.b, t.c);
    return nearest;
}

// where the upright line through (x, z) meets a triangle, false when it misses
static bool meets(Vec3 a, Vec3 b, Vec3 c, float x, float z, float& at) {
    const float d = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
    if (std::abs(d) < 1e-9f) return false;
    const float u = ((b.z - c.z) * (x - c.x) + (c.x - b.x) * (z - c.z)) / d;
    const float v = ((c.z - a.z) * (x - c.x) + (a.x - c.x) * (z - c.z)) / d, w = 1 - u - v;
    if (u < 0 || v < 0 || w < 0) return false;
    at = u * a.y + v * b.y + w * c.y;
    return true;
}

bool Level::water_surface(float x, float z, float from, float& y) const {
    bool found = false;
    water_columns_.any(x, z, [&](int i) {
        const auto& [a, b, c] = casting_[std::size_t(i)];
        float at = 0;
        if (meets(a, b, c, x, z, at) && at <= from && (!found || at > y)) y = at, found = true;
        return false;  // the highest, so all of them
    });
    return found;
}

bool Level::casts_into(float x, float z, float from, float& y) const {
    if (!water_surface(x, z, from, y)) return false;
    float ground = 0;
    if (!through_floor && floor_below(x, z, from, ground) && ground > y + 0.01f) return false;
    auto in_way = [&](Vec3 a, Vec3 b, Vec3 c) {
        float at = 0;
        return meets(a, b, c, x, z, at) && at > y + 0.01f && at <= from;
    };
    if (camera_columns_.any(x, z, [&](int i) {
            const auto& [a, b, c] = camera_[std::size_t(i)];
            return in_way(a, b, c);
        }))
        return false;
    // stone and paths that nothing collides with still are not water
    return !ground_columns_.any(x, z, [&](int i) {
        const Patch& g = grounds_[std::size_t(i)];
        return in_way(g.a, g.b, g.c);
    });
}

void Level::slope(Vec3 feet, float& dx, float& dz) const {
    constexpr float kOut = 0.25f;
    auto along = [&](float x, float z) {
        float here = 0, ahead = 0, behind = 0;
        if (!floor_below(feet.x, feet.z, feet.y + 0.3f, here)) return 0.0f;
        const bool a = floor_below(feet.x + x, feet.z + z, here + 0.3f, ahead) && std::abs(ahead - here) < 0.3f;
        const bool b = floor_below(feet.x - x, feet.z - z, here + 0.3f, behind) && std::abs(behind - here) < 0.3f;
        // at an edge only the side that has ground says anything
        if (a && b) return (ahead - behind) / (2 * kOut);
        return a ? (ahead - here) / kOut : b ? (here - behind) / kOut : 0.0f;
    };
    dx = along(kOut, 0);
    dz = along(0, kOut);
}

Level::Ground Level::ground_at(Vec3 feet) const {
    // the highest named surface close under the feet
    Ground found = Ground::Grass;
    float top = feet.y - 0.4f;
    for (const auto& [a, b, c, kind] : grounds_) {
        const float d = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
        if (std::abs(d) < 1e-9f) continue;
        const float u = ((b.z - c.z) * (feet.x - c.x) + (c.x - b.x) * (feet.z - c.z)) / d;
        const float v = ((c.z - a.z) * (feet.x - c.x) + (a.x - c.x) * (feet.z - c.z)) / d, w = 1 - u - v;
        if (u < 0 || v < 0 || w < 0) continue;
        const float at = u * a.y + v * b.y + w * c.y;
        if (at <= feet.y + 0.3f && at > top) top = at, found = kind;
    }
    return found;
}

const Box* Level::water_at(Vec3 p) const {
    for (const Box& box : water)
        if (box.contains(p)) return &box;
    return nullptr;
}

}  // namespace chicago
