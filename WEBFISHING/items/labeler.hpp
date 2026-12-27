#pragma once
// Scenes/Minigames/HandLabeler: pick one thing from the bag and name it
#include <SDL3/SDL_events.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "save/game_data.hpp"
#include "render/renderer.hpp"
#include "hud/ui.hpp"
#include "core/variant.hpp"

namespace chicago {

class Labeler {
public:
    void for_thumbs() { thumbs_ = true; }  // a larger close button
    struct Result {
        bool opened_sound = false, named = false;
    };
    Labeler(Renderer& renderer, const std::string& game_dir);

    bool is_open() const { return page_ != Page::Shut; }
    void open();
    void shut() { page_ = Page::Shut; }
    // mouse in virtual units, width and height are the virtual screen
    Result event(const SDL_Event& event, float x, float y, Variant& player, const GameData& game, float width,
                 float height);
    void draw(std::vector<Quad>& out, const Variant& player, const GameData& game, float mouse_x, float mouse_y,
              float width, float height, float scale);
    // for tests: the middle of "choose", "rename", "close", "item", "confirm" or "cancel"
    bool center(const std::string& kind, const Variant& player, const GameData& game, float width, float height,
                float& x, float& y) const;

private:
    bool thumbs_ = false;
    enum class Page { Shut, Main, Pick };
    struct Button {
        std::string kind;
        std::int64_t ref = 0;
        Rect rect;
    };
    std::vector<Button> buttons(const Variant& player, const GameData& game, float width, float height) const;
    TextureId texture(const std::string& path);

    Renderer& renderer_;
    std::string game_;
    std::unique_ptr<Font> font_;
    std::map<std::string, TextureId> textures_;
    float scale_ = 0;
    Page page_ = Page::Shut;
    std::int64_t chosen_ = 0, marked_ = 0;  // the item to name, the one ticked in the grid
    std::string text_;
    bool typing_ = false;
    int scroll_ = 0;
};

}  // namespace chicago
