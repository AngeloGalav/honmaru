#version 450
// The picture in the window, under the fade.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 o;
layout(set = 2, binding = 0) uniform sampler2D picture;
layout(set = 3, binding = 0) uniform Fade { vec4 fade; }; // its colour and how much of it
void main() { o = vec4(mix(texture(picture, at).rgb, fade.rgb, fade.a), 1.0); }
