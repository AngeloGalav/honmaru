#include "fight/stage_fade.h"

#include "base/ee_float.h"
#include "base/ee_vec.h"
#include "fight/real.h"

namespace t4r::fight {

namespace {
constexpr u32 kView = 0x2C66A0;      // view volume block: V at +0x00, P at +0x40 (camera.md §2)
constexpr u32 kProj = 0x2C66E0;
constexpr u32 kNear = kView + 0x1D0;
constexpr u32 kFar = kView + 0x1D4;
constexpr u32 kNoEase = 0x2C6880;    // u32: non-zero = no easing
constexpr u32 kScroll = 0x2C6884;    // f32: UV scroll scale
constexpr u32 kTable = 0x2C6890;     // fighter entries, 0x30 bytes each
constexpr u32 kTableEnd = 0x2C68F0;  // u32: end of the entries
constexpr u32 kCamPos = 0x1CC9780;   // camera slot 1 +0xD0
constexpr u32 kCamTarget = 0x1CC9790; // camera slot 1 +0xE0
constexpr u32 kSkipFades = 0x357988; // u32: non-zero = only the distance fade
constexpr u32 kFadeFloor = 0x355440, kEaseStep = 0x355444, kEaseLow = 0x355448;
constexpr u32 kOne = 0x3F800000;

// Both kinds of number go through the same steps: ee::F, the console's bit for bit, and Real, for the picture alone.
using ee::F;
u32 bits(F x) { return x.bits; }
u32 bits(Real x) { return x.bits(); }
template <class N> N get(ByteSpan ram, u32 a) { return N::raw(rd32(ram, a)); }
template <class N> void put(std::span<u8> ram, u32 a, N x) { wr32(ram, a, bits(x)); }
template <class N> N whole(s32 x);
template <> F whole<F>(s32 x) { return ee::int_to_f(x); }
template <> Real whole<Real>(s32 x) { return {float(x)}; }

template <class N> struct Four {
    N v[4];
    N operator[](u32 k) const { return v[k]; }
};
template <class N> struct Rows {
    Four<N> r[4];
    const Four<N>& operator[](u32 k) const { return r[k]; }
};
template <class N> Four<N> four(ByteSpan ram, u32 a);
template <> Four<F> four<F>(ByteSpan ram, u32 a) { return read_le<Four<F>>(ram, a); }
template <> Four<Real> four<Real>(ByteSpan ram, u32 a) {
    Four<Real> q;
    Real4::ram(ram.subspan(a, 16).data()).to(&q.v[0].v);
    return q;
}
template <class N> Rows<N> rows(ByteSpan ram, u32 a) { return {{four<N>(ram, a), four<N>(ram, a + 16), four<N>(ram, a + 32), four<N>(ram, a + 48)}}; }
template <class N> void put_four(std::span<u8> ram, u32 a, const Four<N>& q) { write_le<Four<N>>(ram, a, q); }

// Each of `n` vectors by the matrix.
void turn(const Rows<F>& m, const Four<F>* v, Four<F>* to, u32 n) {
#if T4R_EE_VEC
    ee::v4::rows(&m.r[0].v[0].bits, &v->v[0].bits, &to->v[0].bits, n);
#else
    for (u32 k = 0; k < n; k++) {
        Four<F> r;
        for (u32 j = 0; j < 4; j++)
            r.v[j] = ee::madd(ee::madd(ee::madd(m[0][j] * v[k][0], m[1][j], v[k][1]), m[2][j], v[k][2]), m[3][j], v[k][3]);
        to[k] = r;
    }
#endif
}
void turn(const Rows<Real>& m, const Four<Real>* v, Four<Real>* to, u32 n) {
    const Real4 r[4] = {Real4::at(&m[0].v[0].v), Real4::at(&m[1].v[0].v), Real4::at(&m[2].v[0].v), Real4::at(&m[3].v[0].v)};
    for (u32 k = 0; k < n; k++)
        moved(r, Real4::at(&v[k].v[0].v)).to(&to[k].v[0].v);
}
template <class N> Four<N> xform(const Rows<N>& m, const Four<N>& v) {
    Four<N> r;
    turn(m, &v, &r, 1);
    return r;
}
// The object's rows each multiplied by M (the four products of the original's VU0 block).
template <class N> Rows<N> times(const Rows<N>& m, const Rows<N>& obj) {
    Rows<N> r;
    turn(m, obj.r, r.r, 4);
    return r;
}

// ((a·x + b·y) + c·z) for the plane at p.
template <class N> N plane(ByteSpan ram, u32 p, N x, N y, N z) { return madd(madd(get<N>(ram, p) * x, get<N>(ram, p + 4), y), get<N>(ram, p + 8), z); }

// stage_fade.md §2 step 4, with the plane pair at p1 / p2.
template <class N> u32 sphere(ByteSpan ram, const Four<N>& c, N r, u32 p1, u32 p2) {
    const N zero = N::raw(0);
    if (!(get<N>(ram, kNear) <= c[2] + r))
        return 0;
    const N x = zero < c[0] ? -c[0] : c[0], y = zero < c[1] ? -c[1] : c[1];
    const N a = plane(ram, p1, x, y, c[2]), b = plane(ram, p2, x, y, c[2]);
    if (r <= a && r <= b)
        return 1;
    return a < -r || b < -r ? 0 : 2;
}

// The original's 0x1D4988(a, b): the cosine between a and b in the XZ plane.
template <class N> N cos_xz(const Four<N>& a, const Four<N>& b) {
    const N n = sqrt(madd(a[0] * a[0], a[2], a[2]) * madd(b[0] * b[0], b[2], b[2]));
    return madd(a[0] * b[0], a[2], b[2]) / n;
}

// u / span when u <= span, else 1.0, after the sign flip the ranges share (§2 (a), (b), (f)).
template <class N> N ramp(N u, N span) { return u <= span ? u / span : N::raw(kOne); }

template <class N> void scroll(std::span<u8> ram, u32 obj, u32 inst) {
    const N k = get<N>(ram, kScroll), zero = N::raw(0), one = N::raw(kOne);
    for (u32 j = 0; j < 8; j += 4) {
        N s = get<N>(ram, obj + 0x78 + j) + get<N>(ram, inst + 0x94 + j) * k;
        if (s < zero)
            s = s + one;
        if (one < s)
            s = s - one;
        put(ram, obj + 0x78 + j, s);
    }
}

// §3: the occlusion fade.
template <class N> N occlusion(ByteSpan ram, u32 inst, const Rows<N>& obj_rows) {
    const N zero = N::raw(0), one = N::raw(kOne), edge = N::raw(0x45800000); // 4096.0
    const N w = get<N>(ram, inst + 0x74), tmin = get<N>(ram, inst + 0x78);
    const Four<N> pos = obj_rows[3], dir = obj_rows[2], cam = four<N>(ram, kCamPos);
    const bool side = madd((cam[0] - pos[0]) * dir[0], cam[2] - pos[2], dir[2]) < zero;
    const Rows<N> pm = times(rows<N>(ram, kProj), obj_rows);
    const auto project = [&](N x) {
        Four<N> p = xform(pm, Four<N>{{x, zero, zero, one}});
        p.v[0] = p[0] * (one / p[3]); // only x and w are looked at
        return p;
    };
    const Four<N> a = project(-w), b = project(w);
    N t = one;
    const u32 end = rd32(ram, kTableEnd);
    for (u32 e = kTable; e != end; e += 0x30) {
        const Four<N> ep = four<N>(ram, e);
        if ((madd((ep[0] - pos[0]) * dir[0], ep[2] - pos[2], dir[2]) < zero) == side)
            continue;
        const N ex = whole<N>(s32(rd32(ram, e + 0x20)));
        N lo, hi;
        if (a[3] <= zero) {
            if (b[0] < ex)
                lo = b[0], hi = edge;
            else
                lo = zero, hi = b[0];
        } else if (b[3] <= zero) {
            if (a[0] < ex)
                lo = a[0], hi = edge;
            else
                lo = zero, hi = a[0];
        } else if (a[0] < b[0]) {
            lo = a[0], hi = b[0];
        } else {
            lo = b[0], hi = a[0];
        }
        if (!(lo < ex) || !(ex < hi))
            continue;
        const N band = (get<N>(ram, kNear) / get<N>(ram, e + 0x18)) * N::raw(0x43FA0000); // 500.0
        const N dl = ex - lo, dh = hi - ex, t1 = zero < dl ? (band - dl) / band : one, t2 = zero < dh ? (band - dh) / band : one;
        if (t1 < t)
            t = t1;
        if (t2 < t)
            t = t2;
    }
    return t < tmin ? tmin : t;
}

template <class N> void update(std::span<u8> ram, u32 obj, s32 pass, const StageFadeHooks& hooks) {
    const N zero = N::raw(0), one = N::raw(kOne);
    const u32 inst = rd32(ram, obj + 0x84);
    if (s32(s8(rd8(ram, obj + 0xA5))) != pass || rd8(ram, obj + 0xA6) == 0 || rd32(ram, obj + 0x98) == 0) {
        wr8(ram, obj + 0xA4, 0);
        return;
    }
    const u32 flags = rd32(ram, inst + 0x50);
    if (flags & 0x400)
        scroll<N>(ram, obj, inst);
    const Rows<N> view = rows<N>(ram, kView);
    const Four<N> own[2] = {four<N>(ram, obj + 0x50), four<N>(ram, obj + 0x30)};
    Four<N> seen[2];
    turn(view, own, seen, 2);
    const Four<N>& c = seen[0];
    put_four(ram, obj + 0x60, c);
    put_four(ram, obj + 0x40, seen[1]);
    const u32 radius = rd32(ram, obj + 0x70);
    const N r = N::raw(radius);
    u32 result = sphere(ram, c, r, kView + 0x150, kView + 0x180);
    if (result == 2)
        result = (flags & 2) ? sphere(ram, c, r, kView + 0x190, kView + 0x1C0) : 1;
    if (pass == 1) {
        if (hooks.pass1_test(ram, obj + 0x50, radius) != 0)
            result = 0;
        wr8(ram, obj + 0xA4, u8(result));
        return;
    }
    if (result == 0) {
        wr8(ram, obj + 0xA4, 0);
        return;
    }
    const Rows<N> obj_rows = flags & 0x270 ? rows<N>(ram, obj) : Rows<N>{}; // (b), (c), (d) and (f) want them
    const Four<N> cam = four<N>(ram, kCamPos);
    const auto of = [&](u32 at) { return get<N>(ram, inst + at); };
    bool no_ease = rd32(ram, kNoEase) != 0;
    N t = one;
    if (flags & 0x100) { // (a) facing
        const Four<N> tg = four<N>(ram, kCamTarget);
        N u = cos_xz(Four<N>{{cam[0] - tg[0], cam[1] - tg[1], cam[2] - tg[2], cam[3] - tg[3]}}, four<N>(ram, obj + 0x20));
        N hi = of(0x54), lo = of(0x58);
        if (hi <= lo)
            u = -u, hi = -hi, lo = -lo;
        t = ramp(u - lo, hi - lo);
    }
    bool to_distance = false;
    if (t == one) {
        if (rd32(ram, kSkipFades) != 0) {
            to_distance = true;
        } else {
            if (flags & 0x40) { // (b) depth of the object's ends
                const Rows<N> vm = times(view, obj_rows);
                const N h = of(0x84), z1 = xform(vm, Four<N>{{-h, zero, zero, one}})[2], z2 = xform(vm, Four<N>{{h, zero, zero, one}})[2];
                const N m = z1 < z2 ? z1 : z2, base = of(0x80), d = of(0x7C) - base;
                t = d < zero ? ramp(-(m - base), -d) : ramp(m - base, d);
            }
            if (flags & 0x20) // (c) occlusion
                t = occlusion(ram, inst, obj_rows);
            if (t == one) {
                bool near_fighter = false;
                if (flags & 0x10) { // (d)
                    const Four<N> pv = xform(view, obj_rows[3]), pp = xform(rows<N>(ram, kProj), obj_rows[3]);
                    if (pv[2] < zero) {
                        near_fighter = true;
                    } else if (const u32 end = rd32(ram, kTableEnd); end != kTable) {
                        // The same for each fighter: the original works both out again every time.
                        const N x = pp[0] / pp[3], lim = of(0x70) * (get<N>(ram, kNear) / pv[2]);
                        for (u32 e = kTable; e != end && !near_fighter; e += 0x30) {
                            const N dx = x - whole<N>(s32(rd32(ram, e + 0x20)));
                            near_fighter = (dx < zero ? -dx : dx) < lim;
                        }
                    }
                }
                if (near_fighter || (flags & 8)) { // (e) depth fade
                    const N z = get<N>(ram, obj + 0x48) - of(0x68), far = get<N>(ram, kFar);
                    if (z < far) {
                        const N z0 = of(0x64), u = z - z0;
                        t = zero;
                        if (!(u < zero))
                            if (t = (u * (one / (far - z0))) * of(0x6C); t < zero)
                                t = zero;
                    } else {
                        t = one;
                    }
                }
                to_distance = t == one;
            }
        }
    }
    if (to_distance && (flags & 0x200)) { // (f) distance
        no_ease = true;
        const Four<N>& p = obj_rows[3];
        const N dx = cam[0] - p[0], dy = cam[1] - p[1], dz = cam[2] - p[2], dist = sqrt(madd(madd(dx * dx, dy, dy), dz, dz));
        const N lo = of(0x60), d = of(0x5C) - lo;
        t = d < zero ? ramp(-(dist - lo), -d) : ramp(dist - lo, d);
    }
    // (g) clamp
    if (t < get<N>(ram, kFadeFloor))
        t = zero;
    if (one < t)
        t = one;
    // §4 easing
    if (!no_ease) {
        const N old = get<N>(ram, obj + 0x74), step = get<N>(ram, kEaseStep), diff = old - t;
        if (step < diff)
            t = old - step;
        else if (diff < get<N>(ram, kEaseLow))
            t = old + step;
    }
    put(ram, obj + 0x74, t);
    if (t == zero)
        result = 0;
    wr8(ram, obj + 0xA4, u8(result));
}
} // namespace

void stage_object_update(std::span<u8> ram, u32 obj, s32 pass, const StageFadeHooks& hooks) {
    exact_picture ? update<F>(ram, obj, pass, hooks) : update<Real>(ram, obj, pass, hooks);
}

u32 view_sphere(ByteSpan ram, const u32* c, u32 r, u32 p1, u32 p2) {
    return sphere(ram, Four<F>{{F::raw(c[0]), F::raw(c[1]), F::raw(c[2]), F::raw(c[3])}}, F::raw(r), p1, p2);
}

} // namespace t4r::fight
