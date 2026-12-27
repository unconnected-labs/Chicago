#include "render/text.hpp"
#include "core/packs.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace chicago {

Font::Font(Renderer& renderer, const std::string& path, int size, int extra_spacing, float scale)
    : renderer_(renderer), scale_(scale), extra_(float(extra_spacing)) {
    if (FT_Init_FreeType(&library_) || FT_New_Face(library_, packs::resolve(path).c_str(), 0, &face_) ||
        FT_Set_Pixel_Sizes(face_, 0, static_cast<FT_UInt>(size * scale)))
        throw std::runtime_error("cannot load font " + path);
    // like Godot, the metrics of the rasterised size, scaled back up
    ascent_ = int(face_->size->metrics.ascender >> 6);
    height_ = float(ascent_ - int(face_->size->metrics.descender >> 6)) / scale;

    std::vector<std::uint8_t> pixels;
    int pen_x = 0, pen_y = 0, row = 0;
    for (int i = 0; i < kCount; ++i) {
        Glyph& g = glyphs_[i];
        g.index = FT_Get_Char_Index(face_, FT_ULong(kFirst + i));
        if (FT_Load_Glyph(face_, g.index, FT_LOAD_DEFAULT)) continue;
        g.advance = float(face_->glyph->advance.x) / 64.0f;
        if (FT_Render_Glyph(face_->glyph, FT_RENDER_MODE_NORMAL)) continue;
        const FT_Bitmap& bitmap = face_->glyph->bitmap;
        g.w = int(bitmap.width);
        g.h = int(bitmap.rows);
        g.left = face_->glyph->bitmap_left;
        g.top = face_->glyph->bitmap_top;
        if (pen_x + g.w + 1 > atlas_w_) {
            pen_x = 0;
            pen_y += row + 1;
            row = 0;
        }
        g.u = pen_x;
        g.v = pen_y;
        pen_x += g.w + 1;
        row = std::max(row, g.h);
        atlas_h_ = std::max(atlas_h_, pen_y + row + 1);
        pixels.resize(std::size_t(atlas_w_) * atlas_h_ * 4, 0);
        for (int y = 0; y < g.h; ++y)
            for (int x = 0; x < g.w; ++x) {
                std::uint8_t* out = &pixels[(std::size_t(g.v + y) * atlas_w_ + g.u + x) * 4];
                out[0] = out[1] = out[2] = 255;
                out[3] = bitmap.buffer[y * bitmap.pitch + x];
            }
    }
    atlas_ = renderer.load_rgba(pixels.data(), std::uint32_t(atlas_w_), std::uint32_t(atlas_h_));
}

Font::~Font() {
    renderer_.release(atlas_);
    FT_Done_Face(face_);
    FT_Done_FreeType(library_);
}

const Font::Glyph& Font::glyph(unsigned char ch) const {
    return glyphs_[ch >= kFirst && ch < kFirst + kCount ? ch - kFirst : '?' - kFirst];
}

float Font::kerning(unsigned previous, unsigned next) const {
    FT_Vector kern{};
    if (previous && next) FT_Get_Kerning(face_, previous, next, FT_KERNING_DEFAULT, &kern);
    return float(kern.x) / 64.0f;
}

// like DynamicFont, the extra spacing does not count after the last character
float Font::width(const std::string& text) const {
    if (text.empty()) return 0.0f;
    float pen = 0;
    unsigned previous = 0;
    for (unsigned char ch : text) {
        const Glyph& g = glyph(ch);
        pen += kerning(previous, g.index) + g.advance + extra_ * scale_;
        previous = g.index;
    }
    return pen / scale_ - extra_;
}

void Font::draw(std::vector<Quad>& out, const std::string& text, float x, float y, Color color) const {
    const float left = std::floor(x), top = std::floor(y);
    float pen = 0;
    unsigned previous = 0;
    for (unsigned char ch : text) {
        const Glyph& g = glyph(ch);
        pen += kerning(previous, g.index);
        previous = g.index;
        if (g.w && g.h) {
            Quad q{atlas_, left + float(std::lround(pen) + g.left), top + float(ascent_ - g.top), float(g.w), float(g.h)};
            q.tint = color;
            q.u0 = float(g.u) / atlas_w_;
            q.u = float(g.u + g.w) / atlas_w_;
            q.v0 = float(g.v) / atlas_h_;
            q.v1 = float(g.v + g.h) / atlas_h_;
            out.push_back(q);
        }
        pen += g.advance + extra_ * scale_;
    }
}

}  // namespace chicago
