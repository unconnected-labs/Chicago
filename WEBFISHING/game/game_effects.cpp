// sounds, particles and things held in the hand
#include <span>
#include "game/game_internal.hpp"

namespace chicago {

// the player's sounds are 3D players a few metres from the camera
float Game::heard(float unit_db, float max_db) const {
    return std::min(max_db, unit_db - 20 * std::log10(std::max(reach_, 0.1f)));
}

float Game::pan(Vec3 at) const {
    const Vec3 way = at - eye_;
    const float far = length(way);
    if (far < 0.01f) return 0;
    // never all to one side, so one earbud still gets it, and whats on top of the camera stays middle
    return 0.75f * dot(way, right_) / far * std::min(far / 3, 1.0f);
}

void Game::sound(Sound which, float volume_db, float fixed_pitch) {
    const float far = 20 * std::log10(1.8f / std::max(reach_, 1.8f));
    float pitch = fixed_pitch > 0 ? fixed_pitch : 1;
    if (which == sfxStep || which == sfxStepRun)
        pitch = std::uniform_real_distribution<float>(1 / 1.3f, 1.3f)(random_);
    if (which == sfxStepRun) pitch = std::uniform_real_distribution<float>(1 / 1.5f, 1.5f)(random_);
    // the character's own sounds (player.tscn sound_manager)
    static constexpr struct { Sound which; float unit, max; } kWorn[]{
        {sfxStep, 0.5f, -12},  {sfxStepRun, 0.5f, -16}, {sfxBeepA, 0, 0},       {sfxBeepB, 0, 0},        {sfxEquip, 0, -8},     {sfxSplash, -3, -24},    {sfxSplashSmall, -3, -20}, {sfxLand, -3, -20},
        {sfxJump, -3, -6},     {sfxDiveWoosh, -3, -6},  {sfxDrown, -3, -12},       {sfxWoosh, 0, -12},
        {sfxDrink, 0, -12},    {sfxDrinkNoCap, 0, -12}, {sfxPunch, 0.2f, -8},      {sfxTambourine, 2.5f, -1.5f},
        {sfxPhone, 0.2f, -14}, {sfxKiss, 0.5f, -6}};
    float db = volume_db + far * 0.5f;
    for (const auto& w : kWorn)
        if (w.which == which) db = heard(w.unit, w.max) + (volume_db > 0 ? 8.0f : 0.0f);  // over 0: a heavy landing
    audio_.play(sounds_[which], db, Audio::kSfx, pitch);
}

void Game::dust(Vec3 middle, Vec3 spread, float speed, float life, int curve) {
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    const float up = roll(-1, 1), turn = roll(0, 6.2831853f), flat = std::sqrt(1 - up * up);
    moods_.push_back({middle + Vec3{roll(-spread.x, spread.x), roll(-spread.y, spread.y), roll(-spread.z, spread.z)},
                      Vec3{flat * std::cos(turn), up, flat * std::sin(turn)} * speed, 0, life, 1, 8, curve});
}

void Game::trinkets(const std::vector<std::string>& worn, Vec3 from) {
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    struct Kind {
        const char* id;
        int every;  // ticks: lifetime over amount
        float life, speed, size, size_random;
        int picture, curve;
    };
    constexpr Kind kKinds[]{{"accessory_alien_particles", 27, 5, 0.1f, 0.2f, 0.6f, 11, 6},
                            {"accessory_goldsparkle_particles", 13, 1.5f, 0, 0.15f, 0.6f, 1, 7},
                            {"accessory_sparkle_particles", 13, 1.5f, 0, 0.15f, 0.6f, 0, 7},
                            {"accessory_heart_particles", 18, 3, 0.15f, 0.25f, 0.5f, 6, 7},
                            {"accessory_stink_particles", 150, 5, 0.15f, 0.25f, 0.5f, 12, 7},
                            {"accessory_stink_particles", 17, 4, 0, 0.7f, 0.23f, 13, 8}};
    for (const Kind& k : kKinds) {
        if (frame_count_ % k.every != 0 || std::find(worn.begin(), worn.end(), k.id) == worn.end()) continue;
        const float wide = k.picture == 13 ? 0.7f : 1.0f;
        const float up = roll(-1, 1), turn = roll(0, 6.2831853f), flat = std::sqrt(1 - up * up);
        moods_.push_back({from + Vec3{roll(-wide, wide), 0.2f + roll(-1.2f, 1.2f), roll(-wide, wide)},
                          Vec3{flat * std::cos(turn), up, flat * std::sin(turn)} * (k.speed * roll(0.51f, 1)), 0, k.life,
                          k.size * (1 - k.size_random * roll(0, 1)), k.picture, k.curve});
    }
}

void Game::note(Vec3 from, float yaw) {
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    const Vec3 across{std::cos(yaw), 0, -std::sin(yaw)};
    const float at = roll(0, 6.2831853f), far = roll(0.8f, 1.2f), way = roll(0, 6.2831853f);
    moods_.push_back({from + across * (std::cos(at) * far) + Vec3{0, std::sin(at) * far, 0},
                      (across * std::cos(way) + Vec3{0, std::sin(way), 0}) * (0.3f * roll(0.53f, 1)), 0, 3, 0.2f,
                      18 + int(random_() % 4), 9});
}

namespace {

struct Song {
    const char* name;
    const char* path;
    float db;  // evened out, each by how loud its file is
};
constexpr Song kDaySongs[]{{"music1", "Sounds/Music/webfishing_music1_draft2b_title.ogg", -8},
                           {"music2", "Sounds/Music/webfishing_music2_draft4_dinky.ogg", -7},
                           {"music3", "Sounds/Music/webfishing_music3_draft3_somber.ogg", 2},
                           // the game jam build's title music, as the title screen sometimes plays
                           {"gamejam", "engine/assets/music/gamejam.mp3", -17}};
constexpr Song kEveningSongs[]{{"fuibi", "engine/assets/music/fuibi.mp3", -16},
                               {"peinos", "engine/assets/music/peinos.mp3", -11},
                               {"puhsi", "engine/assets/music/Puhsi.mp3", -15}};
constexpr Song kTogether{"together", "engine/assets/music/together.mp3", -10};
constexpr Song kVoidSong{"vo1d", "engine/assets/music/vo1d.mp3", -16};

}  // namespace

// nobody else in the sever, or nobody near and a minute spent in one place
bool Game::alone() const {
    if (others_.empty()) return true;
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && length(r.position - body_.position) < 25) return false;
    return linger_ >= 60 * 60;
}

