// casting, bites, reeling and the catch
#include "game/game_internal.hpp"
#include "hud/shop_data.hpp"

namespace chicago {

// the bobber's arc out and its little bounces, then the hop back
void Game::fly_bobber() {
    const float t = float(++flight_) * kStep;
    if (state_ == State::Cast || state_ == State::Waiting) {
        const float d = thrown_, start = body_.position.y;
        const float height = d * 0.4f + std::max(0.0f, body_.position.y - bobber_.y - 0.75f);
        const float wait = 0.4f;
        const struct { float to, time; bool out; } legs[]{
            {bobber_.y + height, d * 0.05f, true},        {bobber_.y - height * 0.2f, d * 0.05f, false},
            {bobber_.y + height * 0.1f, d * 0.05f, true}, {bobber_.y - height * 0.05f, d * 0.1f, false},
            {bobber_.y, d * 0.1f, true}};
        float left = t - wait, y = start;
        int leg = 0;
        for (; leg < 5 && left > 0; ++leg) {
            const float u = std::min(left / legs[leg].time, 1.0f);
            y += (legs[leg].to - y) * (legs[leg].out ? sine_out(u) : sine_in(u));
            left -= legs[leg].time;
        }
        if (leg >= 3 && !splashed_ && bobber_in_water_) splashed_ = true, sound(sfxSplash, -24), burst(Burst::Splash, bobber_);
        // Across: it overshoots short of the mark and settles
        const Vec3 behind{std::sin(yaw_), 0, std::cos(yaw_)};
        const struct { Vec3 to; float time; } runs[]{
            {bobber_ + behind * 0.5f, d * 0.1f}, {bobber_ + behind * 0.2f, d * 0.15f}, {bobber_, d * 0.1f}};
        Vec3 flat = from_;
        left = t - wait;
        for (const auto& run : runs) {
            if (left <= 0) break;
            const float u = std::min(left / run.time, 1.0f);
            flat = flat + (run.to - flat) * (1 - (1 - u) * (1 - u) * (1 - u) * (1 - u));
            left -= run.time;
        }
        tackle_.bobber_at = {flat.x, y, flat.z};
    } else if (state_ == State::Retract || state_ == State::Caught) {
        const float left = std::max(t - 0.4f, 0.0f), home = body_.position.y;
        if (left > 0 && !splashed_ && bobber_in_water_) splashed_ = true, sound(sfxSplashSmall, -20), burst(Burst::SmallSplash, bobber_);
        float y = from_.y + (home + 2 - from_.y) * sine_out(std::min(left / 0.3f, 1.0f));
        if (left > 0.3f) y = home + 2 - 2 * sine_in(std::min((left - 0.3f) / 0.3f, 1.0f));
        const float u = std::min(left / 0.6f, 1.0f);
        tackle_.bobber_at = {from_.x + (body_.position.x - from_.x) * u, y,
                             from_.z + (body_.position.z - from_.z) * u};
    }
}

float Game::reel_speed() const {
    constexpr float kSpeed[]{0, 0.1f, 0.24f, 0.4f, 0.7f, 1};
    const Variant* v = saves_.player().find("rod_speed");
    float speed = kSpeed[std::clamp<std::int64_t>(v ? v->as_int() : 0, 0, 5)];
    // fishing3.gd: (reel_mult + speed), quick jig on top of that, then reel_mult again
    float mult = brew_.reel + speed;
    if (lure_ == "quick") mult *= 1.25f;
    return mult * brew_.reel - 1;
}

void Game::end_fishing() {
    showcase_ = false;
    state_ = State::Walking;
    reel_.reset();
    hold_ = timer_ = recent_reel_ = 0;
    input_.emote.clear();
    tackle_.bobber = false;
    tackle_.bend = 0;
}

void Game::cast() {
    // whats on the line is whatever was picked when it went out
    const Rig picked = picked_rig();
    cast_bait_ = picked.bait, cast_lure_ = picked.lure;
    cast_reach_ = std::clamp(float(hold_) * 0.06f, 1.5f, 9.0f);
    bobber_ = body_.position + Vec3{-std::sin(yaw_), 0, -std::cos(yaw_)} * cast_reach_;
    // the preview ray of player.gd: straight down from 10 m above
    const float from = body_.position.y + 10;
    float ground = body_.position.y - kFeet, surface = 0;
    level_.floor_below(bobber_.x, bobber_.z, from, ground);
    bobber_in_water_ = level_.casts_into(bobber_.x, bobber_.z, from, surface);
    // the bobber ends a quarter metre under what the ray hit
    bobber_.y = bobber_in_water_ ? surface - 0.25f : ground;
    area_ = nullptr;
    for (const FishArea& a : level_.fishing)
        if (a.box.contains(bobber_)) area_ = &a;
    state_ = State::Cast;
    timer_ = 75;  // rod_cast, 1.25 s
    flight_ = 0;
    thrown_ = cast_reach_;
    splashed_ = false;
    from_ = body_.position;
    input_.emote.clear();
    play("rod_cast", true);
    sound(sfxWoosh, -12);
    tackle_.bobber_at = body_.position;
}

Rig Game::rig() const {
    Rig r = picked_rig();
    r.phase = day_phase(day_ticks());
    if (state_ == State::Cast || state_ == State::Waiting || state_ == State::Bite || state_ == State::Reeling)
        r.bait = cast_bait_, r.lure = cast_lure_;
    return r;
}

Rig Game::picked_rig() const {
    Rig r;
    const Variant* selected = saves_.player().find("bait_selected");
    r.bait = selected ? selected->as_string() : "";
    const Variant* stock = saves_.player().find("bait_inv");
    const Variant* left = stock ? stock->find(r.bait) : nullptr;
    if (!left || left->as_int() <= 0) r.bait.clear();
    const Variant* lure = saves_.player().find("lure_selected");
    r.lure = lure_effect(lure ? lure->as_string() : "");
    const Variant* rod = saves_.player().find("rod_chance");
    r.rod_chance = rod ? int(std::clamp<std::int64_t>(rod->as_int(), 0, 5)) : 0;
    const Variant* lucky = saves_.player().find("rod_luck");
    r.rod_luck = lucky ? int(std::clamp<std::int64_t>(lucky->as_int(), 0, 5)) : 0;
    r.brew = brew_.chance;
    r.reeling = recent_reel_ > 0;
    return r;
}

// smth bit, the dice are already rolled
void Game::hooked(const Bite& bite) {
    if (state_ != State::Waiting) return;
    bite_ = bite;
    catch_ = bite.fish;
    failed_casts_ = 0;
    lure_ = rig().lure;
    if (options_.choice[kCatchBell]) sound(sfxBell, -16);
    if (bite.baits == 0) notify("The Efficient Lure saved your bait!");
    for (int i = 0; i < bite.baits; ++i) use_bait(saves_.player(), cast_bait_);
    if (bite.baits == 2) notify("Your lure used extra bait...");
    if (bite.baits == 3) notify("Your golden lure used extra bait...");
    if (const Spot* spot = spot_at(bobber_)) wipe(spot->at);
    state_ = State::Bite, timer_ = 60;
    reel_pitch_ = std::clamp(1 + reel_speed(), 1.0f, 2.2f);  // a faster rod whirrs faster
    if (backpack_->is_open()) close_backpack();
    play("rod_struggle", true);
}

// challenge_star.gd _on_challenge_star_pressed
void Game::pop_star(float x, float y) {
    if (!reel_) return;
    const int id = reel_screen_->star_at(x, y, touch_ ? 1.35f : 1.0f);
    if (id < 0 || !reel_->pop(id)) return;
    const int worth = reel_screen_->popped(id);
    Variant& player = saves_.player();
    const Variant* money = player.find("money");
    player.set("money", Variant(std::int64_t((money ? money->as_int() : 0) + worth)));
    notify("Got $" + std::to_string(worth) + "!");
    session_.send_star(id);  // ahead of the wallet, so the money adds up
}

// keeps the host up to date about our bobber
void Game::tell_line() {
    if (!remote()) {
        line_out_ = false;
        return;
    }
    if (state_ != State::Waiting) {
        if (state_ == State::Bite || state_ == State::Reeling) return;  // still out, the fights on it
        if (line_out_) session_.send_line(Variant::dictionary({}));
        line_out_ = false;
        return;
    }
    const Rig r = rig();
    if (line_out_ && r.reeling == line_reeling_ && ++line_timer_ < 30) return;
    line_out_ = true, line_reeling_ = r.reeling, line_timer_ = 0;
    session_.send_line(Variant::dictionary({{"a", Variant::vector3(bobber_.x, bobber_.y, bobber_.z)},
                                            {"b", r.bait}, {"l", r.lure}, {"r", std::int64_t(r.rod_chance)}, {"u", std::int64_t(r.rod_luck)},
                                            {"c", double(r.brew)}, {"h", std::int64_t(r.reeling)}}));
}

void Game::fish() {
    const auto retract = [&] {
        state_ = State::Retract, timer_ = 60;  // rod_retract, 1 s
        flight_ = 0;
        splashed_ = false;
        from_ = tackle_.bobber_at;
        play("rod_retract", true);
    };
    if (recent_reel_ > 0) --recent_reel_;
    if (story_dead_ > 0) --story_dead_;
    if (refused_wait_ > 0) --refused_wait_;
    if (--wallet_wait_ <= 0) tell_wallet();
    // dialogue.gd fades the box by a fifth of the way each frame
    story_alpha_ += ((state_ == State::Show ? 1.0f : 0.0f) - story_alpha_) * 0.2f;
    // flung off (a super boxing glove will): the line comes in. a cast only goes 9
    if ((state_ == State::Cast || state_ == State::Waiting || state_ == State::Bite || state_ == State::Reeling) &&
        std::hypot(body_.position.x - bobber_.x, body_.position.z - bobber_.z) > 12) {
        reel_.reset();
        notify("you got too far from your line");
        retract();
    }
    switch (state_) {
    case State::Walking:
        if (clicked_ && !equip_timer_ && !rod_out_ && held_ref_ != 0 && !in_menu()) use_tool(item_id(held_ref_));
        if (clicked_ && !equip_timer_ && rod_out_ && !in_menu()) {  // mid air is fine, mushrooms
            state_ = State::Charging, hold_ = 0;
            input_.emote.clear();
            play("rod_wind", false);
        }
        break;
    case State::Charging:
        ++hold_;
        if (released_ || !primary_) cast();
        break;
    case State::Cast:
        fly_bobber();
        if (--timer_ > 0) break;
        if (!bobber_in_water_) {
            retract();
        } else {
            state_ = State::Waiting, timer_ = 120 + int(random_() % 60);
            play("rod_idle", true);
        }
        break;
    case State::Waiting: {
        if (airborne()) fly_bobber();  // a long throw outlasts the rod's swing
        // holding reels the line in
        if (primary_) {
            cast_reach_ -= sprinting() ? 0.04f : 0.01f;
            bobber_.x = body_.position.x - std::sin(yaw_) * cast_reach_;
            bobber_.z = body_.position.z - std::cos(yaw_) * cast_reach_;
            recent_reel_ = 15;
            play("rod_reel", true);
            input_.hurry = sprinting();
            // fishing_update: a ray from ten up has to meet watter first, not the bank over it
            float surface = 0;
            const bool wet = level_.casts_into(bobber_.x, bobber_.z, body_.position.y + 10, surface);
            if (cast_reach_ < 1.5f || !wet) {
                retract();
                break;
            }
        } else {
            play("rod_idle", true);
        }
        if (--timer_ > 0) break;
        timer_ = 120 + int(random_() % 60);
        const Variant* selected = saves_.player().find("bait_selected");
        const std::string bait = selected ? selected->as_string() : "";
        const Variant* stock = saves_.player().find("bait_inv");
        const Variant* left = stock ? stock->find(bait) : nullptr;
        if (bait.empty() || !left || left->as_int() <= 0) {
            notify("You've got no bait attached! You won't catch any fish like that...");
            break;
        }
        if (remote()) break;  // the host rolls it and tells us
        Bite bite;
        if (roll_bite(saves_.game(), rig(), level_, bobber_, body_.position,
                      spots_in(spots_, zone_), failed_casts_, random_, bite))
            hooked(bite);
        break;
    }
    case State::Bite:
        if (--timer_ > 0) break;
        if (typing_) {
            if (timer_ < -30 * 60) retract(), state_ = State::Retract, timer_ = 60;
            break;
        }
        {
            // the rod's upgrades (player.gd _update_rod_stats)
            constexpr int kDamage[]{1, 3, 10, 20, 35, 50, 70, 90, 125};
            const Variant* power = saves_.player().find("rod_power");
            int damage = kDamage[std::clamp<std::int64_t>(power ? power->as_int() : 0, 0, 8)];
            if (lure_ == "quick") damage = int(std::ceil(float(damage) * 1.25f));
            const float speed = reel_speed();
            reel_.emplace(catch_.difficulty, damage, random_, speed, lure_ == "patient");
            reel_->set_autoclick(options_.choice[kAutoclick] == 1);
            if (lure_ == "challenge") reel_->challenge(remote() ? bite_.stars : std::uint32_t(random_()));
        }
        state_ = State::Reeling;
        reel_screen_->start(catch_.quality, star_worth(saves_.game(), catch_.id, catch_.quality));
        break;
    case State::Reeling: {
        // fishing3.gd _yank and _reached_end
        if (!reel_->over()) {
            if (typing_) break;  // the line waits for you to finish
            reel_->step(primary_, clicked_);
            reel_screen_->step(&*reel_, primary_, clicked_);  // and makes its sounds
            // the screen takes half a second to close and a half more goes by before the line comes
            // in
            if (reel_->over()) timer_ = reel_->won() ? 60 : 108;
            break;
        }
        reel_screen_->step(&*reel_, false, false);
        if (--timer_ > 0) break;
        won_ = reel_->won();
        retract();
        state_ = State::Caught;
        reel_.reset();
        break;
    }
    case State::Retract:
        fly_bobber();
        if (--timer_ <= 0) end_fishing();
        break;
    case State::Caught: {
        fly_bobber();
        if (--timer_ > 0) break;
        if (!won_) {
            end_fishing();
            break;
        }
        // into the bag, then held up to look at (_obtain_item)
        int catches = 1;
        if (bite_.twice) catches = 2, notify("Your Double Hook doubled the fish!");
        if (bite_.bag > 0) {
            // goes in before the fish, so the fish is still the newest thing
            add_item(saves_.player(), saves_.game(), "luck_moneybag");
            if (Variant* inventory = saves_.player().find("inventory"); inventory && !inventory->items().empty()) {
                inventory->items().back().set("size", Variant(double(bite_.bag)));
                inventory->items().back().set("quality", Variant(std::int64_t(bite_.bag_quality)));
            }
            notify("How lucky! You found a bonus Coin Bag aswell!");
        }
        catch_.xp = int(std::ceil(float(catch_.xp) * brew_.xp));
        // quality Notifications: the journal not having this creature at this quality yet is what
        // makes it a first
        const auto kind = saves_.game().items.find(catch_.id);
        const auto journalled = [&] {
            if (kind == saves_.game().items.end()) return true;
            const Variant* journal = saves_.player().find("journal");
            const Variant* table = journal ? journal->find(kind->second.loot_table) : nullptr;
            const Variant* entry = table ? table->find(catch_.id) : nullptr;
            const Variant* seen = entry ? entry->find("quality") : nullptr;
            return seen && std::any_of(seen->items().begin(), seen->items().end(),
                                       [&](const Variant& q) { return q.as_int(-1) == catch_.quality; });
        };
        const bool known = journalled();
        for (int i = 0; i < catches; ++i)
            for (const std::string& title : keep_catch(saves_.player(), saves_.game(), catch_, random_))
                notify("quest '" + title + "' complete! check the questboard for rewards");
        if (!known && journalled()) {
            const std::string grade = catch_.quality ? kQualityNames[catch_.quality] : "Normal ";  // each ends in a space
            notify("first " + grade + kind->second.name + "! added to your journal");
        }
        for (int i = 0; i < catches; ++i) {
            if (hour().night[1] < 0.5f) quests("catch_night");
            if (torch_lit_ || lantern_carried() ||
                std::any_of(props_.begin(), props_.end(), [&](const Placed& p) {
                    return p.zone == zone_ && p.code == "lantern" && length(p.at - body_.position) < 8;
                }))
                if (hour().night[1] < 0.5f) quests("catch_lamp");  // lamplight counts after dark
        }
        if (lure_ == "lucky") {
            Variant& player = saves_.player();
            const int worth = item_worth(saves_.game(), player.find("inventory")->items().back());
            const std::int64_t gold = std::max<std::int64_t>(
                1, std::int64_t(std::ceil(double(worth) * (0.01 + 0.09 * double(bite_.lucky)))));
            const Variant* money = player.find("money");
            player.set("money", Variant(std::int64_t((money ? money->as_int() : 0) + gold)));
            notify("Your Lucky Lure got you $" + std::to_string(gold) + "!");
        }
        // catcher's Luck
        if (brew_.gold_hi > 0 || brew_.gold_part > 0) {
            Variant& player = saves_.player();
            const int worth = item_worth(saves_.game(), player.find("inventory")->items().back());
            const float part = float(worth) * (0.1f + (brew_.gold_part - 0.1f) * bite_.luck);
            const std::int64_t gold = std::max<std::int64_t>(
                1, std::int64_t(std::ceil(brew_.gold_hi > 0 ? brew_.gold_lo + (brew_.gold_hi - brew_.gold_lo) * bite_.luck : part)));
            const Variant* money = player.find("money");
            player.set("money", Variant(std::int64_t((money ? money->as_int() : 0) + gold)));
            notify(std::string(brew_.gold_hi > 0 ? "Your Catcher's Luck" : "Your Catcher's Luck Ultra") + " got you $" +
                   std::to_string(gold) + "!");
        }
        if (bite_.cloud && my_cloud_ == 0) {
            my_cloud_ = 3200;  // raincloud_tiny.tscn decay_timer
            // the host puts it up so everyone gets the rain
            if (remote()) session_.send_roll(Variant::dictionary({{"k", "cloud"}}));
            else spawn(SpotKind::TinyCloud, body_.position + Vec3{0, 4.5f, 0}, 0, zone_);
            notify("You've summoned a raincloud!");
        }
        saves_.quick_save();
        tackle_.bobber = false;
        old_yaw_ = yaw_;
        state_ = State::Obtain, timer_ = 18;  // dialogue.gd shows after 0.3 s
        input_.emote.clear();
        play("equip", false);
        audio_.play(sounds_[sfxStrum], -4, Audio::kSfx);
        break;
    }
    case State::Obtain: {
        if (--timer_ > 0) break;
        const auto found = saves_.game().items.find(catch_.id);
        if (found == saves_.game().items.end()) {
            end_fishing();
            break;
        }
        char size[32];
        std::snprintf(size, sizeof size, "%g", std::round(double(catch_.size) * 100) / 100);
        bool fresh = false;
        if (const Variant* journal = saves_.player().find("journal"))
            if (const Variant* table = journal->find(found->second.loot_table))
                if (const Variant* entry = table->find(catch_.id))
                    fresh = entry->find("count") && entry->find("count")->as_int() <= 1;
        story_ = {{std::string(fresh ? "Woah, a new creature! " : "") + "You caught a " +
                       std::string(std::size_t(catch_.quality), '\x01') + (catch_.quality ? " " : ""), kGreen},
                  {kQualityNames[catch_.quality], kQualityColors[catch_.quality]},
                  {size_prefix(catch_.size, found->second.average_size) + found->second.name + "! ", kGreen},
                  {"(It's " + std::string(size) + "cm!)", rgb(0.835294f, 0.666667f, 0.45098f)},
                  {"\n\n" + found->second.catch_blurb, kGreen}};
        story_length_ = 0;
        for (const auto& run : story_) story_length_ += int(run.first.size());
        story_shown_ = 0, story_dead_ = 30;
        state_ = State::Show, timer_ = 0;  // the swing goes on behind the words
        break;
    }
    case State::Show:
        if (++timer_ % 3 == 0 && story_shown_ < story_length_) ++story_shown_;
        if (timer_ == 30) input_.emote.clear();  // it ends, and the catch is in hand (holding_catch)
        if (clicked_ && story_dead_ <= 0) {
            if (story_shown_ < story_length_) {
                story_shown_ = story_length_, story_dead_ = 15;
            } else {
                state_ = State::Stow, timer_ = 48;  // the equip swing: the fish goes with it
                sound(sfxEquip, 0);
                play("equip", false);
            }
        }
        break;
    case State::Stow:
        if (input_.moving == 0) yaw_ = lerp_angle(yaw_, old_yaw_, 0.2f);
        if (--timer_ <= 0) end_fishing();
        break;
    }

    // the line's sag, the rod's bend and the bobber (_process_animation)
    const bool struggling = state_ == State::Bite || state_ == State::Reeling;
    tackle_.bobber = state_ == State::Cast || state_ == State::Waiting || struggling || state_ == State::Retract ||
                     state_ == State::Caught;
    if ((state_ == State::Waiting && !airborne()) || struggling) {
        Vec3 goal = bobber_;
        goal.y += std::sin(anim_.clock * 2) * 0.05f - (struggling ? 0.3f : 0);
        tackle_.bobber_at = tackle_.bobber_at + (goal - tackle_.bobber_at) * 0.4f;
    }
    // dragged over a bank it rides on the ground, not through it
    if (float ground = 0; tackle_.bobber && !level_.through_floor && level_.floor_below(tackle_.bobber_at.x, tackle_.bobber_at.z,
                                                              std::max(body_.position.y, tackle_.bobber_at.y) + 0.5f,
                                                              ground) && ground + 0.05f > tackle_.bobber_at.y)
        tackle_.bobber_at.y = ground + 0.05f;
    // small_splash on the bobber for as long as it fights (some twenty alive)
    if (struggling && tackle_.bobber && frame_count_ % 15 == 0) burst(Burst::SmallSplash, tackle_.bobber_at);
    tackle_.line_drop = struggling ? 0 : -1.5f + float(recent_reel_) / 15 * 0.5f;
    const float bend = state_ == State::Cast ? (timer_ > 51 ? 0.3f : -0.2f)
                       : struggling ? -0.7f
                       : state_ == State::Retract || state_ == State::Caught ? 0.1f : 0.0f;
    tackle_.bend += (bend - tackle_.bend) * 0.4f;
    // from the win until the catch is put away the rod is nowhere to be seen
    const bool landed = state_ == State::Obtain || state_ == State::Show || state_ == State::Stow;
    tackle_.rod = rod_out_ && !landed;
    tackle_.ripple = state_ != State::Waiting || !tackle_.bobber ? -1
                     : recent_reel_ > 1                       ? 5
                                                              : int(anim_.clock * 5) % 5;
    // a catch with a model of its own (the chest) is held up as that model
    const std::string carried = holding_catch() ? catch_.id
                                : held_ref_ != 0 || rod_out_ ? item_id(held_ref_) : std::string();
    tackle_.held = (!landed || holding_catch()) && characters_ && characters_->has_model(carried) ? carried : "";
    if (skate_.board >= 0) tackle_.held.clear();  // it is underfoot
    if (tackle_.held == "lantern")  // not in the hand while it stands somewhere
        tackle_.held = lantern_placed(held_ref_) ? "" : lantern_oil(held_ref_) > 0 ? "lantern" : "lantern_out";
    audio_.loop(sounds_[sfxReelSlow], -16, recent_reel_ > 8 && !paused_, sprinting() ? 1.7f : 1.0f);  // reeling quicker sounds quicker
    audio_.loop(sounds_[sfxReelFast], -18, // from the bite, as the rod starts to fight (FISHING_STRUGGLE)
                (state_ == State::Bite || (state_ == State::Reeling && reel_ && !reel_->over())) && !paused_ && !typing_,
                reel_pitch_);
    audio_.loop(sounds_[sfxMiniReel], -17, reel_ && !reel_->over() && reel_->reeling() && !paused_ && !typing_, reel_pitch_);
    tell_line();
}

}  // namespace chicago
