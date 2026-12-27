#version 450
#extension GL_GOOGLE_include_directive : require
#include "world.glsl"
BIND(3) uniform sampler2D screen_color;
BIND(4) uniform sampler2D screen_depth;
LOC(0) in vec3 world_pos;
LOC(1) in vec3 world_normal;
LOC(2) in vec2 uv;
LOC(3) in vec3 local_pos;
LOC(4) in vec3 local_normal;
layout(location = 0) out vec4 out_color;

vec3 to_linear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }
vec3 to_srgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }

vec4 albedo_sample(Material m) {
    if (m.tex[0] < 0) return vec4(1.0);
    vec4 sum;
    if ((m.flags & TRIPLANAR) != 0u) {
        bool in_world = (m.flags & WORLD_TRIPLANAR) != 0u;
        vec3 normal = normalize(in_world ? world_normal : local_normal);
        vec3 w = pow(abs(normal), vec3(m.uv_scale.w));
        w /= dot(w, vec3(1.0));
        vec3 p = ((in_world ? world_pos : local_pos) * m.uv_scale.xyz + m.uv_offset.xyz) * vec3(1, -1, 1);
        sum = texture(TEX0(m), p.xy) * w.z + texture(TEX0(m), p.xz) * w.y +
              texture(TEX0(m), p.zy * vec2(-1, 1)) * w.x;
    } else {
        sum = texture(TEX0(m), uv * m.uv_scale.xy + m.uv_offset.xy);
    }
    return vec4(to_linear(sum.rgb), sum.a);
}

float view_depth(float d) { return frame.proj[3][2] / (d + frame.proj[2][2]); }

vec3 water(Material m) {
    float time = frame.camera.w;
    vec2 screen = gl_FragCoord.xy / vec2(textureSize(screen_color, 0));
    float scene = view_depth(texture(screen_depth, screen).r);
    float surface = view_depth(gl_FragCoord.z);
    vec3 view = normalize(frame.camera.xyz - world_pos);
    float fresnel = pow(1.0 - clamp(dot(normalize(world_normal), view), 0.0, 1.0), 7.5);
    vec3 color = mix(m.albedo.rgb, to_linear(vec3(0.239216, 0.858824, 0.741176)), fresnel);
    // a pool is drawn in world space: its height above the sea says nothing
    float lift = (m.flags & POOL) != 0u ? 0.0 : local_pos.y;
    color = mix(color, m.albedo.rgb, clamp(lift * 0.04, 0.0, 1.0));
    float height = lift + texture(TEX0(m), world_pos.xz / m.uv_scale.x + time * m.uv_offset.w).r;
    if (height > 1.22) color = mix(color, m.p[0].rgb, min(1.0, (height - 1.22) * 10.0));

    float blend = clamp(1.0 - exp((scene - surface - 0.75) * -m.uv_offset.y), 0.0, 1.0);
    float power = clamp(pow(blend, 2.5), 0.0, 1.0);
    vec3 behind = texture(screen_color, screen).rgb;
    behind = to_linear(behind);
    vec3 depth_color = mix(m.albedo.rgb, m.albedo2.rgb, power);
    color = mix(color, mix(behind * depth_color, depth_color * 0.25, power * 0.5), 0.25);

    vec4 foam = texture(TEX3(m), world_pos.xz / m.uv_scale.y + time * m.uv_offset.w) * vec4(m.p[0].rgb, 1.0);
    color = mix(color, foam.rgb, m.uv_offset.z);
    // the shore line is measured as the original measures it
    float edge = 100.0 * scene / (scene + 9.9) - 100.0 * surface / (surface + 9.9);
    if (edge - foam.r * m.uv_scale.w < m.uv_scale.z) color = m.p[0].rgb;
    return clamp(color, 0.0, 1.0);
}