// just the two of you: one other within a few steps, nobody else about
bool Game::paired() const {
    if (!input_.sitting && !rod_out_) return false;
    int about = 0;
    bool beside = false;
    for (const auto& [id, r] : others_) {
        if (!r.placed || r.zone != zone_) continue;
        const float far = length(r.position - body_.position);
        if (far >= 25) continue;
        ++about;
        beside = far < 4 && (r.input.sitting || r.input.holding_rod);
    }
    return about == 1 && beside;
}

// one song for this time of day, never the one just heard
void Game::sing(int phase) {
    auto roll = [&] { return std::uniform_real_distribution<float>(0, 1)(random_); };
    auto from = [&](std::span<const Song> songs) {
        std::size_t i = random_() % songs.size();
        if (last_song_ == songs[i].name) i = (i + 1) % songs.size();
        return songs[i];
    };
    Song song = from(phase == 1 ? std::span<const Song>(kEveningSongs) : std::span<const Song>(kDaySongs));
    // Together: the night's, and one for being by oneself at any hour
    if (last_song_ != kTogether.name && ((phase == 2 && roll() < 0.6f) || (alone() && roll() < 0.3f) || (paired() && roll() < 0.5f))) song = kTogether;
    last_song_ = song.name;
    audio_.play_song(game_ + song.path, song.db);
    music_wait_ = int(random_() % 80) + 100;  // eight to fifteen minutes of quiet
}

