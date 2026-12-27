// Scenes/Menus/Main Menu/save_select.gd with its four SaveSelect slots
#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "audio/audio.hpp"
#include "render/renderer.hpp"
#include "save/saves.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"

namespace chicago {

// what one slot's button shows
struct SlotCard {
    bool used = false, selected = false;
    int fish = 0;
    Color fur{1, 0.933333f, 0.835294f, 1};
};

class SaveMenu {
public:
    SaveMenu(Renderer& renderer, Audio& audio, const std::string& game_dir, Saves& saves);

    void resize(float scale, float pixels_w, float pixels_h, bool alt_font);
    void open();
    bool is_open() const { return open_; }

    // mouse positions are in window pixels
    void update(float dt, float mouse_x, float mouse_y, bool mouse_down);
    void press(float mouse_x, float mouse_y);
    void release(float mouse_x, float mouse_y);
    void draw(std::vector<Quad>& out);
    // over everything, open or not
    void draw_saving_icon(std::vector<Quad>& out);
    // a save made elsewhere: show the icon
    void saved() { saving_.push_back(4.0f); }
    void tick(float dt) {
        time_ += dt;  // the icon pulses with it
        for (float& left : saving_) left -= dt;
        std::erase_if(saving_, [](float left) { return left <= 0; });
    }

    // for captures and tests
    void show_cards(const std::array<SlotCard, kSlots>& cards, int counting_slot, int clicks);
    const SlotCard& card(int slot) const { return cards_[slot]; }
    int saving_icons() const { return int(saving_.size()); }
    enum class Part { Slot, Reset, Close };
    void locate(Part part, int index, float& x, float& y) const;  // window pixels

private:
    static constexpr int kNone = -1, kClose = 2 * kSlots;  // 0..3 slots, 4..7 resets

    Rect panel() const;
    Rect slot_rect(int slot) const;
    Rect button_rect(int button) const;
    int hit(float x, float y) const;  // virtual units
    void activate(int button);
    void text(std::vector<Quad>& out, const std::string& s, float x, float y, Color color) const;

    Renderer& renderer_;
    Audio& audio_;
    std::string game_;
    Saves& saves_;
    std::unique_ptr<Font> font_;
    bool alt_font_ = false, open_ = false;
    TextureId paw_, can_, arrow_, saving_icon_;
    std::array<int, 3> sounds_{};
    std::array<SlotCard, kSlots> cards_{};
    std::array<int, kSlots> clicks_{};  // on the reset button, 10 clear the slot
    std::vector<float> saving_;         // seconds each icon has left
    float scale_ = 1, width_ = 1920, height_ = 1080;
    float mouse_x_ = 0, mouse_y_ = 0, time_ = 0;
    int hovered_ = kNone, pressed_ = kNone;
};

}  // namespace chicago
