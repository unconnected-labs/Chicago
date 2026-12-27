// what floats over a player's head (Entities/Player/player_label and SpeechBubble)
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "render/renderer.hpp"
#include "render/text.hpp"

namespace chicago {

class Speech {
public:
    Speech(Renderer& renderer, std::string game_dir);
    void set_scale(float scale);
    // speed is PlayerData.voice_speed: hundredths of a second a letter
    void say(std::uint64_t who, const std::string& text, double speed);
    // voice chat heard: the mouth goes with no bubble, once for each syllable as its said
    void voice(std::uint64_t who, bool new_syllable);
    void rank_up(std::uint64_t who);  // level_bubble.tscn, among their bubbles
    void forget(std::uint64_t who) { speakers_.erase(who); }
    void clear() { speakers_.clear(); }
    std::vector<std::uint64_t> speakers() const {
        std::vector<std::uint64_t> out;
        for (const auto& [who, s] : speakers_) out.push_back(who);
        return out;
    }
    // one 60 hz frame, the letters said during it, to be voiced
    std::vector<std::pair<std::uint64_t, char>> step();
    int mouth(std::uint64_t who) const;  // 0 as usual, 1 and 2 talking
    // (x, y): the label's anchor on scren, in virtual units
    void draw(std::vector<Quad>& out, std::uint64_t who, const std::string& name, const std::string& title,
              float x, float y, float px);

private:
    struct Bubble {
        std::vector<bool> quiet;  // the letters of typed faces
        std::string text;  // with its own line breaks
        float wait = 0, every = 0.05f;
        int shown = 0, ticks = 0;
        bool rank = false;  // "RANK UP!"
    };
    struct Speaker {
        std::vector<Bubble> bubbles;
        int mouth = 0, mouth_frames = 0;
    };

    Renderer& renderer_;
    std::string game_;
    std::map<std::uint64_t, Speaker> speakers_;
    std::unique_ptr<Font> name_, title_, bubble_, rank_;
    TextureId arrow_ = 0;
    float scale_ = 0;
    unsigned turn_ = 0;
};

}  // namespace chicago
