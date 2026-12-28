// in the world: the player and the others, the camera, fishing, the shop
#pragma once
#include <deque>
#include <SDL3/SDL_events.h>

#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "audio/voice.hpp"
#include "hud/touch.hpp"
#include "items/labeler.hpp"
#include "items/guitar.hpp"
#include "items/scratch.hpp"
#include "hud/speech.hpp"
#include "app/transition.hpp"
#include "audio/audio.hpp"
#include "hud/backpack.hpp"
#include "player/character.hpp"
#include "items/letters.hpp"
#include "hud/game_ui.hpp"
#include "fishing/fishing.hpp"
#include "fishing/odds.hpp"
#include "physics/level.hpp"
#include "net/sim.hpp"
#include "net/spots.hpp"
#include "net/net.hpp"
#include "menus/options.hpp"
#include "render/renderer.hpp"
#include "save/saves.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"
#include "render/world.hpp"

namespace chicago {

class Mods;

class Game {
public:
    void emote(int cell);  // a square of the emote wheel
    void perform(const std::string& id, const char* face);
    // puts an owned prop down in front of the player, or takes it away again
    void place_prop(std::int64_t ref);
    void stand_props();
    std::multimap<std::string, std::string> prop_shapes_;
    std::string standing_;  // the props the level was last given
    std::size_t props_placed() const { return props_.size(); }
    Game(Renderer& renderer, Audio& audio, const std::string& game_dir, const std::string& shader_dir,
         const Options& options, Saves& saves, Session& session);
    ~Game();  // where mods is whole

    // mods found beside the program
    void load_mods(const std::vector<std::filesystem::path>& packs);
    // loads the world around the current save: the tutorial the first time
    void enter(const std::string& name, VkExtent2D world_size);
    void leave();  // saves and unloads
    bool active() const { return active_; }
    // what the original told steam you were up to (#menu, #default, #rain)
    const char* status() const { return !active_ ? "sitting at the main menu" : in_rain() ? "sloshing about in the rain" : "fishing at pawprint point"; }

    void set_hour(float ticks) { fixed_hour_ = ticks; }  // 0 to 24000, -1 the clock
    void hold(std::int64_t ref) { held_ref_ = ref; }
    void resize(float scale, float pixels_w, float pixels_h, bool alt_font, VkExtent2D world_size);
    void event(const SDL_Event& event);
    // a finger on the glass, False: it is for the HUD or a menu, as a mouse
    bool touch(const SDL_Event& event);
    void use_touch();  // a phone: the controls are there before the first touch
    void net(const NetEvent& event);
    // `blocked`: another window has the input
    void update(float dt, float mouse_x, float mouse_y, bool blocked);
    void draw(std::vector<Quad>& out);

    bool wants_mouse_capture() const;
    // for a controller (game/pad.cpp)
    bool pad_walking() const;  // sticks walk and look. else one is a mouse
    bool pad_wheel() const { return active_ && wheel_; }
    void pad_move(float x, float y, bool run = false) { pad_x_ = x, pad_y_ = y, pad_run_ = run; }
    void pad_look(float yaw, float pitch);
    // a gyro moves the head or the hips, not the camera. radians up, left and tipped left
    void pad_gyro(Vec3 by);
    void gyro_swap();  // neck to hips and back
    void phone_gyro(bool there) { phone_gyro_ = there; }  // a button to swap with
    void pad_pose_rest() { neck_ = hips_ = {}; }
    void pad_hotbar(int way);  // the next filled slot, either way
    void pad_purr(bool on) { pad_purr_ = on; }
    bool wants_text() const {
        return active_ && (typing_ || labeler_->is_open() ||
                           (backpack_->is_open() && backpack_->tab() == Backpack::Letters && letters_->writing()));
    }
    bool take_settings_request() { return std::exchange(settings_, false); }
    bool take_quit_request() { return std::exchange(quit_, false); }
    bool take_close_request() { return std::exchange(close_, false); }  // quit to desktop
    bool take_saved() { return std::exchange(saved_, false); }  // the player saved: show the icon
    PauseMenu& pause_menu() { return *pause_; }
    bool paused() const { return paused_; }
    bool shopping() const { return shop_->is_open(); }
    bool choosing_bait() const { return bait_->is_open(); }
    Backpack& backpack() { return *backpack_; }
    const Letters& letters() const { return *letters_; }
    std::int64_t held() const { return held_ref_; }
    bool showing_catch() const { return state_ == State::Show; }