void Game::hush() {
    audio_.stop_music();
    void_song_ = false, cue_ = linger_ = 0;
    music_timer_ = 300, music_wait_ = 5;
}

// called every tick
void Game::music_check() {
    if (length(body_.position - spot_) > 8) spot_ = body_.position, linger_ = 0;
    else ++linger_;
    // the void has its own, round and round
    if (zone_ == "void_zone") {
        if (!void_song_) audio_.stop_music(), void_song_ = true, music_timer_ = 1;
        if (--music_timer_ <= 0) {
            music_timer_ = 60;
            if (!audio_.song_playing()) audio_.play_song(game_ + kVoidSong.path, kVoidSong.db);
        }
        return;
    }
    if (void_song_) audio_.stop_music(), void_song_ = false, music_timer_ = 300;

    const float t = day_ticks();
    const int phase = t >= 11000 && t < 13500 ? 1 : t >= 13500 && t < 22500 ? 2 : 0;
    if (phase != music_phase_) {
        music_phase_ = phase;
        // as evening or night comes in, often enough, a song soon after
        cue_ = phase != 0 && std::uniform_real_distribution<float>(0, 1)(random_) < (phase == 1 ? 0.6f : 0.45f)
                   ? 60 * int(3 + random_() % (phase == 1 ? 20 : 90)) : 0;
    }
    if (cue_ > 0 && --cue_ == 0 && !audio_.song_playing()) {
        if (phase == 2) {  // the night's is togheter
            last_song_ = kTogether.name, music_wait_ = int(random_() % 80) + 100;
            audio_.play_song(game_ + kTogether.path, kTogether.db);
        } else {
            sing(phase);
        }
    }
    // a minute side by side, and it may start for the two of you
    paired_for_ = paired() ? paired_for_ + 1 : 0;
    if (paired_for_ == 60 * 60 && !audio_.song_playing() && last_song_ != kTogether.name &&
        std::uniform_real_distribution<float>(0, 1)(random_) < 0.5f) {
        last_song_ = kTogether.name, music_wait_ = int(random_() % 80) + 100;
        audio_.play_song(game_ + kTogether.path, kTogether.db);
    }
    // world.gd's own rolls, every five seconds
    if (--music_timer_ > 0) return;
    music_timer_ = 300;
    if (audio_.song_playing()) return;
    if (music_wait_ > 0) --music_wait_;
    else if (std::uniform_real_distribution<float>(0, 1)(random_) < 0.15f) sing(phase);
}

void Game::mood(const std::string& emote, Vec3 from, float yaw) {
    // the particles hang off the palyer, and turn with them
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    if (emote == "emote_angry") moods_.push_back({from + Xform::yaw(yaw, {0, 0, 0}).turn({-0.286f, 0.702f, -0.388f}), {}, 0, 2.5f, 1, 5});
    if (emote == "emote_surprised") moods_.push_back({from + Vec3{0, 1.244f, 0}, {}, 0, 1.8f, 1.75f, 7});
    const bool kiss = emote == "kiss";  // kiss.tscn: the same heart, only one
    if (!kiss && emote != "emote_love") return;
    for (int i = 0; i < (kiss ? 1 : 7); ++i) {  // explosiveness 0.16: nearly evenly over the lifetime
        Vec3 in;
        do in = {roll(-1, 1), roll(-1, 1), roll(-1, 1)};
        while (dot(in, in) > 1);
        const float round = roll(0, 6.2831853f), off = roll(0, 35 * kPi / 180);
        const Vec3 way{std::sin(off) * std::cos(round), std::cos(off), std::sin(off) * std::sin(round)};
        moods_.push_back({from + Vec3{0, 0.244f, 0} + in * 0.7f, way * (1.25f * roll(0.5f, 1)),
                          -float(i) / 7 * 1.8f * 0.84f, 1.8f, roll(0.4f, 1), 6});
    }
}

