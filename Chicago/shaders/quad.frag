#version 450
#ifndef OPENGL
layout(set = 0, binding = 0) uniform sampler2D image;
#endif
// params: u scale, circle, v0, v1. box: width, height, radius, mode
#ifdef OPENGL
struct Push { vec4 rect, tint, params, box, border, src, skew; };
uniform Push push;
uniform sampler2D image;
in vec2 uv;
#else
layout(push_constant) uniform Push { vec4 rect, tint, params, box, border, src, skew; } push;
layout(location = 0) in vec2 uv;
#endif
layout(location = 0) out vec4 color;

float rounded(vec2 p, vec2 half_size, float radius) {
    // mali's compiler loses the radius from the usual one-line form
    vec2 q = abs(p) - (half_size - vec2(radius));
    vec2 past = max(q, vec2(0.0));
    float deep = min(max(q.x, q.y), 0.0);
    float round_part = sqrt(dot(past, past)) - radius;
    return round_part + deep;
}

void main() {
    if (push.box.w == 2.0) {
        // cubic gradient, cream to clear white over the bottom 59.8 percent
        float t = clamp((1.0 - uv.y) / 0.597668, 0.0, 1.0);
        float k = 0.5 * t + 1.5 * t * t - t * t * t;
        color = mix(vec4(1.0, 0.933333, 0.835294, 1.0), vec4(1.0, 1.0, 1.0, 0.0), k) * push.tint;
        return;
    }
    color = texture(image, vec2(mix(push.src.x, push.params.x, uv.x), mix(push.params.z, push.params.w, uv.y))) * push.tint;
    if (push.box.w == 1.0) {
        vec2 size = push.box.xy;
        float radius = min(push.box.z, min(size.x, size.y) * 0.5);
        vec2 p = (uv - 0.5) * size;
        float outside = rounded(p, size * 0.5, radius);
        float width = abs(push.border.w);
        if (width > 0.0) {
            // the inner box is inset on one side only
            float shift = width * 0.5 * sign(push.border.w);
            float inside = rounded(p + vec2(0.0, shift), size * 0.5 - vec2(0.0, width * 0.5), radius);
            color.rgb = mix(color.rgb, push.border.rgb, clamp(inside + 0.5, 0.0, 1.0));
        }
        color.a *= clamp(0.5 - outside, 0.0, 1.0);
    }
    if (push.params.y >= 0.0) {
        // scene_transition.tscn, but by the quad's own shape: it fixed the ratio at 1920x1080
        float ratio = push.box.x / push.box.y;
        float x = mix(0.5, uv.x, ratio);
        float grow = max(length(vec2(ratio, 1.0)) / length(vec2(16.0 / 9.0, 1.0)), 1.0);
        color.a *= step(push.params.y * grow, distance(vec2(0.5), vec2(x, uv.y)));
    }
}
