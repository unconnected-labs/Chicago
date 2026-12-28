// Letters: the inbox tab (HUD/Inbox/inbox.gd), writing one (letter_popup.gd)
#pragma once
#include <SDL3/SDL.h>

#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "save/game_data.hpp"
#include "render/renderer.hpp"
#include "render/text.hpp"
#include "hud/ui.hpp"
#include "core/variant.hpp"

namespace chicago {

class Letters {
public:
    struct Recipient { std::uint64_t id; std::string name; };
    // what the game has to do after a click or a key
    struct Result {
        bool used = false;     // the event went no further
        bool changed = false;  // the save
        std::uint64_t to = 0;  // someone to post `post` to
        Variant post;
        std::string notice;
    };
    Letters(Renderer& renderer, const std::string& game_dir);

    void set_scale(float scale);
    // for tests: the middle of a button, false if the page has none such
    bool center(const std::string& kind, const Variant& player, const GameData& game, float width, float height,
                float& x, float& y, int nth = 0) const;
    // everyone a letter can go to, the player first
    // you come first, then everyone a letter can go to
    void set_people(std::vector<Recipient> people) { people_ = std::move(people); }
    bool writing() const { return page_ != Page::List; }  // a paper is up
    void shut() { page_ = Page::List, doomed_ = -1, open_ = 0; }
    bool on_create(float x, float y, const Variant& player, const GameData& game, float width, float height) const;
    // (x, y) is the mouse in virtual units
    Result event(const SDL_Event& event, float x, float y, Variant& player, const GameData& game, float width,
                 float height);
    void draw(std::vector<Quad>& out, const Variant& player, const GameData& game, float x, float y, float width,
              float height);

    // smth came through the post: a letter, or word of one of ours
    Result receive(const Variant& post, std::uint64_t from, const std::string& from_name, Variant& player,
                   const GameData& game, bool closed);

private:
    enum class Page { List, Write, Gifts, Read };
    struct Button { std::string kind; int index; Rect rect; std::string text; };
    static std::vector<int> giftable(const Variant& player, const GameData& game);
    std::vector<Button> buttons(const Variant& player, const GameData& game, float width, float height) const;
    TextureId texture(const std::string& path);

    Renderer& renderer_;
    std::string game_;
    std::unique_ptr<Font> font_;
    std::map<std::string, TextureId> textures_;
    float scale_ = 0;
    std::vector<Recipient> people_;
    Page page_ = Page::List;
    std::string subject_, body_;
    int to_ = 0, closing_ = 0, field_ = 0, scroll_ = 0;
    int open_ = 0;  // a dropdown: 1 who to, 2 the closing
    std::set<std::int64_t> gifts_;  // inventory refs
    std::int64_t reading_ = 0;      // letter_id
    std::int64_t doomed_ = -1;      // DELETE asks twice
    std::mt19937 random_{std::random_device{}()};
};

}  // namespace chicago