void Game::burst(Burst kind, Vec3 at, float facing) {
    struct Kind { int amount; float life, speed, spread, damping, gravity, up; bool lit; };
    // amount, lifetime / speed_scale, initial_velocity, spread, damping, gravity
    constexpr Kind kKinds[]{{10, 1.0f, 1.5f, 3.14f, 0.52f, 1, 0, true},
                            {3, 1.0f, 1.2f, 0.43f, 0.65f, 1, 0.3f, true},
                            {5, 1.25f, 3, 0.45f, 0, -4, 1, false},
                            {10, 1.25f, 4, 0.45f, 0, -4, 1, false}};
    const Kind& k = kKinds[int(kind)];
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    for (int i = 0; i < k.amount; ++i) {
        Vec3 way;
        if (kind == Burst::Land) {
            const float a = roll(0, 6.2831853f);
            way = {std::cos(a), 0, std::sin(a)};
        } else if (kind == Burst::Run) {
            const float a = facing + roll(-k.spread, k.spread);  // thrown up behind
            way = {std::sin(a), k.up, std::cos(a)};
        } else {
            const float a = roll(0, 6.2831853f), tilt = roll(0, k.spread);
            way = {std::sin(tilt) * std::cos(a), std::cos(tilt), std::sin(tilt) * std::sin(a)};
        }
        const float speed = k.speed * roll(0.62f, 1);
        puffs_.push_back({at + Vec3{roll(-0.1f, 0.1f), 0, roll(-0.1f, 0.1f)}, way * speed, 0,
                          k.life * roll(0.87f, 1), 0.1f + roll(0, 0.05f), k.damping, k.gravity, k.lit});
    }
}

// metal_spawn.gd _reveal: its stars (lvlup.tres) and the earth thrown up
void Game::dirt(Vec3 at) {
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    auto way = [&](float spread) {
        const float a = roll(0, 6.2831853f), tilt = roll(0, spread * 3.14159265f / 180);
        return Vec3{std::sin(tilt) * std::cos(a), std::cos(tilt), std::sin(tilt) * std::sin(a)};
    };
    for (int i = 0; i < 8; ++i) {
        Puff p{at + Vec3{0, 0.332f, 0}, way(37.3f) * (7 * roll(0.61f, 1)), 0, 2.0f, 1.0f, 3.41f, -6, false};
        p.sprite = 29, p.shape = 1;
        p.spin = 178.5f * 3.14159265f / 180 * roll(0.71f, 1);
        puffs_.push_back(p);
    }
    clods(at);
}

void Game::clods(Vec3 at) {
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    for (int i = 0; i < 16; ++i) {
        const float a = roll(0, 6.2831853f), tilt = roll(0, 24 * 3.14159265f / 180);
        const Vec3 way{std::sin(tilt) * std::cos(a), std::cos(tilt), std::sin(tilt) * std::sin(a)};
        Puff p{at + Vec3{roll(-0.3f, 0.3f), roll(-0.3f, 0.3f), roll(-0.3f, 0.3f)}, way * (6 * roll(0.58f, 1)), 0,
               2.0f * roll(0.39f, 1), roll(0.56f, 1), 0, -9.8f, false};
        p.shape = 2;
        puffs_.push_back(p);
    }
}

// emotion_particles punch_particles and punchb_particles: four stars each
void Game::punch_stars(Vec3 from, float yaw) {
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    const Vec3 at = from + Vec3{-std::sin(yaw) * 0.968f, -0.337f, -std::cos(yaw) * 0.968f};
    for (int i = 0; i < 8; ++i) {
        const float a = roll(0, 6.2831853f), up = roll(-1, 1), flat = std::sqrt(1 - up * up);
        const Vec3 way{flat * std::cos(a), up, flat * std::sin(a)};
        Puff p{at + way * roll(0, 0.2f), way * 0.5f, 0, 2.0f, 0.3f, 0, -0.5f, false};
        p.sprite = 3 + i % 2;
        puffs_.push_back(p);
    }
}

