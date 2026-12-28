// entering and leaving the world, and the 60 hz tick
#include "game/game_internal.hpp"
#include "mods/mods.hpp"

namespace chicago {

Game::~Game() = default;

Game::Game(Renderer& renderer, Audio& audio, const std::string& game_dir, const std::string& shader_dir,
           const Options& options, Saves& saves, Session& session)
    : renderer_(renderer), audio_(audio), game_(game_dir), shaders_(shader_dir), options_(options), saves_(saves),
      session_(session),
      pause_(std::make_unique<PauseMenu>(renderer, audio, game_dir)),
      reel_screen_(std::make_unique<ReelScreen>(renderer, audio, game_dir)),
      shop_(std::make_unique<ShopScreen>(renderer, audio, game_dir)),
      hud_(std::make_unique<Hud>(renderer, game_dir)),
      bait_(std::make_unique<BaitMenu>(renderer, game_dir)),
      backpack_(std::make_unique<Backpack>(renderer, game_dir)),
      doors_(audio, game_dir) {
    letters_ = std::make_unique<Letters>(renderer, game_dir);
    constexpr const char* kFiles[sfxCount]{"Old/footstep2", "run_very_fast", "Old/equip",      "Old/splash",
                                          "splash_small",  "Old/landb",     "Old/land",       "Old/dive_woosh",
                                          "Old/dive_scrape", "reel_slow",   "reel_fast",      "woosh",
                                          "strum",         "menu_blip",     "menu_blipb",     "tb_rustle",
                                          "backpack_open", "backpack_close", "zip",           "equip_cos",
                                          "punch",         "tambourine",
                                          "phone_call", "meteor_land", "meteor_fly", "rain_loop", "store_bell", "bounce_b",
                                          "drink", "drink_nocap",
                                          "Fishing/minigame_reeling", "Fishing/minigame_click",
                                          "Fishing/minigame_breaka", "Fishing/minigame_win",
                                          "Fishing/minigame_fail", "Fishing/minigame_failb", "Old/drown2", "cat_meow", "cat_hiss",
                                          "cat_purr", "dog_bark", "dog_growl", "dog_whine", "kiss",
                                          "ui_swish",      "button_down",  "button_up",
                                          "bucket1",     "bucket2",
                                          "bucket3",       "blip",
                                          "label_open",  "labler_end",
                                          "metal_detect_beep_slow", "metal_detect_beep_slowb", "scratching", "lotto_win",
                                          "jingle_win", "jingle_lose", "paper_rip",
                                          "tb_open", "tb_close",
                                          "request_jingle", "notification"};
    for (int i = 0; i < sfxCount; ++i)
        sounds_[i] = audio_.load(game_ + "Sounds/" + kFiles[i] + (i == sfxBounce || i == sfxRip ? ".wav" : ".ogg"), i == sfxScratch || i == sfxDiveScrape || i == sfxReelSlow || i == sfxReelFast || i == sfxRain || i == sfxMiniReel);
    for (int i = 0; i < 26; ++i)
        voice_[std::size_t(i)] = audio_.load_voice(game_ + "Sounds/Voice/NewVoice/" + char('A' + i) + ".ogg");
    slide_sound_ = sounds_[sfxDiveScrape];
    for (const auto& [i, name] : {std::pair{0, "meow"}, {1, "hiss"}, {2, "purr"}})
        rabbit_voice_[std::size_t(i)] = audio_.load(game_ + "engine/assets/mods/rabbit_" + name + ".ogg");
    load_skate();
    campfire_sound_ = audio_.load(game_ + "Sounds/campfire.ogg", true);
    void_sound_ = audio_.load(game_ + "Sounds/void_ambience.ogg", true);
    fart_sound_ = audio_.load(game_ + "Sounds/fart.wav");
    speech_ = std::make_unique<Speech>(renderer_, game_);
    guitar_ = std::make_unique<Guitar>(renderer_, audio_, game_);
    labeler_ = std::make_unique<Labeler>(renderer_, game_);
    ticket_ = std::make_unique<ScratchTicket>(renderer_, game_);
}

void Game::load(const std::string& zone) {
    give_free_looks();
    const std::string pack = game_ + ".chicago_export/";
    if (!characters_) {
        characters_ = std::make_unique<Characters>(pack + "character");
        std::vector<std::string> icons;
        for (const auto& [id, item] : saves_.game().items) {
            if (!item.icon.empty()) icons.push_back(game_ + item.icon);
            for (const std::string& frame : item.frames) icons.push_back(game_ + frame);
        }
        characters_->set_icons(icons);
    }
    WorldData world = load_zone(pack + "zones/" + zone);
    characters_->add_textures(world);
    auto held = levels_.find(zone);  // 5 MB of text for the main one: read once
    if (held == levels_.end()) {
        held = levels_.emplace(zone, Level(pack + "zones/" + zone + "/zone.txt")).first;
        // the two buildings: the original's camera goes through their walls
        if (zone == "hub_building_zone" || zone == "aquarium_zone") held->second.enclose_camera();
        // the spectral hand's cave, under the river behind the falls
        if (zone == "main_zone") held->second.add_cave({{-38, 0, -88}, {6, 6.4f, -54}}, 5.35f);  // a sheet of sand lies at 5.47
        if (zone == "main_zone") prepare_island(held->second, game_ + "engine/assets/mods");
    }
    level_ = held->second;
    standing_.clear();
    world_ = renderer_.load_world(world, shaders_, world_size_);
    renderer_.set_world_fog(options_.fog_begin(), options_.fog_end());
    zone_ = zone;
}

void Game::play(const std::string& animation, bool full, int frames) {
    if (input_.emote == animation) return;
    input_.emote = animation;
    input_.full = full;
    emote_frames_ = frames;
}

void Game::enter(const std::string& name, VkExtent2D world_size) {
    session_.set_zones(game_ + ".chicago_export/zones");
    history_.clear(), unsent_.clear();
    world_size_ = world_size;
    name_ = name;
    if (saves_.current_slot() == -1) saves_.load_slot(0);
    Variant& player = saves_.player();
    // world.gd: the first visit to a save starts in the tutorial
    if (!player.find("saved_tags")) player.set("saved_tags", Variant::array());
    Variant& tags = *player.find("saved_tags");
    std::string zone = "main_zone";
    if (!tags.contains("first_join")) {
        tags.items().emplace_back("first_join");
        zone = "tutorial_zone";
    }
    // the rabbits are everybody's, as the cat and the dog are
    for (const char* id : {"species_rabbit", "species_lop", "species_bunny", "species_lop_bunny", "tail_rabbit", "tail_bunny"})
        unlock_cosmetic(player, id);
    forget_lobby();
    field_.reset(random_);
    // a game of your own, or one you host, begins in the morning
    if (!session_.connected() || session_.hosting()) session_.set_world_seconds(0);
    torch_lit_ = false;
    puffs_.clear(), moods_.clear(), meow_in_ = 0;
    const Variant *level = player.find("level"), *xp = player.find("xp");
    seen_level_ = level ? int(level->as_int(1)) : 1, seen_xp_ = xp ? int(xp->as_int()) : 0;
    gained_ = 0, ranking_.clear();
    if (!rank_popup_) rank_popup_ = std::make_unique<RankPopup>(renderer_, game_);
    rank_popup_->clear();
    requests_.clear();
    trash_ref_ = 0;
    notes_.clear();
    chat_.clear();
    keys_.clear();
    state_ = State::Walking;
    primary_ = secondary_ = typing_ = paused_ = rod_out_ = diving_ = jump_ = false;
    held_ref_ = 0;
    equip_timer_ = 0;
    wheel_ = false;
    prop_menu_ = false;
    face_frames_ = 0;
    backpack_->close();
    walk_ = dive_ = launch_ = {};
    zoom_ = arm_ = 5;
    camera_yaw_ = camera_pitch_ = yaw_ = accumulator_ = save_timer_ = 0;
    for (const NetPlayer& other : session_.players())
        others_[other.id] = {other.name, "", Appearance::from(other.cosmetics)};
    // and what was already standing when we got here
    for (const auto& [who, list] : session_.placed()) heard_props(who, list);
    if (remote())  // drinks from before dont count here, the server never saw them
        brew_.boost = brew_.bounce = brew_.catching = 0, brew_.speed = brew_.jump = brew_.dive = 1,
        brew_.chance = brew_.reel = brew_.xp = 1, brew_.gold_lo = brew_.gold_hi = brew_.gold_part = 0;
    anim_ = {};
    input_ = {};
    pile_batteries();
    load_chalk();
    returns_.clear();
    ticket_wait_ = 0, dug_.clear(), on_.clear();
    ticket_->abandon();
    labeler_->shut();
    const Variant* size = saves_.player().find("chicago_size");
    input_.size = size_goal_ = size ? std::clamp(float(size->as_real(1)), 0.7f, 1.3f) : 1.0f;
    reel_screen_->hide();
    shop_->close();
    bait_->close();
    cine_return_ = 1;
    tackle_ = {};
    warp(zone, "start");
    active_ = true;
    dress_timer_ = 1;  // the outfit goes out, and again now and then
}

void Game::leave() {
    keep_chalk();
    if (!active_) return;
    saves_.quick_save();
    renderer_.destroy_world();
    stop_skate(false);
    skate_ = {};
    sparks_.clear();
    for (const SkateSound loop : {kSkateRoll, kSkateGrind, kSkateFire}) audio_.loop(skate_sounds_[loop], 0, false);
    level_ = {};
    forget_lobby();
    hush();
    music_phase_ = 0;
    leaving_.clear();
    their_props_.clear();
    sent_props_.clear();
    if (roar_ >= 0) audio_.loop(roar_, 0, false);
    if (void_sound_ >= 0) audio_.loop(void_sound_, 0, false);
    active_ = false;
}

void Game::warp(const std::string& zone, const std::string& spawn) {
    stop_skate(false);
    sparks_.clear();
    puffs_.clear(), moods_.clear(), meow_in_ = 0;
    popup_ = 0, talking_open_ = false, talking_ = {};
    // a song carries on through a hop within the main world
    if (zone == "main_zone" && zone_ != "main_zone") hush();
    if (zone != zone_ || !active_) load(zone);
    place_mover(level_, mover_, spawn);
    if (spawn == "start" || spawn == "return_spawn") returns_.clear();  // gone home
    // off an island the place is settled after this, beside the raft
    if (spawn != "boat_exit") moved_to(spawn);
    end_fishing();
    place_camera();
    build_actors();
}

void Game::look(float yaw, float pitch, float zoom) {
    camera_yaw_ = yaw * kPi / 180;
    camera_pitch_ = pitch * kPi / 180;
    zoom_ = arm_ = zoom;
    place_camera();
    build_actors();
}

void Game::resize(float scale, float pixels_w, float pixels_h, bool alt_font, VkExtent2D world_size) {
    if (!font_ || scale != scale_ || alt_font != alt_font_) {
        font_ = std::make_unique<Font>(
            renderer_, game_ + (alt_font ? "Assets/Themes/unifont-16.0.01.otf" : "Assets/Themes/accid___.ttf"), 30, 0,
            scale);
        alt_font_ = alt_font;
    }
    scale_ = scale;
    width_ = pixels_w / scale;
    height_ = pixels_h / scale;
    world_size_ = world_size;
    if (active_) renderer_.resize_world(world_size);
}

void Game::notify(const std::string& s) {
    // panel_red.tres: what the original sends as type 1
    constexpr const char* kBad[]{"invalid prop placement", "only one of this", "prop limit", "cannot be spawned",
        "no props to", "clearing prop", "must make at least", "Cannot send letters", "NOT a valid fish",
        "drawing zone", "inventory full", "isnt yours", "buddy is empty", "too many deaths", "returning to spawn",
        "used extra bait", "didnt win", "already carrying", "favorite item", "your letter was denied",
        "couldn't fit letter", "doesn't seem to want", "Not enough", "not enough"};
    const bool bad = std::any_of(std::begin(kBad), std::end(kBad), [&](const char* k) { return s.find(k) != std::string::npos; });
    notes_.push_back({s, Hud::kNoteTime, bad});
    if (notes_.size() > 5) notes_.erase(notes_.begin());
    audio_.play(sounds_[sfxNotify], -4, Audio::kSfx);  // every note dings, like the orignal
}

void Game::step() {
    // a buddy's fish is held up with no rod out
    if (state_ != State::Walking && !rod_out_ && !showcase_) end_fishing();
    backpack_->step();
    move();
    fish();
    clicked_ = released_ = false;
    step_world();
    step_torch();
    step_lantern();
    step_detector();
    step_ticket();
    if (++chalk_wait_ >= 600) chalk_wait_ = 0, keep_chalk();  // every ten seconds
    step_buddies();
    // player.gd animation_data.player_scale
    input_.size += (size_goal_ - input_.size) * 0.06f;
    if (std::abs(input_.size - size_goal_) < 0.001f) input_.size = size_goal_;
    if (drinking_ > 0 && --drinking_ == 0) remove_one(drinking_ref_), saves_.quick_save();
    if (brew_.boost > 0 && --brew_.boost == 0) brew_.speed = 1;
    if (brew_.catching > 0 && --brew_.catching == 0)
        brew_.chance = brew_.reel = brew_.xp = 1, brew_.gold_lo = brew_.gold_hi = brew_.gold_part = 0;
    if (brew_.bounce > 0 && --brew_.bounce == 0) brew_.jump = brew_.dive = 1;
    if (brew_.drunk > 0) --brew_.drunk;
    if (emote_frames_ > 0 && --emote_frames_ == 0) input_.emote.clear();
    watch_rank();
    if (equip_timer_ > 0 && --equip_timer_ == 0) {
        held_ref_ = next_ref_;
        rod_out_ = item_id(held_ref_).rfind("fishing_rod", 0) == 0;
    }
    footsteps();
    bushes();
    // _update_held_item: how far back a big one bends whoever holds it
    auto lean = [&](const Carried& c) {
        const auto item = saves_.game().items.find(c.id);
        if (item == saves_.game().items.end() || !item->second.uses_size) return 0.0f;
        const float scale = c.size * (0.07f - std::clamp(c.size * 0.01f, 0.01f, 0.061f));
        return std::clamp(scale * scale, 0.0f, 55.0f);
    };
    input_.lean = lean(carried_picture());
    for (auto& [id, r] : others_) r.input.lean = lean(r.carried);
    skate_noises();
    // small_splash is synced too: seen on anyone's bobber while it fights
    if (frame_count_ % 15 == 0)
        for (const auto& [id, r] : others_)
            if (r.placed && r.zone == zone_ && r.tackle.bobber && r.input.emote == "rod_struggle" && !blocked_ids_.count(id))
                burst(Burst::SmallSplash, r.tackle.bobber_at);
    step_puffs();
    if (item_cooldown_ > 0) --item_cooldown_;
    if (guitar_->is_open()) {
        guitar_->step();
        walk_ = {};
        keys_.clear();
        for (int n = guitar_->strummed(); n > 0; --n) {
            anim_.land = std::clamp(anim_.land + 0.06f, 0.0f, 0.3f);
            input_.face = "strum", face_frames_ = 144;
            if (std::uniform_real_distribution<float>(0, 1)(random_) < 0.05f) note(body_.position, yaw_), ++strums_;
        }
    }
    // each letter of a bubble is spoken as it appears (voice_bank NewVoice)
    for (const auto& [who, letter] : speech_->step()) {
        const Variant* pitch = saves_.player().find("voice_pitch");
        float at = 1.5f;
        Vec3 from = body_.position;
        if (who != 0) {
            const auto it = others_.find(who);
            if (it == others_.end() || it->second.zone != zone_) continue;
            from = it->second.position;
        } else if (pitch) {
            at = float(pitch->as_real());
        }
        // voice_audio.tscn, heard from the camera: unit_db 0.3, unit_size 2.4
        const float far = std::max(length(from - eye_), 0.1f);
        if (far >= 70) continue;
        const float db = std::min(-13.0f, 0.3f + 20 * std::log10(2.4f / far));
        audio_.say(voice_[std::size_t(letter - 'A')], std::pow(10.0f, db / 20) * (1 - far / 70),
                   std::clamp(at, 0.5f, 2.0f), Audio::kMaster, 5000, who ? pan(from) : 0.0f);
    }
    step_voice();
    input_.talk = speech_->mouth(0);
    for (auto& [id, r] : others_) r.input.talk = speech_->mouth(id);
    // PlayerData's arm_value for whatever each one holds
    auto carried = [&](const std::string& id) {
        const auto found = saves_.game().items.find(id);
        return found == saves_.game().items.end() ? 0.0f : found->second.arm_value;
    };
    input_.arm = carried(held_ref_ != 0 ? item_id(held_ref_) : std::string());
    // _obtain_item: the catch is what is in hand, not the rod
    if (state_ == State::Obtain || state_ == State::Show || state_ == State::Stow) {
        input_.arm = holding_catch() ? carried(catch_.id) : 0.0f;
        input_.holding_rod = false;
    }
    for (auto& [id, r] : others_)
        r.input.arm = carried(r.carried.id.empty() ? r.tackle.held : r.carried.id);
    // lit while typing, and while the mouse is over it
    if (!hidden_ && !paused_ && !in_menu() && !wants_mouse_capture() &&
        hud_->chat_mouse(mouse_x_ / scale_, mouse_y_ / scale_, width_, height_))
        audio_.play(sounds_[sfxSwish], -8);
    if ((typing_ || hud_->over_chat(mouse_x_ / scale_, mouse_y_ / scale_, width_, height_)) && chat_timer_ < 30)
        chat_timer_ = 30;
    if (chat_timer_ > 0) --chat_timer_;
    chat_alpha_ += (std::max(0.4f, chat_timer_ > 0 ? 1.0f : 0.0f) - chat_alpha_) * 0.3f;
    panel_alpha_ += ((chat_timer_ > 0 ? 1.0f : 0.0f) - panel_alpha_) * 0.3f;
    wheel_fade_ += ((wheel_ ? 1.0f : 0.0f) - wheel_fade_) * 0.4f;
    if (face_frames_ > 0 && --face_frames_ == 0) input_.face.clear();
    flop(flop_, carried_picture());
    for (auto& [id, r] : others_) flop(r.flop, r.carried);
    step_showcase();
    music_check();
    // the quality particles of whatever is in a hand (player.tscn, under the held sprite)
    auto sparkle = [&](const Carried& c, Vec3 hand, float yaw, int phase) {
        if (c.id.empty() || c.quality <= 0 || c.quality > 5) return;
        constexpr int kAmount[]{6, 10, 14, 16, 16}, kPicture[]{23, 23, 23, 24, 25};
        if ((frame_count_ + phase) % (240 / kAmount[c.quality - 1]) != 0) return;
        const auto found = saves_.game().items.find(c.id);
        if (found == saves_.game().items.end()) return;
        const float scale = found->second.uses_size ? c.size * (0.07f - std::clamp(c.size * 0.01f, 0.01f, 0.061f)) : 1.0f;
        auto roll = [&] { return std::uniform_real_distribution<float>(-1, 1)(random_); };
        const Vec3 off = Xform::yaw(yaw, {0, 0, 0}).turn({roll() * 0.8f, roll() * 0.5f, roll() * 0.15f});
        Vec3 way{roll(), roll(), roll()};
        way = way * (1 / std::max(length(way), 0.01f));
        const float speed = 0.04f * (1 - 0.7f * (roll() + 1) / 2);
        const Vec3 centre = hand + Vec3{0, 0.1f + std::clamp(scale * scale * 0.08f, 0.0f, 0.36f), 0};
        moods_.push_back({centre + off * scale, way * (speed * scale), 0, 4, 0.04f * scale, kPicture[c.quality - 1], 11});
    };
    if (characters_) sparkle(carried_picture(), characters_->hand(anim_, input_, body_.position, yaw_), yaw_, 0);
    for (const auto& [id, r] : others_)
        if (characters_ && r.placed && r.zone == zone_)
            sparkle(r.carried, characters_->hand(r.anim, r.input, r.position, r.yaw), r.yaw, 7);
    // tool_guitar_gold.tscn "radiant": 18 sparkles over 4 s about the guitar, left behind as it goes
    auto radiant = [&](const std::string& held, const Animator& anim, const AnimInput& input, Vec3 at, float yaw) {
        if (held != "guitar_gold" || !characters_ || frame_count_ % 13 != 0) return;
        auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
        const Xform grip = characters_->held_grip(anim, input, at, yaw);
        const Vec3 from = grip(Vec3{-0.128f + roll(-0.42f, 0.42f), 0.044f + roll(-0.22f, 0.22f),
                                    0.038f + roll(-0.82f, 0.82f)});
        const float up = roll(-1, 1), turn = roll(0, 6.2831853f), flat = std::sqrt(1 - up * up);
        moods_.push_back({from, Vec3{flat * std::cos(turn), up, flat * std::sin(turn)} * (0.04f * roll(0.3f, 1)), 0,
                          4, 0.04f, 1, 11});
    };
    radiant(tackle_.held, anim_, input_, body_.position, yaw_);
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && !blocked_ids_.count(id))
            radiant(r.tackle.held, r.anim, r.input, r.position, r.yaw);
    // drunk_particles (three over 2.8 s) and the blush, past the first step
    input_.blush = drunk_tier() > 1;
    auto bubbles = [&](Vec3 from) {
        if (frame_count_ % 56 != 0) return;
        auto roll = [&] { return std::uniform_real_distribution<float>(-1, 1)(random_); };
        Vec3 off{roll(), roll(), roll()};
        while (length(off) > 1) off = {roll(), roll(), roll()};
        moods_.push_back({from + Vec3{0, -0.183f, 0} + off * 0.75f, {}, 0, 2.8f, 1, 22, 10});
    };
    if (input_.blush) bubbles(body_.position);
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_ && r.input.blush) bubbles(r.position);
    prop_y_ += ((prop_menu_ ? 184.0f : 600.0f) - prop_y_) * 0.15f;
    std::erase_if(props_, [&](Placed& p) {
        ++p.age;
        if (p.decay == 0 || --p.decay > 0) return false;
        leave_prop(p);
        return true;
    });
    for (auto& [who, list] : their_props_)
        for (Placed& p : list) ++p.age;
    std::erase_if(leaving_, [](Placed& p) { return ++p.age >= 15; });
    stand_props();
    step_prop_noise();
    trinkets(appearance().accessory, body_.position);
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_) trinkets(r.look.accessory, r.position);
    // AnimatedTexture: evrey pic of it moves together
    for (const auto& [id, item] : saves_.game().items)
        if (!item.frames.empty())
            item.icon = item.frames[std::size_t(anim_.clock * item.fps) % item.frames.size()];
    if (meow_in_ > 0) {
        if (stuck_ != "emote_bark") meow_in_ = 0;  // cut short
        else if (--meow_in_ == 0) utter(voice_kind());
    }
    if (input_.moving != 0 || jump_) input_.sitting = false;
    // the slide swells and rises with its speed, and fades rather than cuts
    {   // void_zone.tscn: unit 50 at 12 dB, no louder than 5, gone by 70
        const Vec3 middle{-295.243f, 4.438f, -399.407f};
        const float far = std::max(length(eye_ - middle), 0.1f), left = 1 - far / 70;
        audio_.loop(void_sound_, std::min(5.0f, 12 + 20 * std::log10(50 / far)) + 20 * std::log10(std::max(left, 0.001f)),
                    zone_ == "void_zone" && left > 0, 1, Audio::kSfx, pan(middle));
    }
    audio_.loop(slide_sound_, heard(12, 1), diving_ && body_.on_floor && !paused_);
    if (const int cue = bait_->step()) sound(cue > 0 ? sfxBoxOpen : sfxBoxClose, 0);
    input_.busy = (paused_ || in_menu() || typing_ || shop_->is_open() || prop_menu_) && state_ == State::Walking;
    input_.slope_x = input_.slope_z = 0;
    if (body_.on_floor) level_.slope(body_.position - Vec3{0, kFeet, 0}, input_.slope_x, input_.slope_z);
    anim_.step(input_);
    preview_anim_.step({});  // cosmetic_menu's own player only ever stands
    if (state_ != State::Reeling) reel_screen_->step(nullptr, false, false);
    if (paused_) pause_->step();
    shop_->step();
    hud_->step(!prompt().empty());
    film();
    for (auto& [id, r] : others_) {
        const Vec3 was = r.position;
        r.position = r.position + (r.target - r.position) * 0.25f;
        r.velocity = (r.position - was) * 60.0f;
        r.yaw = lerp_angle(r.yaw, r.target_yaw, 0.25f);
        r.tackle.bobber_at = r.tackle.bobber_at + (r.bobber_target - r.tackle.bobber_at) * 0.4f;
        r.input.slope_x = r.input.slope_z = 0;
        float under = 0;
        const Vec3 feet = r.position - Vec3{0, kFeet, 0};
        if (level_.floor_below(feet.x, feet.z, feet.y + 0.3f, under) && std::abs(under - feet.y) < 0.15f)
            level_.slope(feet, r.input.slope_x, r.input.slope_z);
        r.input.size += (r.size - r.input.size) * 0.06f;
        r.input.look += (r.pitch - r.input.look) * 0.2f;
        r.input.neck = r.input.neck + (r.neck - r.input.neck) * 0.2f;
        r.input.hips = r.input.hips + (r.hips - r.input.hips) * 0.2f;
        r.anim.step(r.input);
        r.pose.since += kStep;
        if (r.pose.air >= 0) r.pose.air += kStep;
        if (r.board >= 0) skate_ease(r.pose);
    }
    arm_ += (zoom_ - arm_) * 0.4f;
    const bool charging = state_ == State::Walking || state_ == State::Charging;
    const float push = zoom_ > 0.5f && !charging ? -0.3f * cast_reach_ : 0.0f;
    push_ += (push - push_) * 0.2f;
    const bool fast = sprinting() && length(walk_) > 0.1f;
    fov_ += ((fast ? 52.0f : 50.0f) + (brew_.boost > 0 ? 2 * brew_.speed : 0) + (launched_ ? 10 : 0) - fov_) * 0.2f;
}