    // for tests
    const std::string& zone() const { return zone_; }
    const Level& level() const { return level_; }
    const Body& body() const { return body_; }
    const Reel* reel() const { return reel_ ? &*reel_ : nullptr; }
    bool idle() const { return state_ == State::Walking; }
    // up in the paws: once the lift is done, untill the swing that puts it away is
    bool holding_catch() const { return (state_ == State::Show && timer_ >= 30) || state_ == State::Stow; }
    void place(Vec3 position, float yaw) { body_ = {position, {}, false}; safe_ = position; yaw_ = yaw; }

    // for captures and tests: go straight to a zone
    void warp(const std::string& zone, const std::string& spawn);
    // what world.gd spawns now and then
    using SpotKind = chicago::SpotKind;
    void summon(SpotKind kind, Vec3 at) { spawn(kind, at, 0); }
    void look(float yaw, float pitch, float zoom);

private:
    enum class State { Walking, Charging, Cast, Waiting, Retract, Bite, Reeling, Caught, Obtain, Show, Stow };
    float heard(float unit_db, float max_db) const;
    float pan(Vec3 at) const;  // which side of the camera a sound there is on
    enum Sound { sfxStep, sfxStepRun, sfxEquip, sfxSplash, sfxSplashSmall, sfxLand, sfxJump, sfxDiveWoosh, sfxDiveScrape, sfxReelSlow,
                 sfxReelFast, sfxWoosh, sfxStrum, sfxMenuA, sfxMenuB, sfxRustle, sfxBackpackOpen, sfxBackpackClose, sfxZip, sfxWear, sfxPunch, sfxTambourine, sfxPhone, sfxMeteor, sfxMeteorFly, sfxRain, sfxBell, sfxBounce, sfxDrink, sfxDrinkNoCap, sfxMiniReel, sfxClick, sfxBreak, sfxWin, sfxFail, sfxFailB, sfxDrown, sfxMeow, sfxHiss, sfxPurr, sfxWoof, sfxGrowl, sfxWhine, sfxKiss, sfxSwish, sfxTorch, sfxMenuUp, sfxBucket1, sfxBucket2, sfxBucket3, sfxBlip,
                 sfxLabelOpen, sfxLabelEnd, sfxBeepA, sfxBeepB, sfxScratch, sfxLottoWin, sfxJingleWin, sfxJingleLose, sfxRip,
                 sfxBoxOpen, sfxBoxClose, sfxRequest, sfxNotify, sfxCount };
    struct View { Vec3 eye; float yaw = 0, pitch = 0; };
    float cast_reach_ = 0, thrown_ = 0;  // thrown_: how far this cast went out
    // player.gd _bobber_cast: 0.4 s, then 0.4 s for each unit of the throw
    bool airborne() const { return float(flight_) * (1.0f / 60) < 0.4f + thrown_ * 0.4f; }
    // held_item.gd: a live fish in the hand kicks every so often
    struct Flop { float vel = 0, x = 0, aim = 0, turn = 0; int wait = 0; };
    // a creature or other flat thing held up
    struct Carried { std::string id; float size = 0; int quality = 0; };
    struct Remote {
        std::string name, zone;
        Appearance look;
        Animator anim;
        AnimInput input;
        Tackle tackle;
        int punches = 0, uttered = 0;
        int dust = -1, thud = -1;  // clouds they have kicked up, -1 till we hear
        double voice_speed = 5;
        Vec3 position, target, bobber_target;
        float yaw = 0, target_yaw = 0;
        bool placed = false, torch = false, lantern = false, lamp_down = false;
        bool spared = false;  // they are not to be punched or refuelled
        int plucked = -1;     // guitar notes heard so far
        Vec3 velocity{};
        int beeps = -1;
        int ranks = -1;  // thier rank ups seen so far
        Vec3 lamp_at{};  // a lantern they have set down
        float lamp_level = 0, lamp_power = 0, carried_power = 1, torch_power = 1;  // oil left, how bright
        float size = 1, pitch = 0;  // pitch: where their eyes look, first person
        Vec3 neck{}, hips{};        // as their gyro has them
        int board = -1, count = 0;  // the board under them, and its moves seen
        SkatePose pose;
        Carried carried = {};
        Flop flop = {};
        int notes = 0;
    };
    struct Note { std::string text; float life; bool bad = false; };

