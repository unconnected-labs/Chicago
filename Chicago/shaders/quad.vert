#version 450
#ifdef OPENGL
struct Push { vec4 rect, tint, params, box, border, src, skew; };
uniform Push push;
out vec2 uv;
#define VERTEX gl_VertexID
#else
layout(push_constant) uniform Push { vec4 rect, tint, params, box, border, src, skew; } push;  // rect: x, y, w, h in NDC
layout(location = 0) out vec2 uv;
#define VERTEX gl_VertexIndex
#endif
void main() {
    uv = vec2(VERTEX & 1, VERTEX >> 1);  // triangle strip corners
    gl_Position = vec4(push.rect.xy + uv * push.rect.zw + uv.yx * push.skew.xy, 0.0, 1.0);
}
