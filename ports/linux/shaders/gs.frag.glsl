#version 450
// The GS's pixel, up to the blend, which the pipeline does (docs/specs/gs_gpu.md). Colours are 0 to 255 whole numbers.
layout(location = 0) in vec4 rgba;
layout(location = 1) in vec4 stqf;
layout(location = 2) flat in uint state;
layout(location = 0) out vec4 o;

layout(set = 2, binding = 0) uniform sampler2DArray atlas;
layout(set = 2, binding = 1) uniform sampler2D buffer_;

struct State {
    uint flags;   // 1 textured, 2 linear, 4 texture's alpha, 8 fog, 16 from a buffer, 32 of 16 bits, 64 pixel for pixel, 128 smooth, 256 the blend done here with A, B, D from bits 9, 11, 13
    uint tfx, fog, test; // test: ATST | AREF << 8
    ivec4 place;  // the atlas's x, y, layer
    ivec4 rect;   // x0, y0, w, h: the texels there are
    ivec4 u, v;   // mode, size, low, high
    vec4 limit;   // the texture's coordinates kept within (1/16 texels)
    vec4 scale;   // of s and t to 1/16 texels; pixels per GS pixel; FIX / 128
    ivec4 blend;  // the source's factor: constant, times k; 1 k is FIX, 2 the destination times k, 4 the source times 255 / 256, 8 whole products, 16 whole sums; what 16 bits keep
    ivec4 texa;   // TA0, TA1, AEM; the depth buffer's bits
};
layout(std430, set = 2, binding = 2) readonly buffer States { State states[]; };
layout(set = 3, binding = 0) uniform Pass { ivec4 pass; vec4 per; }; // x: 0 every pixel, 1 those that pass the alpha test, 2 those that fail; y: the GS's own size; z: the alpha is the blend's factor, not what is kept; per: pixels per GS pixel

State st;

int wrap(ivec4 a, int x) {
    if (a.x == 0) return x & (a.y - 1);
    if (a.x == 1) return clamp(x, 0, a.y - 1);
    if (a.x == 2) return clamp(x, a.z, a.w);
    return (x & a.z) | a.w;
}
vec4 of16(vec4 c) { // a buffer of 16 bits, read as a texture
    vec4 t = floor(c * 255.0 + 0.5);
    float a = c.a > 0.5 ? float(st.texa.y) : (st.texa.z != 0 && t.r + t.g + t.b == 0.0) ? 0.0 : float(st.texa.x);
    return vec4(t.rgb, a);
}
vec4 texel(ivec2 p) {
    if ((st.flags & 16u) != 0u) {
        vec4 c = texelFetch(buffer_, clamp(p, ivec2(0), textureSize(buffer_, 0) - 1), 0);
        if ((st.flags & 32u) != 0u) return of16(c);
        return vec4(floor(c.rgb * 255.0 + 0.5), floor(c.a * 255.0 + 0.5));
    }
    p = ivec2(wrap(st.u, p.x), wrap(st.v, p.y)) - st.rect.xy;
    p = clamp(p, ivec2(0), st.rect.zw - 1);
    return floor(texelFetch(atlas, ivec3(st.place.xy + p, st.place.z), 0) * 255.0 + 0.5);
}
vec4 sampled(vec2 at) { // in texels
    bool own = pass.y != 0;
    if ((st.flags & 16u) != 0u) // the buffer has more pixels than texels; pixel n of the GS is at n * scale + 0.5
        at = (at - 0.5) * per.xy + 0.5;
    if ((st.flags & 2u) == 0u && ((st.flags & 128u) == 0u || own))
        return texel(ivec2(floor(at)));
    if ((st.flags & 2u) == 0u)
        at += 0.5; // the nearest texel's middle where the GS has its pixels
    at -= 0.5;
    vec2 base = floor(at), f = at - base;
    if (own) f = floor(f * 16.0) / 16.0;
    ivec2 p = ivec2(base);
    vec4 c = mix(mix(texel(p), texel(p + ivec2(1, 0)), f.x), mix(texel(p + ivec2(0, 1)), texel(p + ivec2(1, 1)), f.x), f.y);
    return floor(c + 1.0 / 512.0);
}

