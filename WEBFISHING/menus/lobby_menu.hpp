// the title screen's lobby windows, laid out as in main_menu.tscn
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audio/audio.hpp"
#include "net/net.hpp"
#include "render/renderer.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"

namespace chicago {

struct JoinRequest {
    std::string target, code;  // target empty: find the code on this network
};

class LobbyMenu {
public:
    enum class Screen { None, Create, Tags, Join, Message, Warning, Name };

    // `name` is the player's, kept by the caller
    LobbyMenu(Renderer& renderer, Audio& audio, const std::string& game_dir, Session& session, std::string& name);

    void resize(float scale, float pixels_w, float pixels_h, bool alt_font);
    // either asks for a name first, of anyone who has not got one
    void open_create();
    void open_join();
    void set_named(std::function<void()> saved) { named_ = std::move(saved); }
    void open_tags() { open_create(), screen_ = Screen::Tags; }
    // a notice over the title screen
    void message(const std::string& text, const std::string& button = "Ok");
    void close();
    bool is_open() const { return screen_ != Screen::None; }
    Screen screen() const { return screen_; }

    // mouse positions are in window pixels
    void update(float dt, float mouse_x, float mouse_y, bool mouse_down);
    void press(float mouse_x, float mouse_y);
    void release(float mouse_x, float mouse_y);
    void wheel(float steps);
    void text_input(const char* utf8);
    void key(int sdl_keycode, bool control, const char* clipboard);
    bool wants_text() const { return is_open() && field_ != Field::None; }
    void draw(std::vector<Quad>& out);

    std::optional<LobbyConfig> take_host();
    std::optional<JoinRequest> take_join();
    bool take_cancel();  // the message's button was pressed

    // the lines of the warnings main_menu.gd shows before joining such a lobby
    static std::vector<std::string> warnings_for(unsigned tags, int cap);

private:
    std::vector<std::string> warnings_;  // still to be accepted
    std::string waiting_;                // the lobby's address
    enum class Field { None, LobbyName, PlayerName, Target, NewName };
    enum class Kind {
        None, Close, Field, Dropdown, Item, Tags, Create, Tag, Confirm, Lobby, Join, Refresh, Ok, Accept, Decline,
        Sort, ShowFilters, Filter, HideFull, MustMatch, ShowNames, Dial, Scroll, Named
    };
    struct Widget {
        Kind kind;
        int index;
        Rect rect;
        Rect clip{};  // of a scrolled widget, none when its width is zero
    };

    Rect panel() const;
    std::vector<Widget> widgets() const;  // back to front
    const Widget* at(float x, float y, const std::vector<Widget>& all) const;  // virtual units
    void activate(const Widget& w);
    std::string& field_text(Field field);
    std::string lobby_placeholder() const { return name_ + "'s Lobby"; }
    void start_join();
    bool ask_name(Screen then);  // whether it had to
    void take_name();

    // lobby_browser
    std::vector<int> listed() const;  // indices into the session's listings
    void refresh();
    float content_height(int scroller) const;  // 0 the list, 1 the filters
    Rect scroll_view(int scroller) const;
    void browser_widgets(std::vector<Widget>& out) const;
    void draw_browser(std::vector<Quad>& out);

    void text(std::vector<Quad>& out, const std::string& s, float x, float y, Color color) const;
    void centred(std::vector<Quad>& out, const std::string& s, Rect r, Color color) const;

    Renderer& renderer_;
    Audio& audio_;
    std::string game_;
    Session& session_;
    std::string& name_;
    std::string typed_;  // the name being asked for
    Screen after_ = Screen::None;
    std::function<void()> named_;
    std::unique_ptr<Font> font_;
    bool alt_font_ = false;
    TextureId knot_, arrow_, unchecked_, checked_;
    TextureId spinner_, request_icon_, dial_bg_, dial_bar_, dial_block_;
    std::unique_ptr<Font> tiny_font_;
    std::array<int, 3> sounds_{};

    Screen screen_ = Screen::None;
    Field field_ = Field::None;
    int dropdown_ = -1;  // 0 type, 1 max players, 2 request, 3 time
    std::array<int, 5> choice_{0, 11, 0, 0, 0};
    unsigned tags_ = 0;
    std::string lobby_name_, target_, message_, button_;
    // the browser's filters, sort and scrolling
    unsigned filter_tags_ = 0x3F;  // all but mature and modded
    bool filters_shown_ = false, hide_full_ = false, must_match_ = false, show_names_ = true;
    int sort_ = 0, min_players_ = 0, max_players_ = 31, pending_filter_ = -1;
    float dial_x_[2]{0, 31};  // in steps, easing towards the settings
    float scroll_[2]{};
    int dragging_ = -1;       // 0, 1: a dial, 2, 3: a scrollbar
    float searching_ = 0;     // seconds left of the loading dial
    unsigned shuffle_ = 1;
    std::optional<LobbyConfig> host_;
    std::optional<JoinRequest> join_;
    bool cancel_ = false;

    float scale_ = 1, width_ = 1920, height_ = 1080, mouse_x_ = 0, mouse_y_ = 0, time_ = 0;
    std::pair<Kind, int> hovered_{Kind::None, 0}, pressed_{Kind::None, 0};
};

}  // namespace chicago
