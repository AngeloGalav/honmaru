// The body pose writer, the original's 0x182D28 (docs/formats/skeleton.md §5.8 "The body writer").

#include "fight/body_pose.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include "base/memo.h"
#include "fight/vec4.h"
#include "fight/yaw.h"

namespace t4r::fight {

using namespace vec;

namespace {

constexpr u32 kOne = 0x3F800000;
constexpr u32 kPio2 = 0x3FC90FDB;    // f32 at 0x355BA4/A8/AC
constexpr u32 kChannelBone = 0x2DBA00; // s16[23]: body channel -> node (runtime table)

// fn @ 0x18D968: the VU0 sine polynomial at t = pi/2 -+ a (c, the cosine of a), then
// s = +-sqrt(1 - c*c) with the sign of a. Returns {s, c}.
static std::array<u32, 2> sincos_of(u32 a) {
    constexpr u32 c0 = 0x362E9C14, c1 = 0xB94FB21F, c2 = 0x3C08873E, c3 = 0xBE2AAAA4; // f32[4]@0x2D89B0
    const bool neg = lt(a, 0);
    const u32 t = neg ? ee::add(kPio2, a) : ee::sub(kPio2, a);
    const u32 t2 = ee::mul(t, t);
    u32 c = ee::add(0, t);
    c = ee::add(c, ee::mul(ee::mul(c3, t), t2));
    c = ee::add(c, ee::mul(ee::mul(ee::mul(c2, t), t2), t2));
    c = ee::add(c, ee::mul(ee::mul(ee::mul(ee::mul(c1, t), t2), t2), t2));
    c = ee::add(c, ee::mul(ee::mul(ee::mul(ee::mul(ee::mul(c0, t), t2), t2), t2), t2));
    c = ee::add(0, c);
    const u32 q = ee::sqrt(ee::sub(kOne, ee::mul(c, c)));
    return {neg ? ee::sub(0, q) : ee::add(0, q), c};
}
std::array<u32, 2> vu_sincos(u32 a) {
    static constinit Memo32<2> s_last;
    u32 r[2];
    s_last.get(a, r, [a](u32* to) {
        const auto [s, c] = sincos_of(a);
        to[0] = s, to[1] = c;
    });
    return {r[0], r[1]};
}

// 0x2519A0(dst, src): src's rows 0 and 1 made orthonormal (Gram-Schmidt), row 2 their cross product,
// row 3 copied.
Mat orthonormal(const Mat& m) {
    Mat o;
    o[0] = normalize3(m[0]);
    o[1] = normalize3(sub4(m[1], scale4(o[0], dot3(m[1], o[0]))));
    o[2] = cross_vu(o[0], o[1]);
    o[3] = m[3];
    return o;
}

// Rows a, b of a frame: a normalised, b made orthogonal to it and normalised, c = a x b.
void frame(V4& a, V4& b, V4& c) {
    a = normalize3(a);
    b = normalize3(sub4(b, scale4(a, dot3(b, a))));
    c = cross_vu(a, b);
}

V4 v4(float x, float y, float z, float w) {
    return {{ee::from_host(x), ee::from_host(y), ee::from_host(z), ee::from_host(w)}};
}

} // namespace

// The original makes the three rotations' rows, most of whose numbers are nothing, and multiplies them whole, each row as
// ACC = p * s, ACC[lane] += q[lane] * 1.0, ACC + r * u. What is left of that is below: a product by nothing is a nothing with a sign, which
// changes only a sum that is nothing itself. The first products are by the row vf9 had from the routine before, whose signs count so.
void euler_matrix(std::span<u8> ram, u32 dst, u32 e, u32 vf9[4]) {
    wr32(ram, dst + 0x3C, kOne);
    const u32 x = rd32(ram, e), y = rd32(ram, e + 4), z = rd32(ram, e + 8);
    V4 r[3];
    euler_rows(r, x, y, z, vf9);
    store(ram, dst, r[0]);
    store(ram, dst + 0x10, r[1]);
    store(ram, dst + 0x20, r[2]);
}
void euler_rows(V4 r[3], u32 ex, u32 ey, u32 ez, u32 vf9[4]) {
    using ee::fast::near_add, ee::fast::near_mul; // the skeleton calls this over a hundred times a frame
    const auto with = [](u32 x, u32 nothing) { return x << 1 ? x : x & nothing & 0x80000000u; }; // x and a nothing with that sign
    const auto less = [](u32 x) { return x << 1 ? ee::neg(x) : 0u; };                            // 0 - x
    const auto plus = [](u32 x) { return x << 1 ? x : 0u; };                                     // 0 + x
    const auto [sx, cx] = vu_sincos(ex);
    const auto [sy, cy] = vu_sincos(ey);
    const auto [sz, cz] = vu_sincos(ez);
    const u32 y0 = plus(cy), z1x = less(sz), z0x = plus(cz), z0y = plus(sz);
    r[0] = {{with(near_mul(z0x, y0), z1x), with(near_mul(z0y, y0), z0x), less(sy), 0}};
    const auto row = [&](u32 u, u32 y) { // from {0, y, u} of the turn around x
        const u32 x = with(near_mul(plus(sy), u), vf9[0]), z = with(near_mul(y0, u), vf9[2]);
        return V4{{near_add(near_mul(z0x, x), near_mul(z1x, y)), near_add(near_mul(z0y, x), near_mul(z0x, y)), with(z, x & y), x & y & 0x80000000u}};
    };
    r[1] = row(plus(sx), plus(cx)), r[2] = row(plus(cx), less(sx));
    vf9[0] = z0x, vf9[1] = z0y, vf9[2] = 0, vf9[3] = 0;
}

// One row B times the y rotation (rows y0, y1, y2): vmulax/vmadday/vmaddz, so mul then two madds.
namespace {
V4 mul_row_y(const V4& B, const V4& y0, const V4& y1, const V4& y2) {
    V4 o;
    for (u32 l = 0; l < 4; l++)
        o.v[l] = ee::madd(ee::madd(ee::mul(y0.v[l], B.v[0]), y1.v[l], B.v[1]), y2.v[l], B.v[2]);
    return o;
}
// One row B times the x rotation, whose first row is the implicit (1,0,0,0): vmulay, then the
// vmaddaw.x that adds B.x·1.0 to lane x only, then vmaddz.
V4 mul_row_x(const V4& B, const V4& x1, const V4& x2) {
    V4 o;
    for (u32 l = 0; l < 4; l++) {
        u32 acc = ee::mul(x1.v[l], B.v[1]);
        if (l == 0)
            acc = ee::madd(acc, B.v[0], kOne);
        o.v[l] = ee::madd(acc, x2.v[l], B.v[2]);
    }
    return o;
}
} // namespace

void euler_matrix_zyx(std::span<u8> ram, u32 dst, u32 e) {
    const V4 zero{};
    const auto [s2, c2] = vu_sincos(rd32(ram, e + 8));  // the z step
    V4 r0 = zero, r1 = zero;
    r0.v[0] = ee::add(0, c2), r0.v[1] = ee::add(0, s2);
    r1.v[0] = ee::sub(0, s2), r1.v[1] = ee::add(0, c2);
    const auto [s1, c1] = vu_sincos(rd32(ram, e + 4));  // the y step
    V4 y0 = zero, y1 = zero, y2 = zero;
    y0.v[0] = ee::add(0, c1), y0.v[2] = ee::sub(0, s1);
    y1.v[1] = kOne;  // vaddw.y: vf0.w
    y2.v[0] = ee::add(0, s1), y2.v[2] = ee::add(0, c1);
    r0 = mul_row_y(r0, y0, y1, y2);
    r1 = mul_row_y(r1, y0, y1, y2);
    const auto [s0, c0] = vu_sincos(rd32(ram, e));  // the x step
    V4 x1 = zero, x2 = zero;
    x1.v[1] = ee::add(0, c0), x1.v[2] = ee::add(0, s0);
    x2.v[1] = ee::sub(0, s0), x2.v[2] = ee::add(0, c0);
    store(ram, dst, mul_row_x(r0, x1, x2));
    store(ram, dst + 0x10, mul_row_x(r1, x1, x2));
    store(ram, dst + 0x20, mul_row_x(y2, x1, x2));  // vf8: the y step's third row, unmultiplied
}

namespace {
T4R_THREAD_LOCAL u32 s_vf9[4] = {0, 0, 0, 0};
u32 s_lane_vf9[4] = {0, 0, 0, 0};
std::atomic<uintptr_t> s_lane{0}; // where on the stack its owner is; what that calls is below, and never so deep
constexpr uintptr_t kLaneDepth = 0x8000;
} // namespace

u32* vu0_vf9() {
    const uintptr_t lane = s_lane.load(std::memory_order_relaxed);
    return lane && lane - uintptr_t(__builtin_frame_address(0)) < kLaneDepth ? s_lane_vf9 : s_vf9;
}
[[gnu::noinline]] Vf9Lane::Vf9Lane() { s_lane.store(uintptr_t(this) + 0x100, std::memory_order_relaxed); }
Vf9Lane::~Vf9Lane() { s_lane.store(0, std::memory_order_relaxed); }
void Vf9Lane::join() { std::copy_n(s_lane_vf9, 4, s_vf9); }

void body_write(std::span<u8> ram, u32 f, u32 recs, u32 nodes) {
    const u32 euler = rd32(ram, rd32(ram, f + 0xF08) + 0x1A0); // rest rotations, 12 bytes per node
    store_m(ram, f + 0xE10, load_m(ram, f + 0xDD0)); // the fighter matrix from its pending copy
    for (u32 c = 22; c >= 3; c--)
        quat_matrix(ram, nodes + u32(s32(s16(rd16(ram, kChannelBone + 2 * c)))) * 0x90, recs + 0x10 * c);
    const Mat n1 = load_m(ram, nodes + 0x90); // channel 4's rotation, before the solve
    u32* vf9 = vu0_vf9();
    euler_matrix(ram, nodes + 0x120, euler + 0x18, vf9);
    const Mat n13 = load_m(ram, nodes + 0x750);
    // Four points: two in node 13's frame (A, and B whose x is channel 6's x), two in node 1's.
    const V4 A = vec_mat(n13, v4(-130, 400, 0, 1)); // f32[4]@0x32A520
    V4 B{{rd32(ram, recs + 0x60), 0, 0, kOne}};
    B = vec_mat(n13, B);
    const V4 C = vec_mat(n1, v4(130, -400, 0, 1)); // 0x32A530
    const V4 D = vec_mat(n1, v4(400, 0, 0, 1));    // 0x32A540
    // Node 1: x along C + A, y toward D; then x along B + D, z kept as close as possible.
    V4 r0 = add3(C, A), r1 = D, r2;
    frame(r0, r1, r2);
    r0 = normalize3(add3(B, D));
    r2 = normalize3(sub4(r2, scale4(r0, dot3(r2, r0))));
    r1 = cross_vu(r2, r0);
    store(ram, nodes + 0x90, r0);
    store(ram, nodes + 0xA0, r1);
    store(ram, nodes + 0xB0, r2);
    // Node 2: from E (0x32A550) in the new node 1, x toward C, then x toward D; expressed in node 1.
    const V4 E = vec_mat(load_m(ram, nodes + 0x90), v4(130, 0, 0, 1));
    r0 = sub4(C, E), r1 = sub4(D, E);
    frame(r0, r1, r2);
    r0 = normalize3(sub4(D, E));
    r2 = normalize3(sub4(r2, scale4(r0, dot3(r2, r0))));
    r1 = cross_vu(r2, r0);
    store_m(ram, nodes + 0x120, orthonormal({r0, r1, r2, load(ram, nodes + 0x150)}));
    const Mat inv1 = rigid_inverse(load_m(ram, nodes + 0x90));
    const Mat n2 = load_m(ram, nodes + 0x120);
    Mat m = mat_mul(n2, inv1);
    m[3] = n2[3];
    store_m(ram, nodes + 0x120, m); // 0x18DD88
    for (u32 l = 0; l < 4; l++)
        vf9[l] = inv1[1].v[l]; // 0x1D57C0 left M's row 1 in vf9
    euler_matrix(ram, nodes + 0x990, euler + 0xCC, vf9); // the toes
    euler_matrix(ram, nodes + 0xBD0, euler + 0xFC, vf9);
}

} // namespace t4r::fight