void main() {
    st = states[state];
    // The GS's depth is a whole number, and equal ones let the later drawing through: surfaces in one plane count on it.
    float unit = st.texa.w == 16 ? 65536.0 : 16777216.0;
    gl_FragDepth = floor(gl_FragCoord.z * unit + 1.0 / 64.0) / unit;
    vec4 c = floor(rgba + 1.0 / 128.0);
    if ((st.flags & 64u) != 0u) {
        o = vec4(texelFetch(buffer_, ivec2(gl_FragCoord.xy), 0).rgb, 1.0);
        return;
    }
    if ((st.flags & 1u) != 0u) {
        float q = stqf.z == 0.0 ? 1.0 : stqf.z;
        vec2 at = clamp(stqf.xy / q * st.scale.xy, st.limit.xy, st.limit.zw);
        if (pass.y != 0) at = floor(at + 1.0 / 256.0);
        vec4 t = sampled(at / 16.0);
        float a = c.a;
        bool own = (st.flags & 4u) != 0u;
        if (st.tfx == 0u) {
            c.rgb = min(floor(t.rgb * c.rgb / 128.0), 255.0);
            if (own) c.a = min(floor(t.a * a / 128.0), 255.0);
        } else if (st.tfx == 1u) {
            c.rgb = t.rgb;
            if (own) c.a = t.a;
        } else {
            c.rgb = min(floor(t.rgb * c.rgb / 128.0) + a, 255.0);
            if (own) c.a = st.tfx == 2u ? min(t.a + a, 255.0) : t.a;
        }
    }
    if ((st.flags & 8u) != 0u) {
        float f = floor(stqf.w + 1.0 / 128.0);
        vec3 far = vec3(st.fog & 255u, st.fog >> 8 & 255u, st.fog >> 16 & 255u);
        c.rgb = floor((c.rgb * f + far * (256.0 - f)) / 256.0);
    }
    if (pass.x != 0) {
        uint how = st.test & 255u;
        float ref = float(st.test >> 8);
        bool ok = how == 1u || (how == 2u && c.a < ref) || (how == 3u && c.a <= ref) || (how == 4u && c.a == ref) || (how == 5u && c.a >= ref)
               || (how == 6u && c.a > ref) || (how == 7u && c.a != ref);
        if (ok != (pass.x == 1)) discard;
    }
    float k = (st.blend.z & 1) != 0 ? st.scale.w : c.a / 128.0;
    vec3 src = c.rgb / 255.0 * abs(float(st.blend.x) + float(st.blend.y) * k);
    if ((st.blend.z & 8) != 0) // added to the picture or taken from it: the GS cuts the product to a whole number
        src = floor(src * 255.0 + 1.0 / 256.0) / 255.0;
    if ((st.blend.z & 16) != 0) // drawn over the picture: the GS cuts the sum, the pipeline rounds it
        src = max(src - (0.5 - 1.0 / 64.0) / 255.0, 0.0);
    if ((st.blend.z & 2) != 0) // the destination times k, of which the pipeline does what is up to one
        src = vec3(max(k - 1.0, 0.0));
    if ((st.blend.z & 4) != 0) // times the buffer's alpha, where one is 128 of 255: drawn twice
        src *= 255.0 / 256.0;
    if (st.blend.w != 0) // 16 bits a pixel
        o = vec4(floor(src * 255.0 / 8.0) * 8.0 / 255.0, c.a >= 128.0 ? 128.0 / 255.0 : 0.0);
    else
        o = vec4(src, c.a / 255.0);
    if ((st.flags & 256u) != 0u) { // (A - B) * Ad + D on the buffer as it was, in the GS's whole numbers
        vec4 was = floor(texelFetch(buffer_, ivec2(gl_FragCoord.xy), 0) * 255.0 + 0.5);
        uvec3 way = uvec3(st.flags >> 9, st.flags >> 11, st.flags >> 13) & 3u;
        vec3 from = way.x == 0u ? c.rgb : way.x == 1u ? was.rgb : vec3(0.0), less = way.y == 0u ? c.rgb : way.y == 1u ? was.rgb : vec3(0.0);
        vec3 on = way.z == 0u ? c.rgb : way.z == 1u ? was.rgb : vec3(0.0);
        vec3 sum = clamp(floor((from - less) * was.a / 128.0) + on, 0.0, 255.0);
        o.rgb = (st.blend.w != 0 ? floor(sum / 8.0) * 8.0 : sum) / 255.0;
    }
    if (pass.z != 0)
        o.a = c.a / 128.0;
}
