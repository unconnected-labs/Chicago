// the half of the renderer that no graphics API is in
#include "render/renderer.hpp"

#include "core/jobs.hpp"
#include "core/packs.hpp"
#include "render/gpu.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace chicago {
namespace {

struct Picture {
    std::vector<std::uint8_t> pixels;
    std::uint32_t w = 0, h = 0;
    std::string error;
};

// touches nothing shared, so it may run on any thread
Picture decode_png(const std::string& path) {
    Picture out;
    SDL_Surface* loaded = SDL_LoadPNG(packs::resolve(path).c_str());
    // our own extras may be left out of a copy of the source
    if (!loaded && path.find("engine/assets/") != std::string::npos) return out.w = out.h = 1, out.pixels.assign(4, 0), out;
    if (!loaded) return out.error = path + ": " + SDL_GetError(), out;
    SDL_Surface* rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (!rgba) return out.error = SDL_GetError(), out;
    out.w = std::uint32_t(rgba->w), out.h = std::uint32_t(rgba->h);
    out.pixels.resize(std::size_t(out.w) * out.h * 4);
    for (int y = 0; y < rgba->h; ++y)
        std::memcpy(&out.pixels[std::size_t(y) * out.w * 4],
                    static_cast<const std::uint8_t*>(rgba->pixels) + y * rgba->pitch, std::size_t(out.w) * 4);
    SDL_DestroySurface(rgba);
    return out;
}

// halved until no side is over `most`
void shrink(Picture& p, std::uint32_t most) {
    while (p.error.empty() && std::max(p.w, p.h) > most) {
        const std::uint32_t w = std::max(p.w / 2, 1u), h = std::max(p.h / 2, 1u);
        for (std::uint32_t y = 0; y < h; ++y)
            for (std::uint32_t x = 0; x < w; ++x)
                std::memcpy(&p.pixels[(std::size_t(y) * w + x) * 4], &p.pixels[(std::size_t(y * 2) * p.w + x * 2) * 4], 4);
        p.w = w, p.h = h;
        p.pixels.resize(std::size_t(w) * h * 4);
        p.pixels.shrink_to_fit();
    }
}

// BC1: each 4 by 4 keeps two 16-bit colours and picks among them
std::vector<std::uint8_t> compress_bc1(const Picture& p) {
    const std::uint32_t across = (p.w + 3) / 4, down = (p.h + 3) / 4;
    std::vector<std::uint8_t> out(std::size_t(across) * down * 8);
    auto pack = [](const int* c) {
        return std::uint16_t(((c[0] * 31 + 127) / 255) << 11 | ((c[1] * 63 + 127) / 255) << 5 | ((c[2] * 31 + 127) / 255));
    };
    for (std::uint32_t by = 0; by < down; ++by)
        for (std::uint32_t bx = 0; bx < across; ++bx) {
            const std::uint8_t* px[16];
            for (int i = 0; i < 16; ++i) {
                const std::uint32_t x = std::min(bx * 4 + i % 4, p.w - 1), y = std::min(by * 4 + i / 4, p.h - 1);
                px[i] = &p.pixels[(std::size_t(y) * p.w + x) * 4];
            }
            // the two colours farthest apart, of those that show at all
            int lo[3]{}, hi[3]{}, far = -1;
            bool holes = false;
            for (int i = 0; i < 16; ++i) {
                if (px[i][3] < 128) { holes = true; continue; }
                for (int j = i; j < 16; ++j) {
                    if (px[j][3] < 128) continue;
                    int d = 0;
                    for (int c = 0; c < 3; ++c) d += (px[i][c] - px[j][c]) * (px[i][c] - px[j][c]);
                    if (d > far) {
                        far = d;
                        for (int c = 0; c < 3; ++c) lo[c] = px[i][c], hi[c] = px[j][c];
                    }
                }
            }
            std::uint16_t a = pack(lo), b = pack(hi);
            // which is larger says the mode: four colours, or three and a hole
            if (holes ? a > b : a < b) std::swap(a, b);
            int palette[4][3];
            auto unpack = [](std::uint16_t v, int* c) {
                c[0] = (v >> 11) * 255 / 31, c[1] = ((v >> 5) & 63) * 255 / 63, c[2] = (v & 31) * 255 / 31;
            };
            unpack(a, palette[0]), unpack(b, palette[1]);
            const bool four = a > b;
            for (int c = 0; c < 3; ++c) {
                palette[2][c] = four ? (2 * palette[0][c] + palette[1][c]) / 3 : (palette[0][c] + palette[1][c]) / 2;
                palette[3][c] = four ? (palette[0][c] + 2 * palette[1][c]) / 3 : 0;
            }
            std::uint32_t picks = 0;
            for (int i = 0; i < 16; ++i) {
                int best = 3;
                if (px[i][3] >= 128) {
                    int nearest = 1 << 30;
                    for (int k = 0; k < (four ? 4 : 3); ++k) {
                        int d = 0;
                        for (int c = 0; c < 3; ++c) d += (px[i][c] - palette[k][c]) * (px[i][c] - palette[k][c]);
                        if (d < nearest) nearest = d, best = k;
                    }
                }
                picks |= std::uint32_t(best) << (i * 2);
            }
            std::uint8_t* to = &out[(std::size_t(by) * across + bx) * 8];
            to[0] = std::uint8_t(a), to[1] = std::uint8_t(a >> 8), to[2] = std::uint8_t(b), to[3] = std::uint8_t(b >> 8);
            for (int i = 0; i < 4; ++i) to[4 + i] = std::uint8_t(picks >> (i * 8));
        }
    return out;
}

Pixels pixels_of(const Picture& p, bool mipmaps) {
    if (!p.error.empty()) throw std::runtime_error(p.error);
    Pixels out;
    out.data = p.pixels.data(), out.bytes = p.pixels.size(), out.width = p.w, out.height = p.h;
    out.mipmaps = mipmaps;
    return out;
}

}  // namespace