    void load(const std::string& zone);
    std::string prompt() const;
    void hold_slot(int slot);
    void take(std::int64_t ref);
    int wheel_cell() const;
    std::string item_id(std::int64_t ref) const;
    bool in_menu() const { return shop_->is_open() || bait_->is_open() || backpack_->is_open(); }
    void open_backpack(Backpack::Tab tab);
    void close_backpack();
    void apply(const Backpack::Result& result);
    void step();
    void move();
    void fish();
    void interact();
    void cast();
    void end_fishing();
    float reel_speed() const;  // of this rod, lure and brew
    void notify(const std::string& text);
    void respawn();
    // server authority: the move is made here at once and sent to the host
    Moved predict(MoveInput in);
    void correct(const Variant& ack);
    bool predicting() const;
    void moved_to(const std::string& spawn, const Vec3* at = nullptr);
    void send_keys();
    void respawned();
    std::deque<std::pair<MoveInput, Mover>> history_;  // not yet answered
    std::vector<MoveInput> unsent_;
    std::uint32_t input_seq_ = 0;
    void place_camera();
    View arm_view() const;
    void film();
    void sound(Sound which, float volume_db, float fixed_pitch = 0);
    void footsteps();
    void fly_bobber();
    // the light at a place, to tint what is drawn over the world rather than in it
    Color lit(Vec3 at) const;
    void fish_pictures();
    // held_item.gd: a live fish in the hand kicks every so often
    Flop flop_;
    int strums_ = 0;  // music notes let off, so the others let theirs off too
    Carried carried_picture() const;
    void flop(Flop& flop, const Carried& c);
    // the flat item in a hand, added to the frame's meshes
    void held_picture(const Carried& c, const Flop& flop, const Animator& anim, const AnimInput& input, Vec3 at,
                      float yaw);
    void build_actors();
    // plays an animation over the rest (player.gd _enter_animation)
    void play(const std::string& animation, bool full = true, int frames = 0);
    bool held(const char* action) const;
    bool is(const char* action, int code) const;
    const Exit* exit_here() const;
    const Level::Npc* npc_here() const;
    Appearance appearance() const;
    bool project(Vec3 p, float& x, float& y) const;
    void text(std::vector<Quad>& out, const std::string& s, float x, float y, Color color, bool centred = false) const;

    Renderer& renderer_;
    Audio& audio_;
    std::string game_, shaders_;
    const Options& options_;
    Saves& saves_;
    Session& session_;
    std::unique_ptr<Font> font_;
    bool alt_font_ = false;
    std::unique_ptr<Characters> characters_;
    FrameMesh frame_;
    // item_showcase.gd: how far the item has turned, and the camera easing in
    void step_showcase();
    void draw_showcase();
    float show_turn_ = 0, show_time_ = 0;
    Vec3 show_cam_{3.4f, 3.1f, 3.4f};
    Animator anim_, preview_anim_;
    AnimInput input_;
    Tackle tackle_;
    int emote_frames_ = 0;
    int sounds_[sfxCount]{};
    std::array<int, 3> rabbit_voice_{};
    // riding a board (items/game_skate.cpp)
    struct Skate {
        int board = -1;  // which, while ridden
        SkatePose pose;
        int airframes = 0, stick = -1, stopped = 0, shown = 0, mult = 1, last_mult = 1, count = 0;
        std::int64_t score = 0, last = 0;
        bool jumped = false, grinding = false, kicked = false, crept = false, thrown = false;
        bool combo = false, trick_pending = false, ring_good = false;
        float boost = 0, ring_hit = -1, ring_land = -1;  // seconds into each ring
        float turn = 0, squash = 0;  // the turning rate
        // a manual: held with sprint, balanced with left and right
        bool manual = false, let_go = true, walled = false;
        float sway = 0;  // how fast the needle moves
        int tricks = 0;
        // off a mushroom: the next landing has to be into a manual
        bool popped = false;
        int grace = 0;  // ticks left to get into it
    } skate_;
    struct Spark { Vec3 at, speed; float pull, age, life, size; Color tint; };
    std::vector<Spark> sparks_;
    enum SkateSound { kSkateRoll, kSkateHop, kSkateHop2, kSkateLand, kSkateLand2, kSkateFall, kSkateGrind, kSkateFire,
                      kSkateCombo, kSkateStick, kSkateFlub, kSkateBoost, kSkateSuper, kSkateSounds };
    std::array<int, kSkateSounds> skate_sounds_{};
    void load_skate();
    void skate_sound(SkateSound which, float volume_db, float pitch = 1, float pan = 0);
    void toggle_skate(int board);
    void stop_skate(bool fall);
    bool skate_way(const char* action, float right, float down) const;  // key or stick
    void skate_input(MoveInput& asked, bool can);
    void skate_move(SkateMove move);
    void skate_end_combo();
    void skate_after(const MoveInput& asked, const Moved& moved);
    void skate_effects();
    void skate_noises();
    void skate_heard(Remote& r, int board, int move, int flags);
    void draw_sparks(FrameMesh& out) const;
    void draw_skate(std::vector<Quad>& out);
    // voice chat, and clearing out what players no longer here left behind
    VoiceChat talk_;
    bool voice_muted_ = false, mic_held_ = false;  // held: the mouse is on the mic button, push to talk
    bool ptt_held_ = false;                         // push to talk is held, however
    // whether the mic icon shows as on
    // no chat box over the fishing minigame
    bool can_chat() const { return state_ != State::Bite && state_ != State::Reeling; }
    bool mic_live() const {
        return !talk_.no_mic() && (options_.choice[kVoiceMode] == 1 ? !voice_muted_ : ptt_held_);
    }
    std::map<std::uint64_t, int> unmet_;          // ticks an entry has waited for its player
    std::set<std::uint64_t> met_;                 // players seen in this lobby
    int sweep_wait_ = 0;
    bool voice_on() const;
    void step_voice();
    void voice_heard(std::uint64_t who, const std::string& packet);
    void toggle_voice_mute();
    // the microphone beside the hotbar: whether it shows, and where
    bool mic_there() const;  // there is a mic button to show, phone or not
    bool mic_shown() const;  // and its the mouse one
    Rect mic_button() const;
    void sweep_players();
    void forget_player(std::uint64_t who);
    void forget_lobby();
    // the trash cans (game_trash.cpp): interact with smth in hand
    std::int64_t trash_ref_ = 0;  // asked about, while the question is up
    bool bin_here() const;
    void use_bin();
    void answer_bin(bool yes);
    Rect bin_button(bool yes) const;
    bool bin_event(const SDL_Event& event);
    void draw_bin(std::vector<Quad>& out);
    void give_free_looks();  // Chicago's colours and coats, everyone's from the start
    int slide_sound_ = -1;
    // props that make themselves heard (prop_campfire, prop_whoopie)
    int void_sound_ = -1, campfire_sound_ = -1, fart_sound_ = -1;
    std::set<std::pair<std::int64_t, std::uint64_t>> sat_on_;  // cushion and who is on it
    void step_prop_noise();
    void draw_campfire(Vec3 at, float yaw);
    std::array<int, 26> voice_{};
    std::map<std::string, TextureId> icons_;
    // the bobber's flight (_bobber_cast, _bobber_retract)
    int flight_ = 0;
    Vec3 from_{};
    bool splashed_ = false;
    // the camera while a catch is held up (catch_cam_position)
    View cine_{};
    float cine_return_ = 1;
    std::vector<std::pair<std::string, Color>> story_;
    int story_length_ = 0, story_shown_ = 0, story_dead_ = 0;
    float story_alpha_ = 0;
    bool won_ = false;
    float old_yaw_ = 0;
    float push_ = 0, reach_ = 0;
    int recent_reel_ = 0;

