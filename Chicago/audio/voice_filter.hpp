#pragma once
// what Godot 3.5.2's AudioStreamPlayer3D does to a sound before it is heard

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace chicago {

// `multiplier` is the distance's linear gain and `cutoff` is in the samples' own domain
inline std::vector<std::int16_t> godot_distance(const std::vector<std::int16_t>& in, int channels, int rate,
                                                float multiplier, float cutoff = 5000) {
    const double gain = std::max(std::pow(10.0, (1.0 - std::min(1.0f, multiplier)) * -24.0 / 20.0), 0.001);
    const double omega = 2 * 3.14159265358979323846 * std::min(double(cutoff), rate / 2.0) / rate;
    const double c = std::cos(omega), beta = std::sqrt(gain), s = std::sin(omega);
    const double a0 = (gain + 1) - (gain - 1) * c + beta * s;
    const double b0 = gain * ((gain + 1) + (gain - 1) * c + beta * s) / a0;
    const double b1 = -2 * gain * ((gain - 1) + (gain + 1) * c) / a0;
    const double b2 = gain * ((gain + 1) + (gain - 1) * c - beta * s) / a0;
    const double a1 = 2 * ((gain - 1) - (gain + 1) * c) / a0;
    const double a2 = ((gain + 1) - (gain - 1) * c - beta * s) / a0;
    // a source straight ahead reaches each of two speakers at 1/sqrt(2)
    const double level = multiplier * 0.70710678;
    std::vector<std::int16_t> out(in.size());
    for (int channel = 0; channel < channels; ++channel) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (std::size_t i = std::size_t(channel); i < in.size(); i += std::size_t(channels)) {
            const double x = in[i], y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1, x1 = x, y2 = y1, y1 = y;
            out[i] = std::int16_t(std::clamp(y * level, -32768.0, 32767.0));
        }
    }
    return out;
}

}  // namespace chicago