// walking into a bush: it rustles and lets go of a few leaves, once
void Game::bushes() {
    std::set<std::pair<std::uint64_t, int>> now;
    auto touch = [&](std::uint64_t who, Vec3 body) {
        int index = 0;
        auto at_bush = [&](Vec3 at, float scale) {
            const std::pair<std::uint64_t, int> key{who, index++};
            // the detector's sphere against the palyer's capsule (0.1 round, 1.788 tall)
            const Vec3 middle = at + Vec3{0, 0.552f * scale, 0};
            const Vec3 nearest{body.x, std::clamp(middle.y, body.y - 0.894f, body.y + 0.894f), body.z};
            if (length(nearest - middle) > 1.468f * scale + 0.1f) return;
            now.insert(key);
            if (in_bush_.count(key)) return;
            auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
            for (int i = 0; i < 8; ++i) {  // bush.tres, everything in the bush's own scale
                const float spread = 28.87f * 3.14159265f / 180, a = roll(-spread, spread), b = roll(-spread, spread);
                Vec3 way{std::sin(a) * std::cos(b), std::cos(a) * std::cos(b), std::sin(b)};
                way = way * (1 / length(way));
                // explosiveness 0.92: they leave over an eighth of a second
                Puff leaf{at, way * (7 * roll(0.63f, 1) * scale), -1.5f * 0.08f * float(i) / 8, 1.5f, scale, 0,
                          -9.8f * scale, false};
                leaf.sprite = 30, leaf.shape = 3;
                leaf.spin = 235.1f * 3.14159265f / 180 * roll(-0.52f, 1.0f);
                puffs_.push_back(leaf);
            }
            if (leaves_ < 0) leaves_ = audio_.load_voice(game_ + "Sounds/Old/leaves.ogg");  // say() takes these
            // unit_size 2.2, max_db -6, a pitch a tenth either way
            const float db = std::min(-6.0f, 20 * std::log10(2.2f / std::max(length(at - eye_), 0.1f)));
            audio_.say(leaves_, std::pow(10.0f, db / 20), roll(0.91f, 1.1f), Audio::kSfx, 7000, pan(at));
        };
        for (const Level::Bush& bush : level_.bushes) at_bush(bush.at, bush.scale);
        for (const Placed* p : props_here())
            if (p->code == "bush") at_bush(p->at, 1);
    };
    touch(0, body_.position);
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_) touch(id, r.position);
    in_bush_ = std::move(now);
}

void Game::step_puffs() {
    for (Puff& p : puffs_) {
        p.age += kStep * 1;
        if (p.age < 0) continue;  // not out yet
        const float rate = p.rate > 0 ? p.rate : p.shape == 3 ? 1.0f : 2.0f;  // the particles' speed_scale
        const float speed = length(p.velocity);
        if (p.damping > 0 && speed > 0)
            p.velocity = p.velocity * (std::max(0.0f, speed - p.damping * kStep * (p.rate > 0 ? p.rate : 2)) / speed);
        p.velocity.y += p.gravity * kStep * rate;
        p.at = p.at + p.velocity * (kStep * rate);
    }
    std::erase_if(puffs_, [](const Puff& p) { return p.age >= p.life; });
    for (Mood& m : moods_) {
        m.age += kStep;
        if (m.age < 0) continue;
        if (m.picture == 6 && m.curve < 0) m.velocity.y += 0.2f * kStep;
        if (m.picture >= 18 && m.picture < 22) m.velocity.y += 0.6f * kStep;
        if (m.picture == 22) m.velocity.y += 0.3f * kStep;
        if (m.picture == 8)  // linear_accel -0.11
            if (const float v = length(m.velocity); v > 0) m.velocity = m.velocity * (std::max(v - 0.11f * kStep, 0.0f) / v);
        m.at = m.at + m.velocity * kStep;
    }
    std::erase_if(moods_, [](const Mood& m) { return m.age >= m.life; });
}