    bool active_ = false;
    std::string zone_, name_;
    std::map<std::string, Level> levels_;  // as first read, without any props
    Level level_;
    TextureId world_ = 0;
    VkExtent2D world_size_{};
    std::mt19937 random_{std::random_device{}()};

    // what movement carries (sim.hpp), under the names the rest of the game uses
    Mover mover_;
    void note_rollback(Vec3 from);
    Body& body_ = mover_.body;
    Vec3 &walk_ = mover_.walk, &dive_ = mover_.dive, &safe_ = mover_.safe;
    float yaw_ = 0, camera_yaw_ = 0, camera_pitch_ = 0, zoom_ = 5, arm_ = 5, fov_ = 50;
    float third_zoom_ = 5;  // what F5 goes back to
    bool first_person() const { return zoom_ <= 0.5f && !freecam_; }
    // fishing in first person: stood still, the eyes only go up and down
    bool eyes_on_line() const { return first_person() && state_ >= State::Charging && state_ <= State::Reeling; }
    // own body is left out only while the eyes are inside it
    bool self_hidden() const { return first_person() && cine_return_ >= 1; }
    bool &diving_ = mover_.diving;
    bool jump_ = false;
    Vec3 eye_{}, right_{1, 0, 0}, up_{0, 1, 0}, back_{0, 0, 1};

    std::set<int> keys_;  // Godot scancodes held
    bool primary_ = false, clicked_ = false, released_ = false, secondary_ = false, captured_ = false, right_held_ = false;
    bool rod_out_ = false;
    State state_ = State::Walking;
    int timer_ = 0, hold_ = 0;
    float failed_casts_ = 0;
    Vec3 bobber_{};
    bool bobber_in_water_ = false;
    const FishArea* area_ = nullptr;