// a 4x4 ordered dither, in the world's own (pixelised) pixels
float bayer() {
    const float m[16] = float[](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    ivec2 at = ivec2(gl_FragCoord.xy) & 3;
    return (m[at.y * 4 + at.x] + 0.5) / 16.0;
}

void main() {
    Material m = MATERIAL;
    float time = frame.camera.w;
    vec4 base = m.albedo;
    if (m.kind == SPATIAL) {
        vec4 t = albedo_sample(m);
        base = vec4(base.rgb * t.rgb, base.a * t.a);
        if (base.a < 0.01) discard;
    } else if (m.kind == SKIN) {
        // player_skins.tres: the pattern's red picks the second colour
        vec3 t = m.tex[0] < 0 ? vec3(1.0) : to_linear(texture(TEX0(m), uv).rgb);
        base.rgb = t.r > 0.999 ? m.albedo2.rgb * t : mix(m.albedo.rgb, vec3(0.0), t.r);
        base.a = 1.0;
    } else if (m.kind == WATER) {
        // low quality: Assets/Materials/blue.tres, a plain lit material
        base = vec4(frame.options.x > 0.0 ? to_linear(vec3(0.0, 0.521569, 0.513726)) : water(m), 1.0);
    } else if (m.kind == WATERFALL) {
        float noise = texture(TEX0(m), vec2(uv.x, uv.y * m.p[0].x + time * m.p[0].y)).r;
        base.rgb = noise > m.p[0].z ? m.albedo2.rgb : m.albedo.rgb;
    } else if (m.kind == PULSE) {
        base = mix(m.albedo, m.albedo2, sin(time * m.p[0].x) * 0.5 + 0.5);
    } else if (m.kind == GHOST) {
        base.a = m.albedo.a + 0.15 * sin(time * 2.0);
    }

    vec3 color = base.rgb;
    float lit_by = 0.0;  // how much a lamp reaches here
    if ((m.flags & UNSHADED) == 0u) {
        vec3 n = normalize(world_normal);
        if (!gl_FrontFacing && m.kind == SPATIAL) n = -n;
        vec3 ambient = frame.ambient.rgb;
        vec3 direct = frame.light_color.rgb * max(dot(n, frame.light_dir.xyz), 0.0);
        color = max(base.rgb * (ambient + direct) + ambient * 0.004, 0.0);
    }
    // after dark only the moon's little, and the lamps
    if ((m.flags & GLOW) == 0u && (frame.night.r < 0.999 || frame.night.w > 0.0)) {
        vec3 light = frame.night.rgb;
        vec3 beam = vec3(0.0);
        for (int i = 0; i < int(frame.night.w); ++i) {
            vec3 to = world_pos - frame.lamp_at[i].xyz;
            float d = length(to);
            float fall = clamp(1.0 - d / frame.lamp_rgb[i].w, 0.0, 1.0);
            fall *= fall * (3.0 - 2.0 * fall);
            float cone = frame.lamp_to[i].w;
            if (cone > -0.99) {
                fall = smoothstep(cone, mix(cone, 1.0, 0.3), dot(to / max(d, 0.001), frame.lamp_to[i].xyz)) *
                       clamp(1.6 - 1.6 * d / frame.lamp_rgb[i].w, 0.0, 1.0);
                // a torch of the old sort: five flat steps, dithered only where they meet
                fall = floor(fall * 5.0 + bayer() * 0.2 + 0.4) / 5.0;
                beam += frame.lamp_rgb[i].rgb * min(fall, 1.0) * frame.lamp_at[i].w;
                continue;
            }
            if (cone < -1.5) {  // a lantern: the same flat steps, all round
                fall = floor(fall * 5.0 + bayer() * 0.2 + 0.4) / 5.0;
                beam += frame.lamp_rgb[i].rgb * min(fall, 1.0) * frame.lamp_at[i].w * 0.8;
                continue;
            }
            light += frame.lamp_rgb[i].rgb * fall * frame.lamp_at[i].w;
        }
        lit_by = clamp(max(beam.r, light.r - frame.night.r), 0.0, 1.0);
        // it shines: past the daylight's own, and warm on what is dark
        float dark = 1.0 - clamp(frame.night.g, 0.0, 1.0);
        color = color * min(light + beam, vec3(1.3)) + beam * (base.rgb * 0.45 + vec3(0.022, 0.016, 0.004)) * dark;
    }
    float fog = smoothstep(frame.fog.w, frame.light_dir.w, length(world_pos - frame.camera.xyz));
    // a scary night: the dark closes in, the pic grains, the edges go
    float scary = frame.options.y;
    color = mix(color, frame.fog.rgb, fog * (1.0 - 0.7 * scary * lit_by));
    if (scary > 0.0) {
        float grain = fract(sin(dot(floor(gl_FragCoord.xy) + floor(time * 12.0) * 17.0, vec2(12.9898, 78.233))) * 43758.5453);
        vec2 off = gl_FragCoord.xy / vec2(textureSize(screen_color, 0)) - 0.5;
        float edge = 1.0 - smoothstep(0.25, 0.68, length(off)) * 0.92;
        color *= mix(1.0, edge * (0.7 + 0.6 * grain), scary);
        color += vec3(0.0016) * grain * scary;
    }
    out_color = vec4(to_srgb(color), base.a);
}
