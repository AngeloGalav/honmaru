#version 450

// The CPU projects (the game's own projection maths); the vertex carries NDC position, depth and
// colour, plus w (view depth) so the GPU interpolates the texture coordinates perspective-correctly,
// the way the GS interpolates STQ. NDC follows SDL_GPU: x right, y up (+1 = top), depth in [0, 1].

layout(location = 0) in vec2 in_pos;
layout(location = 1) in float in_depth;
layout(location = 2) in vec4 in_color;
layout(location = 3) in float in_w;
layout(location = 4) in vec2 in_uv;
layout(location = 5) in uvec4 in_rect;
layout(location = 6) in vec4 in_misc; // x = fog (0..1), y = flags (0..255 as unorm)
layout(location = 7) in uvec2 in_fc;  // y = CLUT row

layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_uv;
layout(location = 2) flat out uvec4 out_rect;
layout(location = 3) out float out_fog;
layout(location = 4) flat out uint out_flags;
layout(location = 5) flat out uint out_clut;

void main() {
    out_color = in_color;
    out_uv = in_uv;
    out_rect = in_rect;
    out_fog = in_misc.x;
    out_flags = uint(in_misc.y * 255.0 + 0.5);
    out_clut = in_fc.y;
    gl_Position = vec4(in_pos * in_w, in_depth * in_w, in_w);
}
