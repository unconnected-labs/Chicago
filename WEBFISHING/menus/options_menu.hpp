// Scenes/Singletons/OptionsMenu: the settings window, its three tabs, the dropdowns
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "audio/audio.hpp"
#include "menus/options.hpp"
#include "render/renderer.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"

namespace chicago {

class OptionsMenu {
public:
    // `saved` is what the game is running with
    OptionsMenu(Renderer& renderer, Audio& audio, const std::string& game_dir, Options& saved,
                std::function<void()> on_apply);

    void resize(float scale, float pixels_w, float pixels_h);
    // a phone: no window, mouse or keys to set
    void for_thumbs() { thumbs_ = true; }
    void open();
    bool is_open() const { return open_; }

    // mouse positions are in window pixels
    void update(float dt, float mouse_x, float mouse_y, bool mouse_down);
    void press(float mouse_x, float mouse_y);
    void release(float mouse_x, float mouse_y);
    void wheel(float mouse_x, float mouse_y, float steps);  // steps > 0: up
    void key(int godot_scancode);
    void back();  // a controllers B: out of the list, then out
    // ours: the player's name, which Steam gave the original
    void set_name(std::string* name, std::function<void()> changed) { name_ = name, renamed_ = std::move(changed); }
    bool wants_text() const { return open_ && naming_; }
    void text_input(const char* utf8);
    void edit_key(int sdl_keycode);
    void draw(std::vector<Quad>& out);

    // for captures and tests: main, main_bottom, controls, controls_bottom, misc
    bool show(const std::string& state);

    // centres of widgets in window pixels, for tests
    enum class Part { Tab, Close, Reset, Apply, Dropdown, DropdownItem, SliderTrack, KeyButton, Deny, Confirm };
    bool locate(Part part, int index, float& x, float& y) const;
    const Options& selection() const { return selected_; }
    const Remap& remap() const { return remap_; }

private:
    bool thumbs_ = false;
    int choices_of(int choice) const;
    std::string label_of(int choice, int item) const;
    std::vector<std::string> mics_{""};  // "" first: the default
    static constexpr int kTabs = 3;
    enum class Kind { None, Tab, Close, Reset, Apply, Dropdown, Item, Slider, Key, Scrollbar, Deny, Confirm, Name };
    struct Hit {
        Kind kind = Kind::None;
        int index = 0;
        bool operator==(const Hit&) const = default;
    };
    enum class Row { Choice, Slider, Key, Heading, Gap, Text, Name };
    struct Line {
        Row type;
        int id;        // choice, slider or key index
        float y, h;    // within the scrolled content
    };
    struct Layout {
        Rect panel, view;  // the window and the scrolled area
        std::vector<Line> lines;
        float content = 0;  // height of everything in the tab
    };

    Layout layout() const;
    Rect line_rect(const Layout& l, const Line& line) const;
    Rect control_rect(const Layout& l, const Line& line) const;
    Rect tab_rect(const Layout& l, int tab) const;
    Rect close_rect(const Layout& l) const;
    Rect reset_rect(const Layout& l) const;
    Rect apply_rect(const Layout& l) const;
    Rect confirm_panel() const;
    Rect confirm_button(int index) const;
    Rect popup_rect(const Layout& l) const;
    Rect item_rect(const Layout& l, int item) const;
    Rect scroll_grabber(const Layout& l) const;
    Hit hit(float x, float y) const;  // virtual units
    float max_scroll(const Layout& l) const;
    void clamp_scroll();

    void select_saved();
    void apply(bool deny);
    void deny();
    void reset();
    void end_naming();
    void activate(Hit hit);
    void slide(float x);

    void text(std::vector<Quad>& out, const Font& font, const std::string& s, float x, float y, Color color) const;
    void centred(std::vector<Quad>& out, const std::string& s, Rect r, Color color) const;
    void button(std::vector<Quad>& out, Rect r, Hit me, const std::string& label, bool toggled = false) const;

    Renderer& renderer_;
    Audio& audio_;
    std::string game_;
    Options& saved_;
    Options selected_;
    Remap remap_;
    std::function<void()> on_apply_;
    std::string* name_ = nullptr;
    std::function<void()> renamed_;
    bool naming_ = false;

    std::unique_ptr<Font> font_;
    bool alt_font_ = false;
    TextureId grabber_ = 0, arrow_ = 0;
    std::array<int, 3> sounds_{};

    float scale_ = 1, width_ = 1920, height_ = 1080;
    float mouse_x_ = 0, mouse_y_ = 0;  // virtual units
    bool open_ = false;
    int tab_ = 0;
    std::array<float, kTabs> scroll_{};
    Hit hovered_, pressed_;
    int dropdown_ = -1;           // open popup's choice
    float drag_offset_ = 0;       // scrollbar
    bool confirming_ = false;
    int countdown_ = 0, old_resolution_ = 9;
    float second_ = 0;
};

}  // namespace chicago
