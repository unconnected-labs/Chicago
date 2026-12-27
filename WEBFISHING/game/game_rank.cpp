// ranking up (playerdata.gd _add_xp, badge_popup, player.gd _level_up)
#include "game/game_internal.hpp"

namespace chicago {

void Game::watch_rank() {
    const Variant *l = saves_.player().find("level"), *x = saves_.player().find("xp");
    const int level = l ? int(l->as_int(1)) : 1, xp = x ? int(x->as_int()) : 0;
    // a catch's experience is given once it has been put away
    const bool busy = state_ == State::Caught || state_ == State::Obtain || state_ == State::Show;
    if (!busy && (level != seen_level_ || xp != seen_xp_)) {
        int gained = xp - seen_xp_;
        for (int i = seen_level_; i < level; ++i) gained += xp_goal(i);
        if (gained > 0 && level >= seen_level_) {
            if (gained_ == 0) gain_level_ = seen_level_, gain_xp_ = seen_xp_, rank_wait_ = 30;
            gained_ += gained;
        }
        seen_level_ = level, seen_xp_ = xp;
    }
    if (gained_ > 0 && --rank_wait_ <= 0) {
        rank_popup_->add(gained_, gain_level_, gain_xp_);
        for (int i = gain_level_, have = gain_xp_ + gained_; i < kMaxLevel && have >= xp_goal(i); ++i) {
            have -= xp_goal(i);
            const std::string rank = std::to_string(i + 1);
            rank_news(name_, i + 1);
            notify("you ranked up to rank " + rank + "!");
            ranking_.emplace_back(24, i + 1);
        }
        gained_ = 0;
    }
    rank_popup_->step();
    for (auto& [wait, level] : ranking_)  // each on its own timer: several at once go off togheter
        if (--wait == 0) rank_up(level);
    while (!ranking_.empty() && ranking_.front().first <= 0) ranking_.pop_front();
}

void Game::rank_news(const std::string& name, int level) {
    std::string who;
    for (const char c : name)
        if (c != '[' && c != ']') who += c;
    // in the colour of the game's own news
    receive_notice(who + " ranked up to rank " + std::to_string(level) + "!");
    chat_.back().color = rgb(1, 0.933333f, 0.835294f);
}

void Game::rank_up(int level) {
    ++rank_ups_, ranked_ = level;
    sound(sfxJingleWin, 0);
    input_.emote.clear();
    play("emote_cheer", true, int(characters_->seconds("emote_cheer") * 60));
    input_.face = "happy", face_frames_ = 144;
    stuck_ = "emote_cheer";
    mood("emote_cheer", body_.position, yaw_);
    rank_burst(0, body_.position);
}

void Game::rank_burst(std::uint64_t who, Vec3 at) {
    speech_->rank_up(who);
    auto roll = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(random_); };
    auto way = [&](float spread) {
        const float a = roll(0, 6.2831853f), tilt = roll(0, spread * 3.14159265f / 180);
        return Vec3{std::sin(tilt) * std::cos(a), std::cos(tilt), std::sin(tilt) * std::sin(a)};
    };
    for (int i = 0; i < 8; ++i) {  // lvlup.tres
        Puff p{at + Vec3{0, -0.502576f, 0}, way(37.3f) * (7 * roll(0.61f, 1)), 0, 2.0f, 1.0f, 3.41f, -6, false};
        p.sprite = 29, p.shape = 1, p.rate = 1;
        p.spin = 178.5f * 3.14159265f / 180 * roll(0.71f, 1);
        puffs_.push_back(p);
    }
    for (int i = 0; i < 24; ++i) {  // confetti.tres
        Puff p{at, way(30) * (8 * roll(0.65f, 1)), 0, 4.0f * roll(0.87f, 1), 0.2f * 0.7f * roll(0.54f, 1),
               4 * roll(0.89f, 1), -6, false};
        p.sprite = int(random_() % 6), p.shape = 4, p.rate = 1;
        puffs_.push_back(p);
    }
}

}  // namespace chicago