    // events.cpp
    SpotField field_;
    std::vector<Spot>& spots_ = field_.spots;
    float rain_mix_ = 0;  // how far the light has turned to rain
    Vec3 wiped_{};  // the last spot this player used up
    void spawn(SpotKind kind, Vec3 at, float heading, const std::string& zone = {});
    void step_world();
    void draw_world();
    bool in_rain() const;
    bool doused(Vec3 at) const;  // a campfire there
    Renderer::Hour hour() const;
public:
    // the sky and light at a tick of the day, for the title screen too
    static Renderer::Hour hour_at(float ticks, bool scary);
private:
    float day_ticks() const;
    std::vector<Renderer::Light> lamps() const;
    // Chicago's flashlight: stays lit, clipped on, when smth else is in hand
    static constexpr int kBatteryTicks = 10 * 60 * 60;  // one battery: 10 minutes lit
    bool torch_lit_ = false;
    std::int64_t torch_ref_ = 0;
    int torch_charge() const;  // ticks left in the one that is lit
    float torch_power() const;
    std::int64_t bulb_left() const;
    void pile_batteries();
    void toggle_torch();
    void change_batteries();
    void step_torch();
    float fixed_hour_ = -1;  // tests pin the sky, -1 follows the clock
    const Spot* spot_at(Vec3 p) const;
    void wipe(Vec3 at);
    void hear_world(const Variant& spots);
    void receive_notice(const std::string& text);  // a green line in the chat
    Catch catch_;
    std::optional<Reel> reel_;