float Game::doppler(Vec3 source, Vec3 velocity) const {
    const Vec3 way = source - eye_;
    const float far = length(way);
    if (far < 0.5f) return 1;
    // soud far slower than life, so a slide past can be heard at all
    constexpr float kSound = 90;
    const Vec3 toward = way * (1 / far);
    return std::clamp((kSound + dot(ear_velocity_, toward)) / (kSound + dot(velocity, toward)), 0.8f, 1.25f);
}

void Game::waterfalls() {
    spray_ += kStep;
    // the ear is the camera, a jump of it (a door, a shop) is not motion
    const Vec3 moved = (eye_ - ear_was_) * 60.0f;
    ear_was_ = eye_;
    ear_velocity_ = length(moved) > 60 ? Vec3{} : ear_velocity_ + (moved - ear_velocity_) * 0.2f;
    // both falls are one recording, so it is heard from the nearer
    float far = 100;
    Vec3 nearest{};
    for (const Vec3& at : level_.roars)
        if (const float d = length(at - eye_); d < far) far = d, nearest = at;
    // AudioStreamPlayer3D: unit_size 2.5, max_db -6.5, silent at 55
    const float db = std::min(-6.5f, 20 * std::log10(2.5f / std::max(far, 0.1f)));
    const float level = std::pow(10.0f, db / 20) * (1 - far / 55) * 0.70710678f;
    if (roar_ < 0 && far < 55) roar_ = audio_.load(game_ + "Sounds/waterfall.ogg", true);
    if (roar_ >= 0) audio_.loop(roar_, level > 0 ? 20 * std::log10(level) : -80.0f, level > 0,
                               doppler(nearest, {}), Audio::kSfx, pan(nearest));
}

Game::Carried Game::carried_picture() const {
    Carried c;
    if (holding_catch() && !(characters_ && characters_->has_model(catch_.id))) {
        c = {catch_.id, float(catch_.size), int(catch_.quality)};
    } else if (!holding_catch() && !rod_out_ && held_ref_ != 0 && skate_.board < 0 && state_ == State::Walking && tackle_.held.empty() &&
               !lantern_placed(held_ref_)) {
        c.id = item_id(held_ref_);
        if (const Variant* inventory = saves_.player().find("inventory"))
            for (const Variant& e : inventory->items())
                if (const Variant* own = e.find("ref"); own && own->as_int() == held_ref_) {
                    c.size = e.find("size") ? float(e.find("size")->as_real()) : 0;
                    c.quality = e.find("quality") ? int(e.find("quality")->as_int()) : 0;
                }
    }
    return c;
}

void Game::held_picture(const Carried& c, const Flop& flop, const Animator& anim, const AnimInput& input, Vec3 at,
                        float yaw) {
    const std::string& id = c.id;
    const float size = c.size;
    const int quality = c.quality;
    const auto found = saves_.game().items.find(id);
    if (found == saves_.game().items.end() || found->second.icon.empty()) return;
    const GameData::Item& item = found->second;
    // player.gd _update_held_item
    const float scale = item.uses_size ? size * (0.07f - std::clamp(size * 0.01f, 0.01f, 0.061f)) : 1.0f;
    const float squared = item.uses_size ? scale * scale : 0.0f;
    constexpr Color kMod[]{{1, 1, 1, 1}, {0.898f, 0.961f, 0.941f, 1}, {0.918f, 0.988f, 0.961f, 1},
                           {0.835f, 0.988f, 0.961f, 1}, {0.988f, 0.941f, 0.835f, 1}, {0.988f, 0.835f, 0.875f, 1}};
    int wide = 0, tall = 0;
    png_size(game_ + item.icon, wide, tall);
    characters_->draw_held(frame_, anim, input, at, yaw, game_ + item.icon, wide, scale, flop.x,
                           std::clamp(squared * 0.08f, 0.0f, 0.36f), item.hold_offset + std::clamp(squared, 0.0f, 16.0f),
                           flop.turn, std::clamp(squared, 0.0f, 55.0f) * 0.7f, kMod[std::clamp(quality, 0, 5)]);
}

