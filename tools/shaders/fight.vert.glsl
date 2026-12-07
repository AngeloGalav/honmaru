#version 450

// Pass-through vertex shader: t4r_fightshot projects on the CPU (the point of the comparison is the
// game's own projection maths), so the vertex already carries NDC position, depth and colour.
// NDC follows the SDL_GPU convention: x right, y up (+1 = top), depth in [0, 1].

layout(location = 0) in vec2 in_pos;
layout(location = 1) in float in_depth;
layout(location = 2) in vec4 in_color;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = in_color;
    gl_Position = vec4(in_pos, in_depth, 1.0);
}
