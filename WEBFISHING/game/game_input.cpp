// keys and mouse, emotes, interacting and the animal sounds
#include "game/game_internal.hpp"

namespace chicago {

std::string Game::prompt() const {
    if ((state_ != State::Walking && state_ != State::Stow) || paused_ || in_menu()) return {};
    if (const Exit* e = exit_here()) return e->text;
    if (island_here()) return "TRAVEL";
    if (tank_here()) return "INSERT FISH";
    if (const std::string lantern = refuel_prompt(); !lantern.empty()) return lantern;
    if (treasure_here()) return "PICK UP";
    for (const Placed& p : props_)
        if (p.zone == zone_ && p.code.rfind("fish_trap", 0) == 0 && std::abs(p.at.x - body_.position.x) < 1.64f &&
            std::abs(p.at.z - body_.position.z) < 1.64f && std::abs(body_.position.y - kFeet - p.at.y) < 1.2f)
            return "INTERACT";
    const Level::Npc* n = npc_here();
    if (!n) return bin_here() && !trash_ref_ ? "THROW AWAY" : "";  // a shopkeeper beside one comes first
    return n->shop == "quest_board" ? "READ QUEST BOARD" : n->shop == "vending" ? "USE VENDING MACHINE" : "TALK";
}

// the wheel is a 634 unit square in the middle of the scren
int Game::wheel_cell() const {
    const float side = 0.6f * (height_ - 24), x0 = width_ / 2 - side / 2, y0 = height_ / 2 - side / 2;
    const float x = (mouse_x_ / scale_ - x0) / (side / 3), y = (mouse_y_ / scale_ - y0) / (side / 3);
    return x >= 0 && x < 3 && y >= 0 && y < 3 ? int(y) * 3 + int(x) : -1;
}

void Game::emote(int cell) {
    wheel_ = false;
    if (skate_.board >= 0) return;  // both feet are busy
    if (cell < 0 || cell > 8 || !*kEmotes[cell].id) return;
    const std::string id = kEmotes[cell].id;
    if (id == "sit") {
        input_.sitting = !input_.sitting;
        return;
    }
    if (state_ != State::Walking) return;
    // one at a time: not again, nor another, until this one has played out
    if (!stuck_.empty() && input_.emote == stuck_ && emote_frames_ > 0) return;
    perform(id, kEmotes[cell].emotion);
}

// _play_emote: the move, the face that goes with it and the meow if its that one
void Game::perform(const std::string& id, const char* face) {
    input_.emote.clear();
    play(id, true, int(characters_->seconds(id) * 60));
    input_.face = face;
    face_frames_ = 144;  // 2.4 s
    stuck_ = id;  // _play_emote: feet stay put untill it is over
    mood(id, body_.position, yaw_);
    // emote_bark's method track: eyes shut, then _bark 0.9 s in
    meow_in_ = id == "emote_bark" ? 54 : 0;
}

const Game::Placed* Game::island_here() const {
    for (const Placed* p : props_here())
        if (p->code.starts_with("island_") && length(p->at + Vec3{0, 1, 0} - body_.position) < 1.3f) return p;
    return nullptr;
}

bool Game::is(const char* action, int code) const {
    for (int i = 0; i < kKeyCount; ++i)
        if (std::strcmp(bindings()[std::size_t(i)].action, action) == 0) return options_.keys[std::size_t(i)] == code;
    return false;
}

bool Game::held(const char* action) const {
    return std::any_of(keys_.begin(), keys_.end(), [&](int code) { return is(action, code); });
}

bool Game::wants_mouse_capture() const {
    return !touch_ && active_ && !paused_ && !in_menu() && !labeler_->is_open() && !wheel_ && !typing_ && !blocked_ && !trash_ref_ && state_ != State::Reeling && (secondary_ || zoom_ <= 0.5f);
}

void Game::event(const SDL_Event& event) {
    if (!active_) return;
    if (trash_ref_ && bin_event(event)) return;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F3 && !event.key.repeat) overlay_ = !overlay_;
    if (labeler_->is_open() && !paused_ && event.type != SDL_EVENT_KEY_UP) {
        float x = 0, y = 0;
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
            x = window_x(event.button.x / scale_), y = event.button.y / scale_;
        if (labeler_->event(event, x, y, saves_.player(), saves_.game(), window_width(), height_).named) {
            sound(sfxLabelEnd, -8);
            quests("rename");
            saves_.quick_save();
        }
        return;
    }
    // let go of the mic button, wherever the mouse is by now
    if (mic_held_ && event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
        mic_held_ = false;
        return;
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) mic_held_ = false;
    if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
        event.button.button == SDL_BUTTON_RIGHT)
        right_held_ = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if (event.type == SDL_EVENT_KEY_UP) {
        if (wheel_ && event.key.key == SDLK_C) {
            emote(wheel_cell());
            sound(sfxMenuB, -4);
        }
        keys_.erase(godot_scancode(SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false)));
        return;
    }
    if (doors_.busy() && !surfaced_) return;  // behind the circle
    // c held: the emote wheel, letting go picks what is under the mouse
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_C && !event.key.repeat && !typing_ && !paused_ &&
        !in_menu() && skate_.board < 0) {
        wheel_ = true;
        secondary_ = false;
        return;
    }
    if (wheel_) {
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
            emote(wheel_cell());
            sound(sfxMenuB, -4);
            return;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
            wheel_ = false;
            return;
        }
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL && !paused_ && !in_menu() &&
        hud_->over_chat(mouse_x_ / scale_, mouse_y_ / scale_, width_, height_)) {
        hud_->scroll_chat(event.wheel.y > 0 ? 1 : -1);
        return;
    }
    // the chat's buttons, scrollbar and line, typing or not
    if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
        event.button.button == SDL_BUTTON_LEFT && !hidden_ && !paused_ && !in_menu() && !shop_->is_open()) {
        const float x = event.button.x / scale_, y = event.button.y / scale_;
        if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            if (hud_->chat_release(x, y, width_, height_)) {
                audio_.play(sounds_[sfxMenuUp], -8);
                return;
            }
        } else if (!wants_mouse_capture()) {
            switch (hud_->chat_press(x, y, width_, height_, typing_)) {
            case Hud::Press::Button: audio_.play(sounds_[sfxTorch], -8); return;
            case Hud::Press::Bar: return;
            case Hud::Press::Link: SDL_OpenURL(hud_->chat_link().c_str()); return;
            case Hud::Press::Line:
                if (!typing_) typing_ = true, typed_.clear(), keys_.clear();
                return;
            case Hud::Press::None: break;
            }
        }
    }
    // while typing, a right click on a message copies it (or its link)
    if (typing_ && !paused_ && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_RIGHT) {
        if (const std::string said = hud_->chat_text_at(event.button.x / scale_, event.button.y / scale_); !said.empty()) {
            SDL_SetClipboardText(said.c_str());
            notify("copied");
            return;
        }
    }
    if (prop_menu_ && !paused_) {
        if (event.type == SDL_EVENT_MOUSE_WHEEL && prop_panel().contains(mouse_x_ / scale_, mouse_y_ / scale_)) {
            prop_scroll_ = std::clamp(prop_scroll_ + (event.wheel.y > 0 ? -1 : 1), 0, prop_rows_over());
            return;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
            prop_menu_ = false;
            return;
        }
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
            for (const PropButton& b : prop_buttons()) {
                if (!b.rect.contains(mouse_x_ / scale_, mouse_y_ / scale_)) continue;
                if (b.ref == -2) prop_menu_ = false;
                else if (b.ref == -1) {
                    for (Placed& p : props_) buddy_cleared(p), leave_prop(p);
                    props_.clear();
                }
                else place_prop(b.ref);
                sound(sfxMenuB, -4);
                return;
            }
        }
    }
    if (backpack_->is_open() && !paused_ && backpack_->tab() == Backpack::Letters) {
        letters_->set_people(recipients());
        // only the CREATE LETTER button is refused offline
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && session_.offline() &&
            letters_->on_create(window_x(event.button.x / scale_), event.button.y / scale_, saves_.player(), saves_.game(),
                                window_width(), height_)) {
            notify("Cannot send letters in an Offline game.");
            return;
        }
        const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP;
        const Letters::Result result = letters_->event(
            event, click ? window_x(event.button.x / scale_) : 0.0f, click ? event.button.y / scale_ : 0.0f, saves_.player(),
            saves_.game(), width_, height_);
        deliver(result);
        if (result.used) return;
    }
    if (backpack_->is_open() && !paused_) {
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
            backpack_->drag(window_x(event.button.x / scale_), event.button.y / scale_, window_width(), height_),
                backpack_->slide(window_x(event.button.x / scale_), event.button.y / scale_, saves_.player(), saves_.game(),
                                 window_width(), height_);
        if (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_LMASK))
            backpack_->drag(window_x(event.motion.x / scale_), event.motion.y / scale_, window_width(), height_),
                backpack_->slide(window_x(event.motion.x / scale_), event.motion.y / scale_, saves_.player(), saves_.game(),
                                 window_width(), height_);
        const float x = window_x(mouse_x_ / scale_), y = mouse_y_ / scale_;
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (event.key.key == SDLK_TAB || event.key.key == SDLK_ESCAPE) close_backpack();
            else if (event.key.key >= SDLK_1 && event.key.key <= SDLK_5)
                apply(backpack_->bind(int(event.key.key - SDLK_1), x, y, saves_.player(), saves_.game(), window_width(), height_));
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            const bool was_open = backpack_->is_open();
            apply(backpack_->click(window_x(event.button.x / scale_), event.button.y / scale_,
                                   event.button.button == SDL_BUTTON_RIGHT, saves_.player(), saves_.game(), window_width(),
                                   height_));
            if (was_open && !backpack_->is_open()) sound(sfxBackpackClose, -6);
        } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
            if (!backpack_->zoom_at(x, y, event.wheel.y > 0 ? 1 : -1, window_width(), height_))
                backpack_->scroll(event.wheel.y > 0 ? -1 : 1);
        }
        return;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && !typing_ && !paused_ && !shop_->is_open()) {
        if (event.key.key == SDLK_TAB) {
            open_backpack(Backpack::Inventory);
            return;
        }
        // B: the tacklebox
        if (event.key.key == SDLK_X && item_id(held_ref_).rfind("chalk_", 0) == 0) {
            line_mode_ = !line_mode_, line_from_.reset();
            notify(line_mode_ ? "chalk: line draw - click dot after dot, click the last one again to end" : "chalk: free hand - hold to draw");
        }
        if (event.key.key == SDLK_B && (state_ == State::Walking || state_ == State::Waiting)) {
            bait_->is_open() ? bait_->close() : bait_->open();
            sound(sfxRustle, 0);
            primary_ = secondary_ = false;
            keys_.clear();
            return;
        }
        if (bait_->is_open() && (event.key.key == SDLK_ESCAPE ||
                                 is("interact", godot_scancode(SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false))))) {
            bait_->close();
            sound(sfxRustle, 0);
            return;
        }
    }
    if (bait_->is_open() && !paused_ && event.type == SDL_EVENT_MOUSE_WHEEL) {
        bait_->scroll(event.wheel.mouse_x / scale_ / bait_zoom(), event.wheel.mouse_y / scale_ / bait_zoom(), event.wheel.y > 0 ? -1 : 1, width_ / bait_zoom(),
                      height_ / bait_zoom(), saves_.player());
        return;
    }
    if (bait_->is_open() && !paused_ && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        if (event.button.button == SDL_BUTTON_LEFT &&
            bait_->click(event.button.x / scale_ / bait_zoom(), event.button.y / scale_ / bait_zoom(), width_ / bait_zoom(), height_ / bait_zoom(), saves_.player())) {
            sound(sfxMenuA, -4);
            saves_.quick_save();
        }
        return;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && !paused_ && !shop_->is_open()) {
        if (event.button.button == SDL_BUTTON_LEFT && primary_) primary_ = false, released_ = true;
        if (event.button.button == SDL_BUTTON_RIGHT) secondary_ = false;
        if (event.button.button == SDL_BUTTON_MIDDLE) mouse_look_ = false;
        return;
    }
    if (ticket_->is_open() && !paused_) {
        if (event.type == SDL_EVENT_MOUSE_MOTION) ticket_->move(event.motion.x / scale_, event.motion.y / scale_);
        else if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                 event.button.button == SDL_BUTTON_LEFT) {
            ticket_->press(event.type == SDL_EVENT_MOUSE_BUTTON_DOWN, event.button.x / scale_, event.button.y / scale_,
                           width_, height_);
            for (const ScratchTicket::Event& e : ticket_->take())
                if (e.kind == ScratchTicket::Event::Closed) close_ticket(e.won);
        }
        return;
    }
    if (guitar_->is_open() && !paused_) {
        float x = 0, y = 0;
        if (event.type == SDL_EVENT_MOUSE_MOTION) x = event.motion.x, y = event.motion.y;
        else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
            x = event.button.x, y = event.button.y;
        const bool leave = event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
        if (guitar_->event(event, x / scale_, y / scale_) || leave) guitar_->close(saves_.player()), saves_.quick_save();
        return;
    }
    if (typing_) {
        // the catch box can still be clicked away with the chat open
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT && state_ == State::Show)
            clicked_ = true;
        if (event.type == SDL_EVENT_TEXT_INPUT) {
            for (const char* c = event.text.text; *c; ++c)
                if (*c >= 32 && *c < 127 && typed_.size() < 164) typed_ += *c;
        } else if (event.type == SDL_EVENT_KEY_DOWN) {
            if (event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) {
                // copy and cut take the whole line
                if ((event.key.key == SDLK_C || event.key.key == SDLK_X) && !typed_.empty()) {
                    SDL_SetClipboardText(typed_.c_str());
                    if (event.key.key == SDLK_X) typed_.clear();
                }
                if (event.key.key == SDLK_V) {
                    char* text = SDL_GetClipboardText();
                    for (const char* c = text; c && *c && typed_.size() < 164; ++c) {
                        if (*c >= 32 && *c < 127) typed_ += *c;
                        else if ((*c == '\n' || *c == '\t') && !typed_.empty() && typed_.back() != ' ') typed_ += ' ';
                    }
                    SDL_free(text);
                }
            }
            if (event.key.key == SDLK_ESCAPE) typing_ = false;
            if (event.key.key == SDLK_BACKSPACE && !typed_.empty()) typed_.pop_back();
            if (event.key.key == SDLK_RETURN) {
                send_message();
                typing_ = false;
            }
        }
        return;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        const int code = godot_scancode(SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false));
        if (shop_->is_open() && (event.key.key == SDLK_ESCAPE || is("interact", code))) {
            shop_->close();
            return;
        }
        if (event.key.key == SDLK_ESCAPE && touch_) {
            // under thumbs the pause menu is a page of the backpack
            open_backpack(Backpack::Players);
            return;
        }
        if (event.key.key == SDLK_ESCAPE) {
            paused_ = !paused_;
            if (paused_) pause_->open(session_.active(), session_.active() ? session_.code() : std::string(),
                                      session_.hosting() ? session_.port() : 0);
            primary_ = secondary_ = false;
            keys_.clear();
            return;
        }
        if (paused_ || in_menu()) return;
        keys_.insert(code);
        if (event.key.key == SDLK_RETURN) {
            typing_ = true;
            hidden_ = false;  // never a chat box nobody can see
            typed_.clear();
            keys_.clear();
        }
        if (!requests_.empty() && (event.key.key == SDLK_Y || event.key.key == SDLK_N)) {
            session_.answer(requests_.front().first, event.key.key == SDLK_Y);
            requests_.erase(requests_.begin());
        }
        if (is("chicago_mute", code)) toggle_voice_mute();
        if (event.key.key >= SDLK_1 && event.key.key <= SDLK_5) hold_slot(int(event.key.key - SDLK_1));
        // QoL: the use and jump keys close the catch box too, not only a click
        if (state_ == State::Show && (is("interact", code) || is("move_jump", code))) {
            clicked_ = true;
            return;
        }
        if (is("move_jump", code)) jump_ = true;
        if (is("interact", code)) interact();
        if (is("hide_hud", code)) hidden_ = !hidden_;
        if (is("bark", code)) utter(voice_kind());
        if (is("kiss", code)) utter(3);
        if (event.key.scancode == SDL_SCANCODE_V) prop_menu_ = !prop_menu_, sound(sfxMenuA, -4);  // "build"
        if (event.key.key == SDLK_F5 && !in_menu()) {
            if (zoom_ > 0.5f) third_zoom_ = zoom_, zoom_ = arm_ = 0;
            else zoom_ = third_zoom_;
        }
        if (event.key.scancode == SDL_SCANCODE_N && !in_menu()) {
            toggle_freecam();
        }
    }
    if (shop_->is_open() && !paused_ &&
        (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP)) {
        if (event.button.button != SDL_BUTTON_LEFT) return;
        shop_->motion(shop_x(event.button.x / scale_), shop_y(event.button.y / scale_));
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) shop_->press();
        else if (shop_->release(saves_.player(), saves_.game())) saves_.quick_save(), tell_wallet();
        if (const std::string said = shop_->take_notice(); !said.empty()) notify(said);
        return;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        if (paused_) {
            if (event.button.button != SDL_BUTTON_LEFT) return;
            pause_->motion(event.button.x / scale_, event.button.y / scale_, width_, height_);
            pause_->press(true);
            return;
        }
        // right-click on a hotbar slot: the item there is (un)starred
        if (event.button.button == SDL_BUTTON_RIGHT && !hidden_ && !wants_mouse_capture()) {
            if (const int slot = hud_->slot_at(event.button.x / scale_, event.button.y / scale_, width_, height_); slot >= 0) {
                if (const Variant* hotbar = saves_.player().find("hotbar"))
                    for (const auto& [key, value] : hotbar->pairs())
                        if (key.as_int() == slot && value.as_int() != 0) {
                            if (const std::string said = Backpack::toggle_favourite(saves_.player(), value.as_int()); !said.empty())
                                notify(said), saves_.quick_save();
                        }
                return;
            }
        }
        // with the cursor free, the HUD's buttons take the click
        if (event.button.button == SDL_BUTTON_LEFT && !hidden_ && !wants_mouse_capture() &&
            state_ != State::Reeling) {
            if (mic_shown() && mic_button().contains(event.button.x / scale_, event.button.y / scale_)) {
                sound(sfxMenuA, -4);
                // push to talk: held, it talks (muted, pressing unmutes too). open mic: it mutes
                const bool hold = options_.choice[kVoiceMode] != 1;
                if (!hold || voice_muted_) toggle_voice_mute();
                mic_held_ = hold;
                return;
            }
            int slot = 0;
            switch (hud_->click(event.button.x / scale_, event.button.y / scale_, width_, height_, slot)) {
            case Hud::Click::Slot: hold_slot(slot); return;
            case Hud::Click::Menu:
                if (slot == 0) open_backpack(Backpack::Inventory);
                else if (slot == 1) bait_->open(), sound(sfxRustle, 0);
                else if (slot == 2) prop_menu_ = !prop_menu_, sound(sfxMenuA, -4);
                else if (slot == 3) wheel_ = true;
                else toggle_freecam();  // the camera
                return;
            case Hud::Click::None: break;
            }
        }
        if (event.button.button == SDL_BUTTON_LEFT) {
            if (state_ == State::Reeling) pop_star(event.button.x / scale_, event.button.y / scale_);
            primary_ = clicked_ = true;  // the click still goes through to the reel, like the original
        }
        if (event.button.button == SDL_BUTTON_RIGHT) secondary_ = true;
        if (event.button.button == SDL_BUTTON_MIDDLE) mouse_look_ = true;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && paused_ && event.button.button == SDL_BUTTON_LEFT) {
        pause_->motion(event.button.x / scale_, event.button.y / scale_, width_, height_);
        pause_action(pause_->release());
        return;
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL && !paused_ && shop_->is_open()) {
        shop_->scroll(event.wheel.y > 0 ? -1 : 1);
        return;
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL && !paused_ && state_ != State::Reeling) {
        const float y = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
        zoom_ = std::clamp(zoom_ + (y > 0 ? -0.5f : 0.5f), 0.0f, 20.0f);
    }
    if (event.type == SDL_EVENT_MOUSE_MOTION && captured_ && wants_mouse_capture()) {
        // Godot measures the motion in its 1920 by 1080 units, not window pixels
        const float per_pixel = options_.slider[kSensitivity] / 1000.0f * kPi / 180 / std::max(scale_, 0.1f);
        const int invert = options_.choice[kInvert];
        const float ix = invert == 1 || invert == 3 ? -1.0f : 1.0f, iy = invert >= 2 ? -1.0f : 1.0f;
        if (!eyes_on_line()) camera_yaw_ -= event.motion.xrel * per_pixel * ix;
        camera_pitch_ = std::clamp(camera_pitch_ - event.motion.yrel * per_pixel * iy, -80 * kPi / 180, 80 * kPi / 180);
    }
}

