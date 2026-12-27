// DynamicFont-like text: FreeType, rasterised once at the on-scren size into a glyph atlas, drawn
// as one quad per character
#pragma once
#include <array>
#include <string>
#include <vector>

#include "render/renderer.hpp"

struct FT_LibraryRec_;
struct FT_FaceRec_;

namespace chicago {

class Font {
public:
    // size and extra_spacing are in the 1920x1080 units of the orignal
    Font(Renderer& renderer, const std::string& path, int size, int extra_spacing, float scale);
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    float width(const std::string& text) const;  // in virtual units
    float height() const { return height_; }     // in virtual units
    // appends the line, its top left given in window pixels
    void draw(std::vector<Quad>& out, const std::string& text, float x, float y, Color color) const;

private:
    static constexpr int kFirst = 32, kCount = 95;
    struct Glyph { int u = 0, v = 0, w = 0, h = 0, left = 0, top = 0; unsigned index = 0; float advance = 0; };

    const Glyph& glyph(unsigned char ch) const;
    float kerning(unsigned previous, unsigned next) const;

    Renderer& renderer_;
    FT_LibraryRec_* library_ = nullptr;
    FT_FaceRec_* face_ = nullptr;
    float scale_, extra_, height_ = 0;
    int ascent_ = 0, atlas_w_ = 512, atlas_h_ = 0;
    std::array<Glyph, kCount> glyphs_{};
    TextureId atlas_ = 0;
};

}  // namespace chicago
