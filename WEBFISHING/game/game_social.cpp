// networking, the player list and chat
#include "game/game_internal.hpp"
#include "mods/mods.hpp"

namespace chicago {

void Game::hear_world(const Variant& list) {
    const std::vector<Spot> before = spots_;
    field_.unpack(list);
    for (Spot& s : spots_) {
        const auto old = std::find_if(before.begin(), before.end(), [&](const Spot& o) {
            return o.kind == s.kind && length(o.at - s.at) < 1;
        });
        // ages run on here between messages
        if (old != before.end() && std::abs(old->age - s.age) < 30) s.age = old->age;
        else if (old == before.end() && s.kind == SpotKind::Meteor && s.age < 60) receive_notice("what was that...?");
    }
}

void Game::net(const NetEvent& event) {
    if (!active_) return;
    if (event.type == NetEvent::PlayerJoined) {
        others_[event.player.id] = {event.player.name, "", Appearance::from(event.player.cosmetics)};
        // a block lasts past a rejoin, under the number they have now
        if (blocked_names_.count(event.player.name)) {
            std::erase_if(blocked_ids_, [&](const auto& b) { return b.second == event.player.name; });
            blocked_ids_[event.player.id] = event.player.name;
        }
        // _chalk_send_total: the host shows newcomers what is already drawn
        if (session_.hosting())
            for (const auto& [key, doodle] : doodles_) {
                std::vector<int> cells;
                for (const auto& [cell, color] : doodle) cells.insert(cells.end(), {cell.first, cell.second, color});
                send_doodle(key, cells);
            }
        if (!event.already) notify(event.player.name + " joined the game.");
        if (mods_) mods_->join(event.player.name);
    } else if (event.type == NetEvent::PlayerLeft) {
        if (const auto it = others_.find(event.id); it != others_.end()) {
            notify(it->second.name + " left the game.");
            if (mods_) mods_->leave(it->second.name);
            forget_player(event.id);
        }
        std::erase_if(requests_, [&](const auto& r) { return r.first == event.id; });
    } else if (event.type == NetEvent::Voice) {
        voice_heard(event.id, event.text);
    } else if (event.type == NetEvent::Admin) {
        if (!event.id) requests_.clear();
        notify(event.id ? "You are an admin of this server." : "You are no longer an admin of this server.");
    } else if (event.type == NetEvent::Request) {
        requests_.emplace_back(event.player.id, event.player.name);
        sound(sfxRequest, -4);
    } else if (event.type == NetEvent::Chat) {
        const auto it = others_.find(event.id);
        if (it != others_.end() && !silenced(event.id)) {
            const bool local = !event.text.empty() && event.text.front() == '\x02';
            if (!mods_ || mods_->chat(it->second.name, event.text.substr(local ? 1 : 0)))
                receive(event.id, it->second.name, it->second.look, event.text);
        }
        // "say" at a dedicated server, which is nobody
        else if (it == others_.end() && session_.dedicated() && event.id == session_.host_id())
            receive_notice("[server] " + event.text);
    } else if (event.type == NetEvent::Mail) {
        const auto it = others_.find(event.id);
        if (it != others_.end() && !silenced(event.id) && options_.choice[kPunchable] == 0 && event.data.find("refuel"))
            refuelled(it->second.position, it->second.name);
        else if (it != others_.end() && !silenced(event.id))
            deliver(letters_->receive(event.data, event.id, it->second.name, saves_.player(), saves_.game(),
                                      options_.choice[kMailClose] != 0));
    } else if (event.type == NetEvent::Correction) {
        correct(event.data);
    } else if (event.type == NetEvent::Bite) {
        if (Bite bite; unpack_bite(event.data, bite) && saves_.game().items.count(bite.fish.id)) hooked(bite);
    } else if (event.type == NetEvent::Bait) {
        // only ever down: a bite we reeled in too soon for still used one on the hosts side
        const Variant *bait = event.data.find("b"), *left = event.data.find("n");
        Variant* stock = saves_.player().find("bait_inv");
        if (bait && left && stock)
            if (const Variant* have = stock->find(bait->as_string()); have && left->as_int() >= 0 && left->as_int() < have->as_int())
                stock->set(bait->as_string(), Variant(left->as_int()));
    } else if (event.type == NetEvent::Props) {
        heard_props(event.id, event.data);
    } else if (event.type == NetEvent::Refused) {
        // once a minute is plenty
        if (refused_wait_ == 0) notify("the server didnt count somthing you got. you keep it, but cant gift it here"), refused_wait_ = 3600;
    } else if (event.type == NetEvent::Summon && event.data.type() == Variant::kVector3) {
        spawn(SpotKind::TinyCloud, {event.data.x(), event.data.y(), event.data.z()}, 0, event.text);
    } else if (event.type == NetEvent::Rolled) {
        rolled(event.data);
    } else if (event.type == NetEvent::Reset) {
        warp("main_zone", "start");
    } else if (event.type == NetEvent::World) {
        hear_world(event.data);
    } else if (event.type == NetEvent::Chalk) {
        if (!silenced(event.id)) receive_doodle(event.data);
    } else if (event.type == NetEvent::State) {
        const auto it = others_.find(event.id);
        const Variant* p = event.data.find("p");
        const Variant *y = event.data.find("y"), *z = event.data.find("z");
        if (it == others_.end() || !p || p->type() != Variant::kVector3 || !y || !z) return;
        const Vec3 at{p->x(), p->y(), p->z()};
        if (!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) return;
        Remote& r = it->second;
        if (const Variant* used = event.data.find("q");
            used && used->type() == Variant::kVector3 && session_.hosting()) {
            const Vec3 keep = wiped_;
            wipe({used->x(), used->y(), used->z()});
            wiped_ = keep;
        }
        if (const Variant* worn = event.data.find("o")) r.look = Appearance::from(*worn);
        r.target = at;
        r.target_yaw = float(y->as_real());
        r.zone = z->as_string();
        if (blocked_ids_.count(event.id)) return;  // nothing of theirs is seen or heard
        auto number = [&](const char* key) {
            const Variant* v = event.data.find(key);
            const double n = v ? v->as_real() : 0;
            return std::isfinite(n) ? float(n) : 0.0f;
        };
        r.input.moving = std::clamp(int(number("m")), 0, 3);
        r.input.diving = number("v") != 0;
        const Variant* emote = event.data.find("e");
        const std::string doing = emote ? emote->as_string() : "";
        if (r.placed && doing != r.input.emote && r.zone == zone_) mood(doing, r.position, r.yaw);
        r.input.emote = doing;
        r.input.full = number("f") != 0;
        r.input.sitting = number("x") != 0;
        r.input.wagging = number("wa") != 0;
        r.pitch = std::clamp(float(number("lk")), -1.4f, 1.4f);
        auto posed = [&](const char* key) {
            const Variant* v = event.data.find(key);
            if (!v || v->type() != Variant::kVector3 || !std::isfinite(v->x() + v->y() + v->z())) return Vec3{};
            auto held = [](float a) { return std::clamp(a, -1.2f, 1.2f); };
            return Vec3{held(v->x()), held(v->y()), held(v->z())};
        };
        r.neck = posed("nk"), r.hips = posed("hp");
        skate_heard(r, std::clamp(int(number("sk")), 0, 5) - 1, std::max(int(number("sa")), 0), int(number("sf")));
        if (r.board >= 0) {
            r.pose.teeter = std::clamp(number("st"), -1.0f, 1.0f);
            r.pose.lean = std::clamp(number("sl"), -0.2f, 0.2f);
            r.pose.push = std::clamp(number("sp"), -1.0f, 1.0f);
            r.pose.squash = std::clamp(number("sq"), 0.0f, 1.0f);
        }
        // the original means to show the others too, but sends it wrongly
        if (const int ranks = int(number("ru")); ranks != r.ranks) {
            if (r.ranks >= 0 && !silenced(event.id)) {
                const int level = std::clamp(int(number("rk")), 2, kMaxLevel), many = std::clamp(ranks - r.ranks, 0, 8);
                for (int i = many - 1; i >= 0; --i) {
                    rank_news(r.name, std::max(level - i, 2));
                    if (r.placed && r.zone == zone_) rank_burst(event.id, r.position);
                }
                // ours: their jingle too, once, quieter the further off they are
                const float far = std::max(length(r.position - eye_), 4.0f);
                if (many > 0 && r.placed && r.zone == zone_ && far < 60)
                    audio_.play(sounds_[sfxJingleWin], -20 * std::log10(far / 4), Audio::kSfx, 1, pan(r.position));
            }
            r.ranks = ranks;
        }
        r.input.busy = number("t") != 0;
        // _sync_particle: their dust. counted, so a lost pose dont lose it
        const bool near = r.placed && r.zone == zone_ && !blocked_ids_.count(event.id);
        if (const int n = int(number("du")); n != r.dust) {
            if (r.dust >= 0 && near) burst(Burst::Run, r.position - Vec3{0, r.input.diving ? 0.8f : 0.95f, 0}, r.yaw);
            r.dust = n;
        }
        if (const int n = int(number("dl")); n != r.thud) {
            if (r.thud >= 0 && near) burst(Burst::Land, r.position - Vec3{0, 1, 0});
            r.thud = n;
        }
        r.input.hurry = number("rf") != 0;
        const Variant* felt = event.data.find("c");
        r.input.face = felt ? felt->as_string() : "";
        r.input.holding_rod = r.tackle.rod = number("r") != 0;
        const Variant* carried = event.data.find("h");
        r.tackle.held = carried ? carried->as_string().substr(0, 64) : std::string();
        // _punched: thrown back and up if it was close
        r.spared = number("ng") != 0;
        const int punches = int(number("k"));
        if (r.placed && punches > r.punches && r.zone == zone_) {
            // the whole punch: the dip and the thwack, not only the stars
            punch_stars(r.position, r.yaw);
            r.anim.land = std::min(r.anim.land + 1.0f, 1.0f);
            const float far = std::max(length(r.position - eye_), 4.0f);
            audio_.play(sounds_[sfxPunch], heard(0.2f, -8) - 20 * std::log10(far / 4), Audio::kSfx, 1, pan(r.position));
        }
        if (r.placed && punches > r.punches && r.zone == zone_ && options_.choice[kPunchable] == 0 &&
            punch_mover(mover_, r.position, r.yaw, r.tackle.held == "boxing_glove_super"))
            input_.face = "angry", face_frames_ = 90;
        if (const Variant* pace = event.data.find("vs")) r.voice_speed = std::clamp(pace->as_real(5), 1.0, 12.0);
        const Variant *count = event.data.find("vn"), *kind = event.data.find("vk");
        const int uttered = count ? int(count->as_int()) : 0;
        if (r.placed && kind && uttered > r.uttered && r.zone == zone_) {
            const float far = std::max(length(r.position - eye_), 1.0f);
            if (kind->as_int() == 3) mood("kiss", r.position, r.yaw);
            if (far < 60)
                utterance(int(std::clamp<std::int64_t>(kind->as_int(), 0, 3)), r.look.species,
                          -20 * std::log10(far / 4) * (far > 4), doppler(r.position, r.velocity), pan(r.position));
        }
        r.uttered = uttered;
        r.punches = punches;
        const Variant* ripple = event.data.find("w");
        const bool settled = r.tackle.ripple >= 0;
        r.tackle.ripple = ripple ? std::clamp(int(ripple->as_int(-1)), -1, 5) : -1;
        r.input.holding_rod = r.input.holding_rod || !r.tackle.held.empty();
        // what they hold up: a catch or a creature, and their music notes
        const Variant* show = event.data.find("hi");
        r.carried = {show ? show->as_string().substr(0, 64) : std::string(),
                     std::clamp(number("hs"), 0.0f, 100000.0f), std::clamp(int(number("hq")), 0, 5)};
        if (!r.carried.id.empty()) r.input.holding_rod = false;
        r.input.blush = number("dt") > 1;
        r.torch = number("lt") != 0;
        r.lantern = number("ln") != 0;
        r.carried_power = std::clamp(number("cp"), 0.0f, 1.0f);
        r.torch_power = std::clamp(number("tp"), 0.0f, 1.0f);
        r.lamp_level = std::clamp(number("lo"), 0.0f, 1.0f);
        r.lamp_power = std::clamp(number("lw"), 0.0f, 1.0f);
        // their detector, from where they stand (unit_size 1.2)
        if (const int beeps = int(number("bp")); beeps != r.beeps) {
            if (r.beeps >= 0 && r.placed && r.zone == zone_ && !silenced(event.id)) {
                const float far = std::max(length(r.position - eye_), 0.1f);
                if (far < 30)
                    audio_.play(sounds_[beeps % 2 ? sfxBeepA : sfxBeepB],
                                std::min(0.0f, 0.2f + 20 * std::log10(1.2f / far)), Audio::kSfx,
                                std::clamp(number("bq"), 0.5f, 2.5f) * doppler(r.position, r.velocity),
                                pan(r.position));
            }
            r.beeps = beeps;
        }
        const Variant* lamp = event.data.find("lp");
        r.lamp_down = lamp && lamp->type() == Variant::kVector3 && std::isfinite(lamp->x()) && std::isfinite(lamp->y()) &&
                      std::isfinite(lamp->z());
        if (r.lamp_down) r.lamp_at = {lamp->x(), lamp->y(), lamp->z()};
        r.size = event.data.find("sz") ? std::clamp(number("sz"), 0.7f, 1.3f) : 1.0f;
        // thier guitar: whatever is new since the last look, up to eight
        if (const Variant* log = event.data.find("gp"); log && log->type() == Variant::kString) {
            const int total = int(number("gn"));
            const std::string& hex = log->as_string();
            const int have = int(hex.size() / 4);
            const int fresh = r.plucked < 0 ? 0 : std::clamp(total - r.plucked, 0, have);
            r.plucked = total;
            const float far = length(r.position - eye_);
            if (fresh && r.placed && r.zone == zone_ && !silenced(event.id) && far < 150) {
                // guitar_sounds: heard a long way, gone at 150
                const float gain = (1 - far / 150) * std::min(1.0f, std::sqrt(12 / std::max(far, 0.1f)));
                const int voice = 16 + int(event.id % 512) * 6;
                for (int i = have - fresh; i < have; ++i) {
                    const unsigned code = unsigned(std::strtoul(hex.substr(std::size_t(i) * 4, 4).c_str(), nullptr, 16));
                    guitar_->hear(code, voice, 20 * std::log10(std::max(gain, 0.001f)), doppler(r.position, r.velocity), pan(r.position));
                }
                r.anim.land = std::clamp(r.anim.land + 0.06f, 0.0f, 0.3f);
            }
        }
        const int notes = int(number("nn"));
        if (r.placed && notes > r.notes && r.zone == zone_) note(r.position, r.yaw);
        r.notes = notes;
        r.tackle.bend = std::clamp(number("g"), -1.0f, 1.0f);
        r.tackle.line_drop = std::clamp(number("s"), -3.0f, 1.0f);
        const Variant* bobber = event.data.find("b");
        const bool out = bobber && bobber->type() == Variant::kVector3 && std::isfinite(bobber->x()) &&
                         std::isfinite(bobber->y()) && std::isfinite(bobber->z());
        if (out) {
            r.bobber_target = {bobber->x(), bobber->y(), bobber->z()};
            if (!r.tackle.bobber) r.tackle.bobber_at = r.bobber_target;
        }
        r.tackle.bobber = out;
        // _bobber_splash is synced: their cast comes down with one too
        if (r.placed && r.zone == zone_ && out && !settled && r.tackle.ripple >= 0) burst(Burst::Splash, r.bobber_target);
        if (!r.placed || length(r.position - at) > 8) r.position = at, r.yaw = r.target_yaw, r.placed = true;
    }
}

Backpack::Roster Game::roster() const {
    Backpack::Roster r;
    r.host = session_.hosting() || session_.admin();  // whoever may kick and ban
    r.cap = session_.config().cap;
    // a server keeps its name with nobody else on it
    if (session_.active() && !session_.offline()) {
        r.server = session_.config().lobby_name;
        if (r.server.empty()) r.server = session_.config().host_name + "'s Lobby";
    }
    r.requesting = r.host && !session_.config().auto_accept;
    r.online = session_.active();
    auto person = [&](std::uint64_t id, const std::string& name, bool self) {
        return Backpack::Person{id, id == session_.host_id() ? "[host] " + name : name, session_.ping(id),
                                muted_.count(id) > 0, blocked_ids_.count(id) > 0, self};
    };
    r.members.push_back(person(session_.id(), name_, true));
    for (const auto& [id, other] : others_) r.members.push_back(person(id, other.name, false));
    for (const auto& [id, name] : requests_) r.requests.push_back(person(id, name, false));
    for (std::size_t i = 0; i < session_.bans().size(); ++i) r.banned.push_back({i, session_.bans()[i].name});
    for (const auto& [id, name] : blocked_ids_) r.hidden.push_back({id, name});
    return r;
}

// player_entry.gd's buttons
void Game::manage(const std::string& act, std::uint64_t who) {
    const auto other = others_.find(who);
    if (act == "mute" && other != others_.end()) {
        // and whatever of thiers was still waiting to play
        if (!muted_.erase(who)) muted_.insert(who), audio_.speaker_drop(who);
    } else if (act == "block" && other != others_.end()) {
        if (blocked_ids_.erase(who)) {
            blocked_names_.erase(other->second.name);
        } else {
            blocked_ids_[who] = other->second.name;
            blocked_names_.insert(other->second.name);
            // gone altogether: body, shadow, name, light and bubble
            other->second.placed = other->second.lamp_down = false;
            speech_->forget(who);
        }
    } else if (act == "steam") {
        // there is no Steam here, there is this
        SDL_OpenURL("https://www.youtube.com/watch?v=WHp5rjDIu4A");
    } else if (act == "unblock") {
        if (const auto found = blocked_ids_.find(who); found != blocked_ids_.end())
            blocked_names_.erase(found->second), blocked_ids_.erase(found);
    } else if (act == "kick") {
        session_.kick(who);
    } else if (act == "ban") {
        session_.ban(who);
    } else if (act == "unban") {
        session_.unban(std::size_t(who));
    } else if (act == "accept" || act == "deny") {
        session_.answer(who, act == "accept");
        std::erase_if(requests_, [&](const auto& r) { return r.first == who; });
    }
}

bool Game::silenced(std::uint64_t who) const { return muted_.count(who) || blocked_ids_.count(who); }

void Game::load_mods(const std::vector<std::filesystem::path>& packs) {
    ModHost host;
    host.say = [this](const std::string& line) {
        if (!active_) return;
        session_.send_chat(line);
        receive(0, name_, appearance(), line, line);
    };
    host.notify = [this](const std::string& line) {
        if (active_) notify(line);
    };
    host.log = [](const std::string& line) { SDL_Log("%s", line.c_str()); };
    host.players = [this] {
        std::vector<std::string> out{name_};
        for (const auto& [id, other] : others_) out.push_back(other.name);
        return out;
    };
    host.me = [this](ModHost::Player& p) {
        if (!active_) return false;
        p = {name_, zone_, body_.position.x, body_.position.y, body_.position.z};
        return true;
    };
    host.kick = [this](const std::string& who) {
        if (!session_.hosting()) return false;
        for (const auto& [id, other] : others_)
            if (other.name == who) return session_.kick(id), true;
        return false;
    };
    mods_ = std::make_unique<Mods>(std::move(host));
    mods_->load(packs);
}

void Game::send_message() {
    std::string text;
    for (const char c : typed_)
        if (c != '[' && c != ']') text += c;
    if (text.find_first_not_of(' ') == std::string::npos) return;
    if (mods_ && text.front() == '/') {
        const auto space = text.find(' ');
        const std::string rest = space == std::string::npos ? std::string() : text.substr(space + 1);
        if (mods_->command(text.substr(1, space == std::string::npos ? space : space - 1), rest, name_)) return;
    }
    // playerhud.gd _send_message: drink gets into the words
    const int tier = drunk_tier();
    std::string written = text, spoken = text;
    if (tier > 0) {
        written.clear(), spoken.clear();
        std::istringstream in(text);
        for (std::string word; std::getline(in, word, ' ');) {
            std::string said = word;
            if (!word.starts_with('/'))
                for (int i = 0; i < tier && !word.empty(); ++i) {
                    if (std::uniform_real_distribution<float>(0, 1)(random_) >= 0.13f * float(tier)) continue;
                    const std::size_t slot = random_() % word.size();
                    const int effect = int(random_() % 5);
                    if (effect == 4) {
                        said = word;
                        said.insert(slot, " -*HICC*- ");
                        break;
                    }
                    word.insert(slot, 1, effect < 2 ? word[slot] : effect == 2 ? '\'' : ',');
                    said = word;
                }
            written += (written.empty() ? "" : " ") + word;
            spoken += (spoken.empty() ? "" : " ") + said;
        }
    }
    if (hud_->local_chat()) written = "\x02" + written, spoken = "\x02" + spoken;
    session_.send_chat(written);
    receive(0, name_, appearance(), written, spoken);
}

int Game::drunk_tier() const {
    return brew_.drunk >= 50000 ? 4 : brew_.drunk >= 19000 ? 3 : brew_.drunk >= 10000 ? 2 : brew_.drunk > 0;
}

// playerhud.gd _send_message and player.gd _message_sent
void Game::receive_notice(const std::string& text) {
    ChatLine line;
    line.text = text;
    line.color = rgb(0.117647f, 0.505882f, 0.305882f);  // #1e814e
    line.tinted = true;
    chat_.push_back(line);
    chat_timer_ = 210;
}

void Game::receive(std::uint64_t who, const std::string& name, const Appearance& look, std::string text,
                   std::string spoken) {
    ChatLine line;
    if (!text.empty() && text[0] == '\x02') {
        line.local = true;
        text.erase(0, 1);
        // Local: only the near hear it
        if (const auto it = others_.find(who); it != others_.end())
            if (it->second.zone != zone_ || length(it->second.position - body_.position) >= 25) return;
    }
    std::string words, word;
    std::istringstream in(text);
    std::string face;
    const std::pair<const char*, const char*> kFaces[]{
        {":(", "sad"}, {":[", "sad"}, {"D:", "sad"}, {";_;", "sad"}, {";~;", "sad"}, {":C", "sad"}, {":c", "sad"},
        {":)", "love"}, {":D", "love"}, {":]", "love"}, {"xD", "happy"}, {"!!!", "happy"}, {"<3", "happy"},
        {"xd", "happy"}, {"LMAO", "happy"}, {"LOL", "happy"}, {">:(", "angry"}, {"D:<", "angry"}, {">:[", "angry"},
        {":/", "flat"}, {":|", "flat"}, {":3", "cat"}, {":3c", "cat"}, {">:3c", "cat"}, {">:3", "cat"},
        {"O.o", "surprised"}, {"!?!?", "surprised"}, {"?!?!", "surprised"}, {":o", "surprised"}, {":O", "surprised"}};
    while (in >> word) {
        if (word[0] == '/') {
            line.me = line.me || word == "/me";
            if (word == "/wag" && who == 0) input_.wagging = !input_.wagging;
            continue;
        }
        for (const auto& [token, emotion] : kFaces)
            if (word == token) face = emotion;
        words += (words.empty() ? "" : " ") + word;
    }
    if (words.empty()) return;
    for (const char c : name)
        if (c != '[' && c != ']') line.name += c;
    line.text = words;
    if (characters_) line.color = characters_->chat_color(look);
    chat_.push_back(line);
    chat_timer_ = 210;
    if (line.me) return;  // emoting is not said aloud
    double speed = 5;
    if (who == 0)
        if (const Variant* v = saves_.player().find("voice_speed")) speed = v->as_real();
    if (const auto it = others_.find(who); it != others_.end()) speed = it->second.voice_speed;
    if (who == 0 && !spoken.empty()) {
        // what is said may hiccup where what is written does not
        std::string said, part;
        std::istringstream out(spoken[0] == '\x02' ? spoken.substr(1) : spoken);
        while (out >> part)
            if (part[0] != '/') said += (said.empty() ? "" : " ") + part;
        words = said;
    }
    speech_->say(who, words, speed);
    if (who == 0 && !face.empty()) input_.face = face, face_frames_ = 144;
}

void Game::labels(std::vector<Quad>& out) {
    if (!characters_) return;
    speech_->set_scale(scale_);
    const float f = height_ / 2 / std::tan(fov_ * kPi / 360);
    auto label = [&](std::uint64_t who, const std::string& name, const Appearance& look, Vec3 at) {
        // it stands higher over the grown, lower over the shrunk
        float size = input_.size;
        if (const auto it = others_.find(who); who != 0 && it != others_.end()) size = it->second.input.size;
        const Vec3 anchor = at + Vec3{0, 2 * size + (size - 1) * kFeet, 0};
        const float depth = -dot(anchor - eye_, back_);
        float x = 0, y = 0;
        if (depth < 0.5f || !project(anchor, x, y)) return;
        speech_->draw(out, who, name, characters_->title(look), x, y, f / depth);
    };
    for (const auto& [id, r] : others_)
        if (r.placed && r.zone == zone_) label(id, r.name, r.look, r.position);
    // not over the menus that fill the screen
    if (!backpack_->is_open() && state_ != State::Show) label(0, name_, appearance(), body_.position);
}

}  // namespace chicago
