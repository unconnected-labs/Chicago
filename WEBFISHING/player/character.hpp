// the player character as player.gd assembles it: the skeleton
#pragma once
#include <atomic>
#include <random>
#include <array>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "physics/level.hpp"
#include "render/renderer.hpp"
#include "core/variant.hpp"
#include "render/world.hpp"
#include "save/boards.hpp"

namespace chicago {

// a Godot Transform: three axes and an origin
struct Xform {
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, o{};
    Vec3 turn(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
    Vec3 operator()(Vec3 v) const { return turn(v) + o; }
    Xform operator*(const Xform& b) const { return {turn(b.x), turn(b.y), turn(b.z), (*this)(b.o)}; }
    static Xform yaw(float angle, Vec3 at = {});
};

// what a character is wearing, from a save's "cosmetics_equipped"
struct Appearance {
    std::string species = "species_cat", pattern = "pattern_none", primary = "pcolor_white",
                secondary = "scolor_tan", hat, undershirt, overshirt, legs, tail = "tail_cat",
                bobber = "bobber_default", eye = "eye_halfclosed", nose = "nose_cat", mouth = "mouth_default",
                title = "title_rank_1";
    std::vector<std::string> accessory;
    bool hood = false;  // a hoodie's hood pulled up
    static Appearance from(const Variant& equipped);
};

// what _process_animation feeds the AnimationTree
struct AnimInput {
    int moving = 0;  // 0 still, 1 walking, 2 sprinting, 3 sneaking
    bool diving = false, slow = false, holding_rod = false, sitting = false, wagging = false;
    std::string emote;  // "" or an animation played over the rest
    std::string face;   // "" or the emotion on it (player_face.gd _emote)
    bool full = true;   // false: arms, head and torso only
    bool busy = false;  // in a menu or typing: thinking
    bool blush = false;  // drunk past the first step
    float lean = 0;      // degrees the torso gives under a big catch (back_bend)
    float slope_x = 0, slope_z = 0;  // the ground underfoot, to lean with
    int talk = 0;       // 1 and 2: mouth shapes while speaking
    float size = 1;     // the shrinking and growing brews
    float arm = 0;      // the held item's arm_value: how the arms carry it
    bool hurry = false;  // reeling in with sprint held
    Vec3 neck{}, hips{};  // a controllers gyro: radians up, left and tipped left
    float look = 0;      // radians up (first person): torso and head bend to it
    bool skating = false;
    // the rider's stance, each 0 to 1 but for the turn of the shoulders
    float crouch = 0, spread = 0, twist = 0;
    float kick = -1;  // the back foot's push, as SkatePose::push // stood side on, on a board
};

struct BonePose {
    Vec3 position;
    float rotation[4]{0, 0, 0, 1};
    Vec3 scale{1, 1, 1};
};

// the blend amounts and clocks of one character
struct Animator {
    float movement = 0, run = 0, dive = 0, emote_full = 0, emote_half = 0, arms = 1, land = 0;
    float idle_time = 0, sneak_time = 0, walk_time = 0, run_time = 0, emote_time = 0, clock = 0;
    float bend = 0, sit = 0;
    float thinking = 0;
    float lean_x = 0, lean_z = 0;  // eased towards the slope
    float talk = 0, talk_goal = 0;  // the head's nod to its own words
    // the tail's own rotation (x, y, z in the world), which trails the body's
    mutable float tail[3]{}, tail_clock = -1;
    std::string emote;
    // each face keeps its own time: its own seed, and a first blink to match
    static unsigned fresh_seed() {
        static std::atomic<unsigned> count{unsigned(std::random_device{}())};
        return (count.fetch_add(1) + 1) * 2654435761u;
    }
    unsigned seed = fresh_seed();
    int blink = 0, next_blink = 30 + int((seed >> 9) % 480);
    void step(const AnimInput& input);
};

// where the rod and line are this frame
struct Tackle {
    bool rod = false;
    float bend = 0;  // -1 to 1
    bool bobber = false;
    Vec3 bobber_at{};
    float line_drop = -1.5f;
    std::string held;  // the item whose model is in the hand
    int ripple = -1;   // 0 to 4 rings round a waiting bobber, 5 its wake
    // the ghost rod's motes stay where they were born, so the drawing keeps them
    struct Mote { long cycle = -1; Vec3 from{}, drift{}; };
    mutable std::array<Mote, 12> motes{};
};

// geometry for Renderer::set_actors, rebuilt every frame
struct FrameMesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Renderer::ActorDraw> draws;
    std::vector<Material> materials;
    void clear() { vertices.clear(), indices.clear(), draws.clear(), materials.clear(); }
    void append(const FrameMesh& o) {
        const auto base = std::uint32_t(vertices.size()), first = std::uint32_t(indices.size()),
                   material = std::uint32_t(materials.size());
        vertices.insert(vertices.end(), o.vertices.begin(), o.vertices.end());
        materials.insert(materials.end(), o.materials.begin(), o.materials.end());
        for (const std::uint32_t i : o.indices) indices.push_back(base + i);
        for (Renderer::ActorDraw d : o.draws) d.first_index += first, d.material += material, draws.push_back(d);
    }
};

inline int board_of(std::string_view id) {
    for (int i = 0; i < 5; ++i)
        if (id == kBoardIds[i]) return i;
    return -1;
}
// what a board is doing: the animations of Skateboard.tscn, as mod_skate.py orders them
enum class SkateMove { Roll, Manual, GrindSide, WallLeft, WallRight, Kickflip, Laser, Spin, Heelflip, BigAir, Mount, StepOn };  // the last three are our own
inline constexpr float kMountTime = 0.45f;  // seconds to get onto the board
struct SkatePose {
    SkateMove move = SkateMove::Roll;
    float since = 0;     // seconds into it
    float air = -1;      // seconds off the ground, -1 on it
    float teeter = 0;    // a manual's balance, -1 to 1
    float lean = 0;      // radians into a turn
    float push = -1;     // unused: nothing kicks along now
    float squash = 0;    // knees giving to a landing, dying away
    // how the rider holds themself now, eased towards what the above asks (skate_ease)
    float crouch = 0.1f, spread = 0.2f, twist = 1, facing = -1.5707963f;
    float roll = 0, pitch = 0;          // over on a wall, back in a manual
    float lift = 0.12f, side = 0, back = 0;  // where the body stands over the board
};
// one tick of that easing
void skate_ease(SkatePose& pose);

class Characters {
public:
    // reads .chicago_export/character (tools/godot_export_character.gd)
    explicit Characters(const std::filesystem::path& dir);
    // adds the character textures to a world about to be loaded
    void add_textures(WorldData& world);
    // the item pics a hand may hold (absolute paths), before add_textures
    void set_icons(const std::vector<std::string>& files);
    // player.tscn's Sprite3D under the item.r bone
    void draw_held(FrameMesh& out, const Animator& anim, const AnimInput& input, Vec3 at, float yaw,
                   const std::string& icon, int pixels, float scale, float flop, float lift, float offset, float turn,
                   float bend, Color tint) const;
    // the backpack's little stage (item_display): the podium with its top at `top`
    void draw_podium(FrameMesh& out, float top) const;
    // the same pic turned to face the camera
    void draw_icon(FrameMesh& out, const std::string& icon, Vec3 at, float half_w, float half_h, Color tint) const;
    void draw_card(FrameMesh& out, const std::string& icon, int pixels, Vec3 at, float yaw, float scale,
                   Color tint) const;
    // a rider and the board under them, rolling towards `yaw`
    void stance_bone(Xform& bone, const std::string& name, const AnimInput& in, float clock) const;
    void draw_skater(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input, Vec3 at,
                     float yaw, int board, const SkatePose& pose,
                     bool rider_shown = true) const;
    // one of the converted skate park's models (assets/mods/skate.bin)
    void draw_model(FrameMesh& out, const std::string& name, const Xform& place, int frame = 0) const;
    // a flat pic of the park's facing the eye: a bubble, a heart, the gauge
    void draw_card(FrameMesh& out, const std::string& name, Vec3 at, float wide, float tall) const;
    // a flat ring about `at`, for a trick landed well or badly
    void draw_ring(FrameMesh& out, Vec3 at, float radius, float turned, Color color) const;
    // where the flashlight sits in the hand: held level and ahead, but the arm is posed
    // where whatever is held sits: what its own bits are placed by
    Xform held_grip(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const;
    Xform torch_grip(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const;
    // Chicago's flashlight clipped to a shoulder
    Vec3 draw_worn(FrameMesh& out, const std::string& id, const Animator& anim, const AnimInput& input, Vec3 at,
                   float yaw) const;
    // how the body has moved from standing at yaw 0
    Xform carriage(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const;
    // its beam: flat see-through cones, their own light
    void draw_beam(FrameMesh& out, Vec3 from, Vec3 way, float strength) const;
    // bobber_prev_mesh: the ring on the ground while a cast charges
    void draw_preview(FrameMesh& out, Vec3 at, int frame) const;
    // where the held item sits (the item.r bone), and the top of the head
    Vec3 hand(const Animator& anim, const AnimInput& input, Vec3 at, float yaw) const;
    float seconds(const std::string& animation) const;
    // the colour thier name takes in chat (primary_color, a touch dimmed)
    Color chat_color(const Appearance& look) const;
    // whether an item is shown in the hand as a model (item.show_scene)
    bool has_model(const std::string& id) const { return held_.count(id) != 0; }
    // Entities/Shadow: the soft disc on the floor under somebody
    void draw_ripple(FrameMesh& out, Vec3 at, int frame, float half, float yaw = 1.5707963f) const;
    void draw_disc(FrameMesh& out, Vec3 floor, float size, Color color) const;
    void draw_shadow(FrameMesh& out, Vec3 floor, float size, float slope_x = 0, float slope_z = 0) const;
    // one sphere of a dust or splash particle system
    void draw_puff(FrameMesh& out, Vec3 at, float radius, bool lit, bool teal = false, float floor = -1e9f) const;
    // a placed prop (world.gd's prop_code)
    void set_time(float seconds) { wave_time_ = seconds; }
    // the camera's axes and a clock, for the particle pics
    void set_view(Vec3 right, Vec3 up, float seconds) { view_right_ = right, view_up_ = up, clock_ = seconds; }
    // one particle of Textures/Particles, facing the camera: 0 to 2 sparkles
    void draw_sprite(FrameMesh& out, Vec3 at, float size, int picture, Color tint = {1, 1, 1, 1},
                     float tall = 0) const;
    void draw_prop(FrameMesh& out, const std::string& code, const Xform& place) const;
    void draw_ghost(FrameMesh& out, const std::string& code, const Xform& place) const;  // the spectral hand
    void draw_prop(FrameMesh& out, const std::string& code, Vec3 at, float yaw, float scale = 1) const;
    // upright unlit strips facing the camera: rain
    void draw_streaks(FrameMesh& out, const std::vector<Vec3>& at, Vec3 right, float width, float height,
                      Color color) const;

    // appends one character standing at `at` (its origin) facing `yaw`
    void draw(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input, Vec3 at,
              float yaw, const Tackle& tackle, const Xform& body = {}) const;
    // only what is in the hand, with its line and bobber: what first person sees of themself
    void draw_held(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input, Vec3 at,
                   float yaw, const Tackle& tackle) const;
    // the same colour its title has in the original's name tag
    std::string title(const Appearance& look) const;

    // for tests: bone transforms in skeleton space
    std::vector<Xform> pose(const Animator& anim, const AnimInput& input) const;
    std::size_t bone_count() const { return bones_.size(); }

private:
    void draw_held(FrameMesh& out, const Appearance& look, const Animator& anim, const AnimInput& input, Vec3 at,
                   float yaw, const Tackle& tackle, const std::vector<Xform>& bones, const Xform& skeleton) const;
    struct PackMaterial { float color[4]; int tex; bool cull, unshaded, flag, water = false, glow = false; };
    Material water_{};  // the zone's sea, lent to wells and toilets
    bool has_water_ = false;
    struct Bone { std::string name; int parent; Xform rest; };
    struct Key { float time; BonePose pose; };
    struct Animation { float length; bool loop; std::vector<std::pair<int, std::vector<Key>>> tracks; };
    struct Skin { std::array<std::uint32_t, 4> bone; std::array<float, 4> weight; };
    struct Surface {
        int material;  // -1: coloured by the fur shader
        std::vector<Vertex> vertices;
        std::vector<Skin> skin;
        std::vector<std::uint32_t> indices;
    };
    struct Mesh {
        int bone;  // -1: in skeleton space, -2: placed by the caller
        Xform offset;
        std::vector<std::pair<int, Xform>> binds;
        std::vector<Surface> surfaces;
    };
    struct Item {
        std::string category, title;
        float color[3];
        int meshes[2], pattern[3], icon, alt, blink;
        bool mirror;
    };
    struct FacePart { Xform xf; bool flip; float offset_x, offset_y, pixel; int frames, frame; };

    void add_extras();  // extras.cpp
    void add_packs(const std::filesystem::path& game);  // packs.cpp
    void add_wardrobe(const std::filesystem::path& game);       // packs.cpp
    std::map<std::string, std::array<int, 2>> hoods_;           // by the sweatshirt's colour: cat's, dog's
    std::set<std::string> rabbits_;               // species ids with a rabbit's head
    std::map<std::string, int> rabbit_fits_;      // an accessory's mesh on one
    std::map<std::string, int> rabbit_fur_;       // and a pattern's head pic
    struct Model { std::vector<int> frames; std::vector<bool> blend; };  // a mesh a frame
    std::map<std::string, Model> skate_models_;
    std::map<std::string, int> skate_cards_;  // textures
    void add_skate(const std::filesystem::path& game);
    static Xform stance(const Animator& anim, const AnimInput& input, Vec3 at, float yaw);
    const Item* item(const std::string& id) const;
    std::vector<BonePose> sample(const std::string& animation, float time) const;
    void add_mesh(FrameMesh& out, int mesh, const std::vector<Xform>& bones, const Xform& place,
                  const Material& fur) const;
    float wave_time_ = 0;  // for the flags
    void add_surface(FrameMesh& out, const Surface& s, const Material& material, bool cull) const;
    Material material(const PackMaterial& m) const;

    std::vector<std::array<std::uint32_t, 3>> textures_;  // flags, width, heigth
    std::vector<std::filesystem::path> texture_files_;
    std::vector<PackMaterial> materials_;
    std::vector<Bone> bones_;
    Xform to_player_, tail_holder_, tail_rot_;
    std::map<std::string, Animation> animations_;
    std::vector<Mesh> meshes_;
    std::map<std::string, Item> items_;
    std::array<std::array<FacePart, 6>, 2> faces_{};  // the last is the blush
    int blush_ = -1;
    int talk_mouths_[2]{-1, -1};
    int body_ = 0, line_ = 0, rod_[3]{}, hand_ = 0, head_ = 0, pelvis_ = 0;
    Vec3 tips_[3];
    int texture_base_ = 0, preview_ = 0, shadow_ = 0, ripples_ = 0, particles_ = 0;
    Vec3 view_right_{1, 0, 0}, view_up_{0, 1, 0};
    float clock_ = 0;
    std::map<std::string, int> icons_;  // file to index in textures_
    std::map<std::string, std::pair<int, int>> feelings_;
    struct Held {
        bool rod = false;
        std::vector<int> meshes;  // a rod: its three bends
        Vec3 tips[3]{};
    };
    std::map<std::string, Held> held_;
    std::map<std::string, std::vector<int>> props_;  // by prop_code: meshes // emotion: eye and mouth textures
};

}  // namespace chicago
