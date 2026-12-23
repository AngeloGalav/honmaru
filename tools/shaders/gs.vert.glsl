#version 450
// A GS vertex: the place in the buffer's pixels already, the texture's coordinates over q, a state's number.
layout(location = 0) in vec3 at;
layout(location = 1) in vec4 rgba;
layout(location = 2) in vec4 stqf;
layout(location = 3) in uint state;
layout(location = 0) out vec4 o_rgba;
layout(location = 1) out vec4 o_stqf;
layout(location = 2) flat out uint o_state;
layout(set = 1, binding = 0) uniform Size { vec4 size; }; // two over the buffer's width and height
void main() {
    gl_Position = vec4(at.x * size.x - 1.0, 1.0 - at.y * size.y, at.z, 1.0);
    o_rgba = rgba * 255.0;
    o_stqf = stqf;
    o_state = state;
}