const Exit* Game::exit_here() const {
    for (const Exit& e : level_.exits)
        if (e.box.contains(body_.position, 0.6f)) return &e;
    return nullptr;
}

const Level::Npc* Game::npc_here() const {
    // a portable bait station brings its own seller
    for (const Placed* one : props_here())
        if (const Placed& p = *one; p.code == "portable_bait" && length(p.at + Vec3{0, 1, 0} - body_.position) < 2.5f) {
            // npc_sell_small one up and half a turn round from the prop
            const Xform npc = Xform::yaw(p.yaw + kPi, p.at + Vec3{0, 1, 0});
            const Xform inner = Xform::yaw(kPi / 2, {0, -1, 0}) *
                                Xform{{-0.1306f, 0, 0}, {0, 0.1306f, 0}, {0, 0, -0.1306f}, {0, 0.239774f, 0}};
            const Xform base = npc * inner;
            portable_ = {"sell_alt", npc.o, true, true, npc({0.374f, 0.063f, 2.7f}),
                         npc.turn({-0.527032f, -0.142836f, -0.837756f}), {base.x, base.y, base.z, base.o}};
            return &portable_;
        }
    for (const Level::Npc& n : level_.npcs)
        if (length(n.at - body_.position) < 2.5f) return &n;
    return nullptr;
}

