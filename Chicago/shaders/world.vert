#version 450
#extension GL_GOOGLE_include_directive : require
#include "world.glsl"
layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec4 row0;
layout(location = 4) in vec4 row1;
layout(location = 5) in vec4 row2;
LOC(0) out vec3 world_pos;
LOC(1) out vec3 world_normal;
LOC(2) out vec2 uv;
LOC(3) out vec3 local_pos;
LOC(4) out vec3 local_normal;

vec3 gerstner(vec4 wave, vec3 at, float intensity, float time, inout vec3 tangent, inout vec3 binormal) {
    const float PI = 3.14159265358979323;
    float steepness = wave.z * intensity;
    float k = 2.0 * PI / wave.w;
    float c = sqrt(9.8 / k);
    vec2 d = normalize(wave.xy);
    float f = k * (dot(d, at.xz) - c * time);
    float a = steepness / k;
    tangent += vec3(-d.x * d.x * steepness * sin(f), d.x * steepness * cos(f), -d.x * d.y * steepness * sin(f));
    binormal += vec3(-d.x * d.y * steepness * sin(f), d.y * steepness * cos(f), -d.y * d.y * steepness * sin(f));
    return vec3(d.x * a * cos(f), a * sin(f), d.y * a * cos(f));
}

void main() {
    Material m = MATERIAL;
    mat4 model = transpose(mat4(row0, row1, row2, vec4(0, 0, 0, 1)));
    vec3 v = in_position;
    vec3 n = in_normal;
    float time = frame.camera.w;
    uv = in_uv;

    if (m.kind == WOBBLE) {
        v += sin(time * v * m.p[0].x) * m.p[0].y;
    } else if (m.kind == BOB) {
        float sway = sin(time + m.p[0].z) * (3.0 - v.y);
        v.x += m.p[0].x * sway;
        v.z += m.p[0].y * sway;
    } else if (m.kind == FLAG) {
        float noise = textureLod(TEX0(m), uv * vec2(-0.2, -0.1) + time * vec2(0.3, 0.0), 0.0).r;
        float offset = (noise * 2.0 - 1.0) * uv.x;
        v += vec3(-0.5 * offset, offset, 0.5 * offset);
    } else if (m.kind == GHOST) {
        float sway = m.p[0].y > 0.0 ? m.p[0].y : 0.09;
        v.x += sin(time * 0.1 * v.y) * sway;
        v.y += sin(time * 0.1 * v.z) * sway;
        v.z += sin(time * 0.1 * v.x) * sway;
    } else if (m.kind == WATER && frame.options.x == 0.0) {
        vec3 at = (model * vec4(v, 1.0)).xyz;
        float height = textureLod(TEX0(m), at.xz / 40.0 / m.uv_scale.x + time * m.uv_offset.w, 0.0).r;
        float intensity = m.uv_offset.x;
        v.y += height * 0.15 * intensity;
        vec3 tangent = vec3(1, 0, 0), binormal = vec3(0, 0, 1);
        for (int i = 0; i < 3; ++i) v += gerstner(m.p[1 + i], at, intensity, time * 0.5, tangent, binormal);
        v += gerstner(vec4(-0.7, -1.0, 0.2, 15.0), at, intensity, time * 0.5, tangent, binormal);
        v += gerstner(vec4(1.26, 0.5, 0.2, 7.0), at, intensity, time * 0.5, tangent, binormal);
        n = normalize(cross(binormal, tangent));
    }

    vec4 at = model * vec4(v, 1.0);
    if ((m.flags & BILLBOARD) != 0u) {
        // camera axes replace the model's rotation and scale
        mat3 camera = transpose(mat3(frame.view));
        at.xyz = model[3].xyz + camera * v;
        world_normal = camera * n;
    } else {
        world_normal = transpose(inverse(mat3(model))) * n;
    }
    world_pos = at.xyz;
    local_pos = v;
    local_normal = n;
    gl_Position = frame.view_proj * at;
    if ((m.flags & ON_TOP) != 0u) {
        // rings on the water: tested as if nearer, so passing waves do not swallow them
        vec3 toward = frame.camera.xyz - at.xyz;
        vec4 nearer = frame.view_proj * vec4(at.xyz + toward * min(0.1, 1.0 / max(length(toward), 0.001)), 1.0);
        gl_Position.z = nearer.z / nearer.w * gl_Position.w;
    }
#if defined(OPENGL) && !defined(ZERO_TO_ONE)
    gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;  // no glClipControl
#endif
}
