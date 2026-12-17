#version 450

// GS-style pixel: optional bilinear texel (indices from the atlas, looked up in the CLUT row, then
// filtered, as the GS filters after the CLUT) (wrap/clamp inside the texture's rect),
// MODULATE (colour * texel / 128, the GS scale), then fog toward the fog colour.

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;
layout(location = 2) flat in uvec4 in_rect;
layout(location = 3) in float in_fog;
layout(location = 4) flat in uint in_flags;
layout(location = 5) flat in uint in_clut;

layout(set = 2, binding = 0) uniform usampler2D atlas; // CLUT indices
layout(set = 2, binding = 1) uniform sampler2D cluts;  // 256 x rows RGBA
// test.x: 0 = the calibrated path (texel alpha < 0.5 discarded), 1 = every pixel, 2 = only those passing
// the GS alpha test, 3 = only those failing it; test.y = ATST, test.z = AREF (docs/specs/gs_blend.md).
layout(set = 3, binding = 0) uniform Params { vec4 fog_colour; ivec4 test; };

layout(location = 0) out vec4 out_color;

int wrap(int i, int n, uint clampm) {
    if (clampm != 0u)
        return clamp(i, 0, n - 1);
    return ((i % n) + n) % n;
}

vec4 texel(ivec2 p) {
    ivec2 sz = ivec2(in_rect.zw);
    uint ms = (in_flags >> 1) & 3u, mt = (in_flags >> 3) & 3u;
    ivec2 q = ivec2(wrap(p.x, sz.x, ms), wrap(p.y, sz.y, mt));
    uint idx = texelFetch(atlas, ivec2(in_rect.xy) + q, 0).r;
    return texelFetch(cluts, ivec2(int(idx), int(in_clut)), 0);
}

void main() {
    vec4 c = in_color;
    if ((in_flags & 1u) != 0u && in_rect.z > 0u && in_rect.w > 0u) {
        vec2 p = in_uv - 0.5;
        ivec2 i0 = ivec2(floor(p));
        vec2 f = p - vec2(i0);
        vec4 t = mix(mix(texel(i0), texel(i0 + ivec2(1, 0)), f.x),
                     mix(texel(i0 + ivec2(0, 1)), texel(i0 + ivec2(1, 1)), f.x), f.y);
        c.rgb = min(c.rgb * t.rgb * (255.0 / 128.0), vec3(1.0));
        // TEX0.TCC = 0 (flag 0x20): As is the vertex alpha alone.
        bool tcc = (in_flags & 0x20u) == 0u;
        if (tcc)
            c.a = c.a * t.a;
        // The calibrated path: half-alpha texels are dropped (the characters' cut-outs).
        if (test.x == 0 && tcc && t.a < 0.5)
            discard;
    }
    if (test.x >= 2) { // the GS alpha test on As (0x80 = 1.0)
        int as = int(c.a * 128.0 + 0.5);
        bool pass;
        switch (test.y) {
        case 0: pass = false; break;
        case 1: pass = true; break;
        case 2: pass = as < test.z; break;
        case 3: pass = as <= test.z; break;
        case 4: pass = as == test.z; break;
        case 5: pass = as >= test.z; break;
        case 6: pass = as > test.z; break;
        default: pass = as != test.z; break;
        }
        if (pass != (test.x == 2))
            discard;
    }
    c.rgb = mix(fog_colour.rgb, c.rgb, clamp(in_fog, 0.0, 1.0));
    out_color = c;
}