void Game::interact() {
    if (state_ != State::Walking) return;
    if (const Placed* raft = island_here()) {
        const std::string name = raft->code;
        const Return back{zone_, raft->at + Vec3{0, 1.257f, 0}, mover_.entry};  // at the flag, the server has the same
        doors_.start([this, name, back] {
            if (returns_.size() >= 16) returns_.erase(returns_.begin());
            returns_.push_back(back);
            warp(name + "_zone", name + "_entrance");
            saves_.quick_save();
        });
        return;
    }
    if (tank_here()) return use_tank();
    if (Placed* buddy = buddy_here()) return use_buddy(*buddy);
    if (const std::string lantern = refuel_prompt(); !lantern.empty()) {
        if (lantern == "TAKE LANTERN") return take_lantern(lantern_here()->ref);
        pour_nearby();
        return;
    }
    if (const Spot* treasure = treasure_here()) return dig_up(treasure->at);
    if (const Exit* exit = exit_here()) {
        const Variant* money = saves_.player().find("money");
        if (exit->cash > -1 && (money ? money->as_int() : 0) < exit->cash) {
            notify("You must make at least $1 from fish before you're allowed to leave!");
            return;
        }
        if (!std::filesystem::exists(game_ + ".chicago_export/zones/" + exit->zone + "/zone.txt")) {
            notify("That place isn't in Chicago yet.");
            return;
        }
        const std::string zone = exit->zone, spawn = exit->spawn;  // loading frees the exit
        const std::string from = zone_;
        doors_.start([this, zone, spawn, from] {
            // out of a place a flag led to: exactly back to that flag
            const bool flag = spawn == "boat_exit" && !returns_.empty();
            const Return back = flag ? returns_.back() : Return{};
            if (flag) returns_.pop_back();
            // the way out of the tutorial arrives at the main spawn
            warp(flag ? back.zone : zone, from == "tutorial_zone" ? "start" : spawn);
            if (spawn == "lighthouse_foot") {  // facing out, seen from outside
                yaw_ = 1.5707963f, camera_yaw_ = -1.5707963f;
                place_camera(), build_actors();
            }
            if (spawn == "boat_exit") {
                if (flag) body_.position = safe_ = back.at, mover_.entry = back.entry;
                moved_to(spawn, &body_.position);
                place_camera(), build_actors();
            }
            saves_.quick_save();
        });
        return;
    }
    if (const Level::Npc* n = npc_here()) {
        keys_.clear();
        primary_ = secondary_ = false;
        if (!shop_->open(n->shop, saves_.player())) return notify("That isn't in Chicago yet.");
        talking_ = *n;
        talking_open_ = true;
    } else if (bin_here()) {
        use_bin();
    }
}