    std::map<std::uint64_t, Remote> others_;
    std::vector<std::pair<std::uint64_t, std::string>> requests_;
    std::vector<Note> notes_;
    std::vector<ChatLine> chat_;
    std::unique_ptr<Speech> speech_;
    std::unique_ptr<Guitar> guitar_;
    std::unique_ptr<Labeler> labeler_;
    std::unique_ptr<ScratchTicket> ticket_;
    std::int64_t ticket_ref_ = 0;
    std::int64_t ticket_serial_ = 0;  // which one of the stack is out
    int ticket_wait_ = 0;
    bool ticket_won_ = false;
    // the metal detector: what this one has dug up, and its beeping
    struct Dug { Vec3 at; float size; };
    std::vector<Dug> dug_;
    std::vector<Vec3> on_;  // the spots underfoot last tick
    int detect_tick_ = 0, beep_in_ = 0;
    bool beep_b_ = false;
    int beeps_ = 0;
    float beep_pitch_ = 1;
    float dot_ = 0;
    int item_cooldown_ = 0, punches_ = 0;
    // what a click does with the tool in hand (item_resource.action)
    void use_tool(const std::string& id);
    void open_chest();  // player.gd _open_chest and _open_ringbox
    void open_ringbox();
    void drink(const std::string& kind);  // player.gd _consume_item
    void remove_one(std::int64_t ref);    // one off a stack in the inventory
    // what the brews leave behind, in 60 hz frames (player.gd _process_timers)
    struct Brew {
        int boost = 0, catching = 0, drunk = 0, bounce = 0, wander = 0;
        float speed = 1, chance = 1, reel = 1, xp = 1, gold_lo = 0, gold_hi = 0, gold_part = 0, jump = 1, dive = 1;
        Vec3 way{};
    } brew_;
    float reel_pitch_ = 1;
    // player.gd _bark and _kiss: 0 bark, 1 growl, 2 whine, 3 kiss
    void utter(int kind);
    float doppler(Vec3 source, Vec3 velocity) const;
    // whether anything within `radius` of `at` can be on the screen
    bool seen(Vec3 at, float radius) const;
    std::unique_ptr<Mods> mods_;
    // F3: frames, the network and what the server has had to put right
    void overlay(std::vector<Quad>& out);
    bool overlay_ = false;
    std::unique_ptr<Font> overlay_font_;
    float overlay_scale_ = 0;
    std::array<float, 120> frame_ms_{};
    int frame_at_ = 0;
    unsigned corrections_ = 0, replayed_ = 0;
    float corrected_by_ = 0;
    std::vector<FrameMesh> posed_;  // one a remote player, kept for its memory
    Vec3 ear_was_{}, ear_velocity_{};
    void utterance(int kind, const std::string& species, float volume_scale_db, float pitch = 1, float pan = 0);
    int uttered_ = 0, utterance_ = 0;
    bool freecam_ = false;
    Vec3 anchor_{};
    void drown();
    // tank_insert.gd and aqua_fish.gd: the one fish kept in the aquarium
    bool tank_here() const;
    void use_tank();
    void swim();
    Vec3 swimmer_{}, swim_to_{};
    float swim_speed_ = 0.5f, swim_pace_ = 1;
    int swim_wait_ = 0, swim_offset_ = 0;
    std::int64_t swimmer_ref_ = -1;
    bool swim_flip_ = false;  // player.gd _kill
    bool drowning_ = false;
    int deaths_ = 0, safe_frames_ = 0;
    int drinking_ = 0;
    std::int64_t drinking_ref_ = 0;
    int chat_timer_ = 0;
    float chat_alpha_ = 0.4f, panel_alpha_ = 0;
    void send_message();
    void receive(std::uint64_t who, const std::string& name, const Appearance& look, std::string text,
                 std::string spoken = {});
    int drunk_tier() const;
    void labels(std::vector<Quad>& out);
    std::string typed_;
    std::unique_ptr<PauseMenu> pause_;
    std::unique_ptr<ReelScreen> reel_screen_;
    std::unique_ptr<ShopScreen> shop_;
    std::unique_ptr<Hud> hud_;
    std::unique_ptr<BaitMenu> bait_;
    std::unique_ptr<Backpack> backpack_;
    // 1.20833 s of animation played half again as fast
    static constexpr int kEquipFrames = 48;
    std::int64_t held_ref_ = 0, next_ref_ = 0;
    int equip_timer_ = 0;
    std::string lure_;  // the effect of the lure that hooked this catch
    int dress_timer_ = 0, face_frames_ = 0;
    bool wheel_ = false, prop_menu_ = false, mouse_look_ = false;
    Transition doors_;  // between zones
    // Scenes/Particles: dust on landing and running, splashes at the bobber
    enum class Burst { Land, Run, SmallSplash, Splash };
    struct Puff {
        Vec3 at, velocity;
        float age, life, size, damping, gravity;
        bool lit;
        bool teal = false;  // off a blue mushroom
        int sprite = -1;    // a particle pic in place of the sphere
        int shape = 0;      // 1 a level-up star, 2 a clod of earth, 3 a leaf, 4 confetti
        float spin = 0;     // radians a second for a leaf
        float rate = 0;     // speed_scale, where not the shape's usual
    };
    std::vector<Puff> puffs_;
    void bushes();  // bush_particle_detect.gd
    std::set<std::pair<std::uint64_t, int>> in_bush_;  // who is in which
    int leaves_ = -1;
    void clods(Vec3 at);  // dirt_pop.tres
    // playerdata.gd _add_xp and player.gd _level_up, when a save has gained
    void watch_rank();
    void rank_up(int level);
    // level_bubble over a head, with its stars and confetti
    void rank_burst(std::uint64_t who, Vec3 at);
    void rank_news(const std::string& name, int level);  // the chat's line
    std::unique_ptr<TouchPad> touch_;  // once a finger has touched
    // a finger resting on smth that a right click does smth to
    struct Press {
        long long finger = -1;
        float x = 0, y = 0, dragged = 0;
        std::uint64_t since = 0;
        bool moved = false, sent = false;
    } press_;
    bool holdable(float x, float y);
    void click_at(float x, float y, std::uint8_t button);
    void toggle_freecam();
    float pad_x_ = 0, pad_y_ = 0;  // a controllers left stick
    bool pad_run_ = false;         // and it was tapped twice
    Vec3 neck_{}, hips_{};         // where its gyro has them
    bool gyro_hips_ = false, phone_gyro_ = false;
    bool pad_purr_ = false;
    bool sprinting() const;  // the key, or the stick pushed to its rim
    void act(bool down);
    void pause_action(PauseMenu::Action action);
    // the pointer put back into the backpack's layout, which thumbs enlarge
    float window_width() const { return touch_ ? std::min(width_, height_ * 16 / 9) : width_; }
    float window_x(float x) const { return x - (width_ - window_width()) / 2; }
    int voice_kind() const;
    // a phone's shop (the depot and the quest board too) and its bait box are drawn larger: a point
    // of theirs is at `origin + (p - from) * zoom`
    float shop_zoom() const { return touch_ ? std::min(1.45f, width_ / 1720) : 1.0f; }
    float shop_x(float x) const { return touch_ ? (x - width_ / 2) / shop_zoom() + 957 : x; }
    float shop_y(float y) const { return touch_ ? (y - height_ / 2) / shop_zoom() + 430 : y; }
    float bait_zoom() const { return touch_ ? 1.35f : 1.0f; }
    bool tapped_target(float x, float y) const;  // a tap on the thing the cloud speaks of
    bool walking_controls() const;     // nothing is up over the world
    void touch_frame();
    int rank_ups_ = 0, ranked_ = 1;  // sent to the others
    std::unique_ptr<RankPopup> rank_popup_;
    int seen_level_ = 1, seen_xp_ = 0, rank_wait_ = 0;
    int gained_ = 0, gain_level_ = 1, gain_xp_ = 0;  // waiting to be shown
    std::deque<std::pair<int, int>> ranking_;        // ticks to go, rank
    // the emotes' own particles (Assets/ParticleResources), ages in seconds
    struct Mood {
        Vec3 at, velocity;
        float age, life, size;
        int picture;
        int curve = -1;  // a scale curve other than the pic's own
    };
    float motes_ = 0;  // seconds towards the blue mushrooms' next mote
    std::vector<Mood> moods_;
    void mood(const std::string& emote, Vec3 from, float yaw);
    // world.gd music_check, and Chicago's songs
    void music_check();
    void hush();  // the song stops, and it is quiet for a while
    int music_timer_ = 300, music_wait_ = 5;
    int music_phase_ = 0;  // 0 day, 1 evening, 2 night
    int cue_ = 0, linger_ = 0;  // ticks until a cued song, ticks spent about one spot
    Vec3 spot_{};
    std::string last_song_;
    bool void_song_ = false;
    bool alone() const;
    bool paired() const;  // one other beside you, both sitting or fishing
    int paired_for_ = 0;
    void sing(int phase);
    // the particle accessories one player wears (Scenes/Particles/CosmeticParticles)
    void trinkets(const std::vector<std::string>& worn, Vec3 from);
    void note(Vec3 from, float yaw);  // music_particle.tscn
    void dust(Vec3 middle, Vec3 spread, float speed, float life, int curve);  // one puff off a blue mushroom
    int meow_in_ = 0;  // ticks until the meow emote's own meow
    // what a blue mushroom gives: a push that stays untill the landing
    struct Pad {
        int since = -1;  // frames since it last threw
    };
    std::vector<Pad> pads_;
    Vec3& launch_ = mover_.launch;
    bool& launched_ = mover_.launched;
    int trail_ = 0;
    int scrape_ = 0, running_ = 0;
    int dusts_ = 0, thuds_ = 0;  // for the others, who cant tell from where we are
    void burst(Burst kind, Vec3 at, float facing = 0);  // facing: whose back a run cloud goes up behind
    void step_puffs();
    // the shopkeeper being talked to, and its "in" animaton (npc_baitsell.gd)
    Level::Npc talking_;
    mutable Level::Npc portable_;
    int popup_ = 0;
    bool talking_open_ = false;
    void shopkeeper();
    void draw_depot();
    Vec3 eye_base_{};  // the player a tick ago: what the camera follows
    void punch_stars(Vec3 from, float yaw);
    bool surfaced_ = false;  // out of the water, the screen still opening
    std::string stuck_;  // the locked animation that holds the feet
    int frame_count_ = 1000, uttered_at_ = 0;
    void draw_shopkeepers();  // the ones that move where they stand
    int keeper_time_ = 0, shutter_ = 0, hop_ = 100;
    // chalk_canvas.gd and paint_node.gd
    Doodles doodles_;  // by zone and canvas
    bool chalk_dirty_ = false;
    int chalk_wait_ = 0;
    bool chalk_mine_ = false;  // drawings here go in our own save
    void load_chalk();
    void keep_chalk();  // into the save, if this world is one's own
    std::vector<int> drawn_;                 // x, y, colour not yet sent
    bool brushed_ = false, stroke_down_ = false;
    bool line_mode_ = false;  // x with chalk out: two clicks make a line
    struct LineFrom { std::string key; float x, z; };
    std::optional<LineFrom> line_from_;
    std::string drawn_key_;  // the canvas drawn_ belongs to
    float brush_x_ = 0, brush_z_ = 0, chalk_timer_ = 0;
    void paint();
    void send_doodle(const std::string& key, const std::vector<int>& cells);
    void receive_doodle(const Variant& data);
    void draw_doodles();
    // the inbox tab and its papers
    std::unique_ptr<Letters> letters_;
    std::vector<Letters::Recipient> recipients() const;
    void deliver(const Letters::Result& result);
    // the players tab
    Backpack::Roster roster() const;
    void manage(const std::string& act, std::uint64_t who);
    bool silenced(std::uint64_t who) const;
    std::set<std::uint64_t> muted_;
    std::map<std::uint64_t, std::string> blocked_ids_;
    std::set<std::string> blocked_names_;  // the same people, for when they come back
    void waterfalls();  // thier spray and their roar
    int roar_ = -1;
    float spray_ = 0;
    struct Placed {
        std::int64_t ref;
        std::string code, zone;
        Vec3 at;
        float yaw;
        int decay = 0;  // ticks left, 0 stays untill cleared
        int age = 0;    // ticks since put down, or since taken away
        // a fishing buddy's own (fish_trap.gd)
        Catch fish{};
        bool has_fish = false;
        float failed = 0;
        int timer = 0, progress = 0, bounce = -1, blink = 0;
    };
    std::vector<Placed> leaving_;  // props on their way out
    // a prop goes: with a bounce, and the stall in a spray of dirt
    void leave_prop(const Placed& prop);
    std::vector<Placed> props_;
    std::map<std::uint64_t, std::vector<Placed>> their_props_;  // everyone elses, as the host says
    std::vector<const Placed*> props_here() const;  // all of them in this zone, yours and theirs
    void heard_props(std::uint64_t who, const Variant& list);
    std::string sent_props_;  // what the others last heard of ours
    // game_lantern.cpp
    std::int64_t lantern_oil(std::int64_t ref) const;
    const Placed* lantern_placed(std::int64_t ref) const;
    const Placed* lantern_here() const;
    bool lantern_carried() const;
    void take_lantern(std::int64_t ref);
    void step_lantern();
    void fill_lantern();
    float lantern_power(std::int64_t ref) const;  // sinks as the oil runs out
    float lantern_level(std::int64_t ref) const;  // 0 dry to 1 full
    std::int64_t cannister() const;               // one in the bag, or 0
    std::uint64_t other_lantern_here() const;
    std::string refuel_prompt() const;
    bool pour_nearby();
    void pour(std::int64_t lantern, std::int64_t can);
    void refuelled(const Vec3& from, const std::string& who);
    // game_detect.cpp
    bool detecting() const;
    const Spot* treasure_here() const;
    void step_detector();
    void dig_up(Vec3 at);
    void dirt(Vec3 at);
    void quests(const char* event);  // counted, and told when one is done
    void step_ticket();
    // every scratch ticket has its own serial, once its scratched it never comes back
    bool scratched_before(std::int64_t serial) const;
    void sweep_tickets(bool say);
    std::int64_t ticket_serial(std::int64_t ref);
    void retire_ticket();
    void close_ticket(bool won);
    // game_buddies.cpp
    static constexpr int kSpriteOwned = 26, kSpriteCaught = 27;
    void step_buddies();
    void take_fish(Placed& p);
    // server authority: someone else hosting means they roll, not us
    int wallet_wait_ = 0, refused_wait_ = 0;
    void tell_wallet();  // the server keeps its own count of our stuff
    bool remote() const { return session_.active() && !session_.hosting(); }
    Rig rig() const;
    Rig picked_rig() const;  // whats selected right now
    std::string cast_bait_, cast_lure_;
    int my_cloud_ = 0;  // frames your shower lure cloud has left
    void pop_star(float x, float y);
    void hooked(const Bite& bite);
    void tell_line();
    void rolled(const Variant& answer);
    void got_dug(Vec3 at, const std::string& id);
    void open_ticket(std::int64_t ref, const std::string& id, const std::vector<TicketSpot>& list);
    void got_chest(std::int64_t ref, std::uint32_t roll);
    Bite bite_;
    bool line_out_ = false, line_reeling_ = false;
    int line_timer_ = 0;
    std::int64_t ticket_asked_ = 0, chest_asked_ = 0;
    float ask_wait_ = 0;  // ticks before asking again
    void buddy_cleared(Placed& p);
    Placed* buddy_here();
    void use_buddy(Placed& p);
    void draw_buddy(const Placed& p);
    bool showcase_ = false;  // showing a catch that no rod made
    float size_goal_ = 1;  // what the shrinking and growing drinks ask for
    float grown() const { return input_.size; }
    // where each flag travelled by stands, to come back to exactly
    struct Return { std::string zone; Vec3 at, entry; };
    std::vector<Return> returns_;
    struct PropButton { std::int64_t ref; std::string icon, name; Rect rect; std::string about = {}; };
    Rect prop_panel() const;
    void draw_props(std::vector<Quad>& out);
    float prop_y_ = 600;
    int prop_rows_over() const;
    int prop_scroll_ = 0;
    std::vector<PropButton> prop_buttons() const;  // ref -1: clear all
    const Placed* island_here() const;
    float wheel_fade_ = 0;
    std::map<std::string, TextureId> wheel_art_;
    bool close_ = false, saved_ = false;
    bool typing_ = false, paused_ = false, hidden_ = false, settings_ = false, quit_ = false, blocked_ = false;
    float accumulator_ = 0, send_timer_ = 0, save_timer_ = 0;
    float scale_ = 1, width_ = 1920, height_ = 1080, mouse_x_ = 0, mouse_y_ = 0;
};

}  // namespace chicago
