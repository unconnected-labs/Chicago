// what a zone does, from the zone.txt the exporter writes: collision, water, exits
#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace chicago {

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};
float dot(Vec3 a, Vec3 b);
float length(Vec3 v);

struct Box {
    Vec3 lo, hi;
    bool contains(Vec3 p, float margin = 0) const;
};
struct Exit {
    Box box;
    std::string zone, spawn, text;
    int cash = -1;  // money needed to use it
};
struct Sign {
    Vec3 position;
    std::vector<std::string> lines;
};
struct FishArea {
    Box box;
    std::string type = "lake";
    float boost = 0, junk = 1, quality = 1;
    std::string alt = "-";  // another pool, now and then
    float alt_chance = 0;
    bool locked = false;    // no lure or luck changes the pool
};

// the player's capsule (player.tscn): the origin is this far above the feet
inline constexpr float kFeet = 0.994f, kRadius = 0.1f;
inline constexpr float kHung = 18;  // a fall speed that only builds up while held

struct Body {
    Vec3 position;
    Vec3 velocity;
    bool on_floor = false;
};

class Level {
public:
    Level() = default;
    explicit Level(const std::filesystem::path& zone_txt);
    void add_triangle(Vec3 a, Vec3 b, Vec3 c);

    // moves by velocity * dt, sliding along walls and standing on floors
    void move(Body& body, float dt) const;
    // the highest floor under (x, z) no higher than `from`
    bool floor_below(float x, float z, float from, float& height) const;
    // whether anything solid, facing any way, is straight above
    bool overhead(Vec3 at) const;
    const Box* water_at(Vec3 p) const;
    // how the floor under `feet` rises along x and z, per unit
    void slope(Vec3 feet, float& dx, float& dz) const;
    // what the ground looks like it is made of, for the sound of a step on it
    enum class Ground { Grass, Gravel, Wood, Stone, Sand, Count };
    Ground ground_at(Vec3 feet) const;
    void add_ground(Ground kind, Vec3 a, Vec3 b, Vec3 c);
    void add_water_triangle(Vec3 a, Vec3 b, Vec3 c);
    // the highest "valid_water" surface under (x, z) below `from`
    bool water_surface(float x, float z, float from, float& y) const;
    // whether a cast coming down from `from` meets watter before the ground or anything the camera
    // (and so the ray) stops at
    bool casts_into(float x, float z, float from, float& y) const;
    void add_camera_triangle(Vec3 a, Vec3 b, Vec3 c);
    // for a room: its tall walls stop the camera too, under a ceiling at thier tops
    void enclose_camera();
    // a cave in an open map: while the palyer is in `where` with rock overhead
    void add_cave(Box where, float lid) { caves_.push_back({where, lid}); }
    // how far along the unit `direction` the camera can go, at most `length`
    float camera_reach(Vec3 from, Vec3 direction, float length) const;
    // how high the camera may go from `from`: a cave's lid, or out of sight
    float camera_lid(Vec3 from) const;

    // placed props (zones/props.txt) stand in the level for as long as they do
    void clear_added();
    void add_shape(const std::string& line, Vec3 at, float yaw);

    // for riding a board, marked triangles are the map's own ground and walls
    void load_marks(const std::filesystem::path& file);
    // triangles and shapes of one `code` in a file of them, set down for good
    struct Rail { Vec3 a, b; };
    std::vector<Rail> rails;
    int rail_under(Vec3 feet) const;            // one close enough to catch, or -1
    int rail_after(int from, Vec3 end) const;   // one carrying on from that end, or -1
    bool plain_floor(Vec3 feet) const;       // nothing to grind here
    // a wall of the map's between them
    bool plain_wall(Vec3 from, Vec3 to, Vec3* out = nullptr) const;
    bool in_area(Vec3 at, int kind) const;   // 1 a boost, 2 a high jump
    // whether anything solid reaches into the box (player.tscn's prop_detect)
    bool blocked(Vec3 centre, Vec3 half) const;

    std::unordered_map<std::string, Vec3> spawns;
    struct Npc {
        std::string shop;
        Vec3 at;
        bool filmed = false, popup = false;
        Vec3 cam, look;          // the shop camera
        Vec3 base[4];            // where its creature stands: basis and origin
    };
    std::vector<Npc> npcs;
    // a shopkeeper's moving parts: where they stand, and the possum's neck
    struct Part {
        std::string id;
        Vec3 base[4], neck{}, neck_scale{1, 1, 1};
    };
    std::vector<Part> parts;
    std::vector<Sign> signs;
    std::vector<Box> water;
    std::vector<FishArea> fishing;
    std::vector<Box> bouncers;  // blue mushrooms
    struct Bush { Vec3 at; float scale; };
    std::vector<Bush> bushes;  // walked through, not into
    struct Popup { Vec3 at; float pixel; };  // the quest board's "!"
    std::vector<Popup> popups;
    struct Fall { Vec3 at, x, z; };  // waterfall_particle.tscn
    std::vector<Fall> falls;
    struct Canvas { int id; Vec3 at; float radius; };  // chalk_canvas.gd
    std::vector<Canvas> canvases;
    std::vector<Vec3> roars;  // where the water is heard
    std::vector<Vec3> fish_points, hidden_points, tank_points, swim_points, trash_points, shore_points;  // for what world.gd spawns
    std::vector<Exit> exits;
    // death_transport_zone: where a fall or a drowning here ends up instead
    struct Transport { std::string zone, spawn, text; } transport;
    bool through_floor = false;  // casts pass the ground to the water below
    float wade = 0;              // water drawn deeper than this over the feet drowns

private:
    // which triangles lie over each square of the map, so asking whats under a point dont walk them all
    struct Columns {
        std::unordered_map<long long, std::vector<int>> cells;
        std::vector<int> wide;  // a sea or such, over too many squares to list in each
        void add(int index, Vec3 a, Vec3 b, Vec3 c);
        void trim(std::size_t count);  // forgets those from `count` on
        // calls `test` with each that may lie over (x, z), till one answers true
        template <class F> bool any(float x, float z, F&& test) const;
    };
    Columns water_columns_, camera_columns_, ground_columns_;
    struct Mark { Vec3 a, b, c; };
    struct Area { Vec3 at, x, y, z; int kind; };  // a box, by its half axes
    void add_mark(Vec3 a, Vec3 b, Vec3 c);
    std::vector<Mark> marks_;
    std::unordered_map<std::int64_t, std::vector<int>> mark_grid_;
    std::vector<Area> areas_;
    std::size_t fixed_marks_ = 0;
    bool charted_ = false;  // the map's own ground is marked

public:

private:
    struct Triangle {
        Vec3 a, b, c;
        float up;  // |normal.y|
        float top;
    };
    // whether the way from `from` to `to` goes through a surface
    bool crosses(Vec3 from, Vec3 to, Vec3& normal) const;
    static long long cell(int x, int z) { return (static_cast<long long>(x) << 32) ^ static_cast<unsigned>(z); }
    struct Patch { Vec3 a, b, c; Ground kind; };
    std::vector<Patch> grounds_;
    std::size_t fixed_[4] = {};  // triangles, casting, water and fishing of the map itself
    std::vector<Triangle> triangles_;
    struct Cave { Box where; float lid; };
    std::vector<Cave> caves_;
    const Cave* under(Vec3 from) const;  // the cave `from` is in, roofed
    std::vector<std::array<Vec3, 3>> camera_, casting_;
    std::unordered_map<long long, std::vector<int>> grid_;
};

}  // namespace chicago