void Game::utterance(int kind, const std::string& species, float volume_db, float pitch, float pan) {
    const bool dog = species == "species_dog";
    // sound_manager: each kind's max_db, a little higher or lower each time
    constexpr float kLoud[]{-12, -9, -12, -6};
    const bool rabbit = species == "species_rabbit" || species == "species_lop" || species == "species_bunny" ||
                        species == "species_lop_bunny";
    const float range = kind == 0 ? 1.25f : 1.1f;
    const int which = kind == 3   ? sounds_[sfxKiss]
                      : rabbit    ? rabbit_voice_[std::size_t(kind)]
                                  : sounds_[std::size_t((dog ? sfxWoof : sfxMeow) + kind)];
    audio_.play(which, heard(0.2f, kLoud[kind]) + volume_db, Audio::kSfx,
                pitch * std::uniform_real_distribution<float>(1 / range, range)(random_), pan);
}

void Game::utter(int kind) {
    if (paused_ || in_menu()) return;
    // as fast as it can be tapped, but not stacked on itself: five a second
    if (frame_count_ - uttered_at_ < 12) return;
    uttered_at_ = frame_count_;
    constexpr const char* kFace[]{"bark", "growl", "whine", "kiss"};
    input_.face = kFace[kind], face_frames_ = kind == 3 ? 60 : 30;
    if (kind == 3) anim_.land = std::min(anim_.land + 0.2f, 1.0f), mood("kiss", body_.position, yaw_);
    ++uttered_, utterance_ = kind;
    utterance(kind, appearance().species, 0);
}

void Game::pause_action(PauseMenu::Action action) {
    switch (action) {
    case PauseMenu::Action::Resume: paused_ = false; break;
    case PauseMenu::Action::Settings: settings_ = true; break;
    case PauseMenu::Action::Spawn:
        paused_ = false;
        notify("returning to spawn");  // _return_to_spawn
        doors_.start([this] { warp("main_zone", "return_spawn"); });
        break;
    case PauseMenu::Action::Save:
        saved_ = saves_.quick_save();
        paused_ = false;
        break;
    case PauseMenu::Action::Invite:
        SDL_SetClipboardText(session_.code().c_str());
        notify("Lobby code copied: " + session_.code());
        break;
    case PauseMenu::Action::Quit: quit_ = true, saved_ = saves_.quick_save(); break;
    case PauseMenu::Action::QuitDesktop: close_ = true; break;
    case PauseMenu::Action::None: break;
    }
}

}  // namespace chicago