void Game::flop(Flop& flop, const Carried& c) {
    const std::string& id = c.id;
    const float size = c.size;
    const auto found = saves_.game().items.find(id);
    float mult = 0;
    if (found != saves_.game().items.end() && found->second.category == "fish" && found->second.alive) {
        const float scale = size * (0.07f - std::clamp(size * 0.01f, 0.01f, 0.061f));
        mult = std::clamp(scale * 3.5f, 0.0f, 1.2f);
    }
    if (mult <= 0) {
        flop = {};
        return;
    }
    flop.vel -= 15 * kStep * mult;
    flop.x = std::clamp(flop.x + flop.vel * kStep, 0.0f, 0.5f);
    flop.turn += (flop.aim * 25 * std::pow(flop.x, 2.5f) - flop.turn) * 0.7f;
    if (--flop.wait <= 0 && flop.x < 0.3f) {
        auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
        flop.wait = int(roll(20, 130));
        flop.vel = roll(1, 2.6f) * mult;
        flop.aim = roll(-24, 24);
    }
}

// the Sprite3Ds of fish that are not in a hand: the one coming in on the bobber
void Game::fish_pictures() {
    if (!characters_) return;
    int iw = 0, ih = 0;  // 0.01 units a pixel
    if (state_ == State::Caught && won_ && timer_ < 55) {  // player.gd _update_caught_item
        const auto found = saves_.game().items.find(catch_.id);
        if (found != saves_.game().items.end() && !found->second.icon.empty()) {
            const GameData::Item& item = found->second;
            const float scale = item.uses_size ? catch_.size * 0.01f : 1.0f;
            const Vec3 at = tackle_.bobber_at +
                            Vec3{0, -0.206f + std::clamp(scale * scale * 0.08f, 0.0f, 0.36f) +
                                        (item.hold_offset + std::clamp(scale * scale, 0.0f, 16.0f)) * 0.01f * scale, 0};
            png_size(game_ + item.icon, iw, ih);
            characters_->draw_icon(frame_, game_ + item.icon, at, float(iw) * 0.005f * scale,
                                   float(ih) * 0.005f * scale, lit(at));
        }
    }
    if (swimmer_ref_ < 0 || level_.swim_points.empty()) return;
    const Variant* saved = saves_.player().find("saved_aqua_fish");
    const Variant *id = saved->find("id"), *size = saved->find("size"), *quality = saved->find("quality");
    const auto found = saves_.game().items.find(id ? id->as_string() : std::string());
    if (found == saves_.game().items.end() || found->second.icon.empty()) return;
    const float amount = size ? float(size->as_real(1)) : 1.0f;
    const float grown =
        found->second.uses_size ? amount * (0.07f - std::clamp(amount * 0.01f, 0.01f, 0.061f)) : 1.0f;
    constexpr float kMod[][3]{{1, 1, 1},          {.898f, .961f, .941f}, {.918f, .988f, .961f},
                              {.835f, .988f, .961f}, {.988f, .941f, .835f}, {.988f, .835f, .875f}};
    const auto q = std::clamp<std::int64_t>(quality ? quality->as_int() : 0, 0, 5);
    const Color light = lit(swimmer_);
    png_size(game_ + found->second.icon, iw, ih);
    characters_->draw_icon(frame_, game_ + found->second.icon, swimmer_,
                           float(iw) * 0.005f * grown * (swim_flip_ ? -1 : 1), float(ih) * 0.005f * grown,
                           {kMod[q][0] * light.r, kMod[q][1] * light.g, kMod[q][2] * light.b, 1});
}

}  // namespace chicago