std::uint64_t Renderer::window_flags(bool opengl) {
    if (!opengl) return SDL_WINDOW_VULKAN;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    return SDL_WINDOW_OPENGL;
}

Renderer::Renderer(SDL_Window* window, const std::string& shader_dir, bool allow_cpu)
    : gpu_(SDL_GetWindowFlags(window) & SDL_WINDOW_OPENGL ? make_opengl(window, shader_dir)
                                                          : make_vulkan(window, shader_dir, allow_cpu)) {
    const std::uint32_t white = 0xFFFFFFFF;
    load_rgba(&white, 1, 1);
    SDL_Log("drawing with %s", gpu_->name());
}

Renderer::~Renderer() { destroy_world(); }

TextureId Renderer::load_rgba(const void* pixels, std::uint32_t width, std::uint32_t height) {
    Pixels p;
    p.data = pixels, p.bytes = std::size_t(width) * height * 4, p.width = width, p.height = height;
    return gpu_->add({&p, 1}).front();
}

TextureId Renderer::load_png(const std::string& path) {
    const Picture picture = decode_png(path);
    const Pixels p = pixels_of(picture, false);
    return gpu_->add({&p, 1}).front();
}

std::vector<TextureId> Renderer::load_compressed(const std::vector<std::string>& paths) {
    const bool blocks = gpu_->block_compression();
    std::vector<Picture> pictures(paths.size());
    std::vector<std::vector<std::uint8_t>> packed(paths.size());
    Jobs::shared().each(paths.size(), [&](std::size_t i) {
        pictures[i] = decode_png(paths[i]);
        if (lean_) shrink(pictures[i], 512);
        if (pictures[i].error.empty() && blocks) packed[i] = compress_bc1(pictures[i]);
    });
    std::vector<TextureId> out;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        Pixels p = pixels_of(pictures[i], false);
        p.smooth = true;
        if (blocks) p.data = packed[i].data(), p.bytes = packed[i].size(), p.bc1 = true;
        out.push_back(gpu_->add({&p, 1}).front());
    }
    return out;
}

std::vector<TextureId> Renderer::world_textures(const std::vector<std::pair<std::string, bool>>& wanted) {
    std::vector<std::pair<std::string, bool>> missing;
    for (const auto& key : wanted)
        if (!texture_cache_.count(key) && std::find(missing.begin(), missing.end(), key) == missing.end())
            missing.push_back(key);
    std::vector<Picture> pictures(missing.size());
    Jobs::shared().each(missing.size(), [&](std::size_t i) {
        pictures[i] = decode_png(missing[i].first);
        if (lean_) shrink(pictures[i], 512);
    });
    std::vector<Pixels> send;
    for (std::size_t i = 0; i < missing.size(); ++i) send.push_back(pixels_of(pictures[i], missing[i].second));
    const std::vector<TextureId> ids = gpu_->add(send);
    for (std::size_t i = 0; i < missing.size(); ++i) texture_cache_[missing[i]] = ids[i];
    std::vector<TextureId> out;
    for (const auto& key : wanted) out.push_back(texture_cache_.at(key));
    return out;
}

void Renderer::release(TextureId id) { gpu_->release(id); }
void Renderer::set_vsync(bool on) { gpu_->set_vsync(on); }
VkExtent2D Renderer::extent() const { return gpu_->extent(); }

}  // namespace chicago
