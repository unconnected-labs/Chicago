// shared by world.vert and world.frag
struct Material {
    vec4 albedo, albedo2, uv_scale, uv_offset;
    vec4 p[4];
    uint kind, flags;
    int tex[4];
    uint pad[2];
};
#ifdef OPENGL
#define BIND(n)
#define LOC(n)
layout(std140) uniform Frame {
    mat4 view_proj, view, proj;
    vec4 camera;      // xyz, time
    vec4 fog;         // linear rgb, begin
    vec4 light_dir;   // xyz, fog end
    vec4 light_color; // linear, negative: subtractive
    vec4 ambient;
    vec4 options;     // x: low quality water, y: how scary the night
    vec4 night;       // rgb, how many lamps
    vec4 lamp_at[8];  // xyz, strength
    vec4 lamp_to[8];  // direction, cosine of the cone
    vec4 lamp_rgb[8]; // rgb, range
} frame;
// one material at a time, and the two of its textures the shaders read
layout(std140) uniform Surface {
    vec4 albedo, albedo2, uv_scale, uv_offset;
    vec4 p[4];
    uint kind, flags;
    int tex0, tex1, tex2, tex3;
    uint pad0, pad1;
} surface;
uniform sampler2D first_texture, fourth_texture;
#define MATERIAL Material(surface.albedo, surface.albedo2, surface.uv_scale, surface.uv_offset, \
    vec4[4](surface.p[0], surface.p[1], surface.p[2], surface.p[3]), surface.kind, surface.flags, \
    int[4](surface.tex0, surface.tex1, surface.tex2, surface.tex3), uint[2](0u, 0u))
#define TEX0(m) first_texture
#define TEX3(m) fourth_texture
#else
#define BIND(n) layout(set = 0, binding = n)
#define LOC(n) layout(location = n)
layout(set = 0, binding = 0, std140) uniform Frame {
    mat4 view_proj, view, proj;
    vec4 camera;      // xyz, time
    vec4 fog;         // linear rgb, begin
    vec4 light_dir;   // xyz, fog end
    vec4 light_color; // linear, negative: subtractive
    vec4 ambient;
    vec4 options;     // x: low quality water, y: how scary the night
    vec4 night;       // rgb, how many lamps
    vec4 lamp_at[8];  // xyz, strength
    vec4 lamp_to[8];  // direction, cosine of the cone
    vec4 lamp_rgb[8]; // rgb, range
} frame;
layout(set = 0, binding = 1, std430) readonly buffer Materials { Material materials[]; };
#ifndef FEW_TEXTURES
layout(set = 0, binding = 2) uniform sampler2D textures[1024];
#define TEX0(m) textures[m.tex[0]]
#define TEX3(m) textures[m.tex[3]]
#else  // a chip that cannot hold them all: the draw's own two, bound with it
layout(set = 1, binding = 0) uniform sampler2D first_texture;
layout(set = 1, binding = 1) uniform sampler2D fourth_texture;
#define TEX0(m) first_texture
#define TEX3(m) fourth_texture
#endif
layout(push_constant) uniform Push { uint material; } push;
#define MATERIAL materials[push.material]
#endif

const uint SPATIAL = 0u, WOBBLE = 1u, WATER = 2u, WATERFALL = 3u, PULSE = 4u, FLAG = 5u, BOB = 6u, GHOST = 7u, PLAIN = 8u, SKIN = 9u;
const uint TRIPLANAR = 1u, WORLD_TRIPLANAR = 2u, UNSHADED = 4u, BILLBOARD = 8u, ON_TOP = 16u, POOL = 32u, GLOW = 64u;