void Game::tell_wallet() {
    wallet_wait_ = 60;
    sweep_tickets(true);
    session_.send_wallet(saves_.player());
}

void Game::update(float dt, float mouse_x, float mouse_y, bool blocked) {
    frame_ms_[std::size_t(frame_at_++ % int(frame_ms_.size()))] = dt * 1000;
    if (mods_ && active_) mods_->update(dt);
    if (!active_) return;
    mouse_x_ = mouse_x;
    mouse_y_ = mouse_y;
    blocked_ = blocked;
    doors_.update(dt);
    if (!doors_.busy()) surfaced_ = false;
    if (doors_.busy() && !surfaced_) keys_.clear(), primary_ = secondary_ = clicked_ = jump_ = false;
    if (blocked) keys_.clear(), primary_ = secondary_ = mouse_look_ = clicked_ = false;
    captured_ = wants_mouse_capture();
    for (accumulator_ += dt; accumulator_ >= kStep; accumulator_ -= kStep) step();
    for (Note& n : notes_) n.life -= dt;
    std::erase_if(notes_, [](const Note& n) { return n.life <= 0; });
    // 128 to a channel
    for (const bool local : {false, true}) {
        auto held = std::count_if(chat_.begin(), chat_.end(), [&](const ChatLine& l) { return l.local == local; });
        for (auto it = chat_.begin(); held > 128; --held)
            it = chat_.erase(std::find_if(it, chat_.end(), [&](const ChatLine& l) { return l.local == local; }));
    }
    if ((send_timer_ += dt) >= 0.05f) {
        send_timer_ = 0;
        Variant state = Variant::dictionary(
            {{"p", Variant::vector3(body_.position.x, body_.position.y, body_.position.z)},
             {"y", double(yaw_)}, {"z", zone_}, {"m", input_.moving}, {"v", input_.diving},
             {"e", input_.emote}, {"f", input_.full}, {"r", tackle_.rod}, {"wa", input_.wagging}, {"lk", double(first_person() ? camera_pitch_ : 0.0f)}, {"nk", Variant::vector3(input_.neck.x, input_.neck.y, input_.neck.z)}, {"hp", Variant::vector3(input_.hips.x, input_.hips.y, input_.hips.z)}, {"ru", rank_ups_}, {"rk", ranked_}, {"sk", skate_.board + 1}, {"sa", skate_.count * 16 + int(skate_.pose.move)},
             {"sf", int(skate_.pose.air >= 0)}, {"st", double(skate_.pose.teeter)}, {"sl", double(skate_.pose.lean)},
             {"sp", double(skate_.pose.push)}, {"sq", double(skate_.pose.squash)}, {"g", double(tackle_.bend)},
             {"s", double(tackle_.line_drop)}, {"x", input_.sitting}, {"t", input_.busy}, {"c", input_.face}, {"h", tackle_.held}, {"k", punches_}, {"du", dusts_}, {"dl", thuds_}, {"ng", options_.choice[kPunchable] != 0}, {"rf", input_.hurry}, {"w", tackle_.ripple},
             {"q", Variant::vector3(wiped_.x, wiped_.y, wiped_.z)},
             {"vn", uttered_}, {"vk", utterance_},
             {"hi", carried_picture().id}, {"hs", double(carried_picture().size)}, {"hq", carried_picture().quality},
             {"nn", strums_}, {"gn", guitar_->played()}, {"gp", guitar_->recent()}, {"dt", drunk_tier()}, {"lt", torch_lit_}, {"sz", double(size_goal_)}, {"ln", lantern_carried()}, {"cp", double(lantern_carried() ? lantern_power(held_ref_) : 0.0f)}, {"tp", double(torch_lit_ ? torch_power() : 0.0f)}, {"bp", beeps_}, {"bq", double(beep_pitch_)},
             // how fast this one talks, for the others' bubbles and voices
             {"vs", saves_.player().find("voice_speed") ? saves_.player().find("voice_speed")->as_real(5) : 5.0}});
        if (session_.hosting() && session_.connected()) session_.publish_world(field_.pack());
        for (const Placed& p : props_)
            if (p.zone == zone_ && p.code.rfind("lantern", 0) == 0) {
                state.set("lp", Variant::vector3(p.at.x, p.at.y, p.at.z));
                state.set("lo", Variant(double(lantern_level(p.ref))));
                state.set("lw", Variant(double(lantern_power(p.ref))));
                break;
            }
        if (tackle_.bobber)
            state.set("b", Variant::vector3(tackle_.bobber_at.x, tackle_.bobber_at.y, tackle_.bobber_at.z));
        if (dress_timer_ > 0 && --dress_timer_ == 0) {
            dress_timer_ = 40;  // and again now and then, for late arrivals
            if (const Variant* worn = saves_.player().find("cosmetics_equipped")) state.set("o", *worn);
        }
        session_.send_state(state);
    }
    if ((save_timer_ += dt) >= 60) {
        save_timer_ = 0;
        top_up_quests(saves_.player());  // a new day brings new dailies
        saves_.quick_save();
    }
    // these sit inside a big near black ball (MeshInstance7), a short view distance must not fog it
    const bool walled = zone_ == "hub_building_zone" || zone_ == "aquarium_zone" || zone_ == "void_zone" ||
                        zone_ == "tent_zone";
    if (walled && !in_rain()) rain_mix_ = 0;  // nor the rain they just came in from
    renderer_.set_weather(rain_mix_, hour(), walled ? 125.0f : options_.fog_begin(), walled ? 500.0f : options_.fog_end());
    renderer_.set_lights(lamps());
    place_camera();
    build_actors();
}

}  // namespace chicago
