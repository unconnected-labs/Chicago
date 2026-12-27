// the 3D bag and tackle box behind the menus
#pragma once
#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "render/renderer.hpp"
#include "hud/ui.hpp"

namespace chicago {

class BagArt {
public:
    // the tackle box opening, a frame for every refresh of a 180 hz scren
    static constexpr int kOpenFrames = 125;
    // seconds drawn past the last step, so a fast screen does not see 60 a second
    void set_ahead(float seconds) { ahead_ = seconds; }
    // reads an animation's frames ahead, so playing it does not touch the disk
    void preload(Renderer& renderer, const std::string& game_dir, const std::string& anim, int frames) {
        std::vector<std::string> wanted;
        for (int i = 0; i < frames; i += i + 1 < frames ? std::min(stride(renderer), frames - 1 - i) : 1) {
            const std::string path = path_of(game_dir, anim, i);
            if (!textures_.count(path) && std::filesystem::exists(path)) wanted.push_back(path);
        }
        const std::vector<TextureId> made = renderer.load_compressed(wanted);
        for (std::size_t i = 0; i < wanted.size(); ++i) textures_[wanted[i]] = made[i];
    }
    // `seconds` is the animation's lenght at the speed the original plays it
    void play(const std::string& anim, int frames, float seconds) {
        anim_ = anim, frames_ = frames, seconds_ = seconds, time_ = 0, direction_ = 1;
    }
    float time() const { return time_; }  // seconds into it
    void reverse() { time_ = std::min(time_, seconds_), direction_ = -1; }
    void step(bool shown) {
        time_ = std::clamp(time_ + direction_ / 60.0f, 0.0f, seconds_);
        alpha_ += ((shown ? 1.0f : 0.0f) - alpha_) * 0.12f;
    }
    void draw(std::vector<Quad>& out, Renderer& renderer, const std::string& game_dir, float width, float height) {
        if (alpha_ <= 0.05f || anim_.empty()) return;
        const int at = std::clamp(
            int((time_ + direction_ * ahead_) / seconds_ * float(frames_ - 1) + 0.5f), 0, frames_ - 1);
        const int frame = at == frames_ - 1 ? at : at - at % stride(renderer);  // it rests on the last
        const TextureId art = frame_texture(renderer, path_of(game_dir, anim_, frame));
        if (!art) return;
        // the frames are the middle of a 1280 by 720 scren
        Quad q = box_quad(art, {width * 212 / 1280, 0, width * 856 / 1280, height}, 1);
        q.tint.a *= alpha_;
        out.push_back(q);
    }

private:
    // a phone holds one frame in four: at its 30 to 60 a second the rest are never seen
    static int stride(const Renderer& renderer) { return renderer.lean() ? 4 : 1; }
    static std::string path_of(const std::string& game_dir, const std::string& anim, int frame) {
        return game_dir + "/.chicago_export/bags/" + anim + "_" + std::to_string(frame) + ".png";
    }
    TextureId frame_texture(Renderer& renderer, const std::string& path) {
        auto found = textures_.find(path);
        if (found == textures_.end())
            found = textures_.emplace(path, std::filesystem::exists(path) ? renderer.load_compressed({path})[0] : 0).first;
        return found->second;
    }
    std::map<std::string, TextureId> textures_;
    std::string anim_;
    int frames_ = 1;
    float seconds_ = 1, time_ = 0, direction_ = 1, alpha_ = 0, ahead_ = 0;
};

}  // namespace chicago
