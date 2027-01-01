// A frame's drawing around the display list (J8.6), ported from docs/specs/draw_pass.md §2 and §8.

#include "fight/draw_frame.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "fight/camera_view.h"
#include "fight/draw_fighters.h"
#include "fight/draw_nodes.h"
#include "fight/draw_scene.h"
#include "fight/real.h"
#include "fight/second_pose.h"
#include "sdk/rand.h"
#include "sdk/sqrt.h"

namespace t4r::fight {

namespace {

using namespace vec;
using ee::F;

constexpr u32 kFighters = 0x2A9420;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
F chance(std::span<u8> ram) { return ee::int_to_f(s32(sdk::rand_lcg(ram))) / F::raw(0x4F000000); }

Mat console_matrix() { // the camera's, as the console has it, while the picture is wide
    Mat m;
    for (u32 k = 0; k < 16; k++)
        m[k / 4].v[k % 4] = console_screen[k];
    return m;
}

// 0x208388: whether the fight's end shows the winner in lamps of their own.
u32 own_lamps(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x25C028) == 0) {
        const u32 state = out(0x1BB590);
        return state == 1 || state == 2 || (state >= 9 && state <= 13) || (state >= 22 && state <= 26) || (state >= 28 && state <= 30);
    }
    const u32 winner = rd32(ram, rd32(ram, 0x357468) + 0x1754);
    if (ram[winner + 0x19B] == 0)
        return 0;
    const u32 stage = out(0x197A98);
    if (stage != 14 && stage != 15)
        return 0;
    const u32 move = rd16(ram, rd32(ram, winner + 0xC0) + 0x14);
    return stage == 14 ? move == 0xAB81 || move == 0xAB82 : move == 0x9FFD;
}

// 0x2082C0: the turn that looks along `v`.
Mat turn_along(std::span<u8> ram, StepCall call, const V4& v, u32 sp) {
    const Out out{ram, call};
    const u32 flat = ee::sqrt(ee::add(ee::mul(v.v[0], v.v[0]), ee::mul(v.v[1], v.v[1])));
    const u32 up = out(0x297EA8, {}, {v.v[2] ^ 0x80000000, flat});
    const u32 side = out(0x297EA8, {}, {v.v[1], v.v[0]});
    store(ram, sp + 0x40, V4{});
    store(ram, sp + 0x70, V4{{0, 0, 0, 0x3F800000}});
    store(ram, sp, V4{{0, up, side, 0}});
    out(0x18D9E0, {sp + 0x40, sp});
    return load_m(ram, sp + 0x40);
}

// A lamp's flicker: two waves {now, to, rising}, their product at +0x18. `c`: chance, two sizes, middle, the most a frame; chance,
// two sizes, the most.
void wave_aim(std::span<u8> ram, u32 wave, u32 c, bool middle) {
    if (!(chance(ram) < real(ram, c)))
        return;
    const F one = F::raw(0x3F800000), two = F::raw(0x40000000);
    F to = chance(ram) * real(ram, c + 4) * real(ram, c + 8);
    to = (middle ? to + to - real(ram, c + 12) : to) + one;
    wr32(ram, wave + 8, real(ram, wave) < to);
    put(ram, wave + 4, two < to ? two : to);
}
void wave_step(std::span<u8> ram, u32 wave, F most) {
    const F one = F::raw(0x3F800000);
    F now = real(ram, wave), by = chance(ram) * (real(ram, wave + 4) - now);
    if (most < by)
        by = most;
    now = now + by;
    if (rd32(ram, wave + 8) != 0 && real(ram, wave + 4) <= now) {
        wr32(ram, wave + 8, 0);
        put(ram, wave + 4, one);
    }
    if (most < now)
        now = most;
    put(ram, wave, now < one ? one : now);
}
void flicker(std::span<u8> ram, u32 lamp, u32 c) {
    const F one = F::raw(0x3F800000), two = F::raw(0x40000000);
    wave_aim(ram, lamp, c, true);
    wave_aim(ram, lamp + 0xC, c + 0x10, false);
    wave_step(ram, lamp, real(ram, c + 0x1C));
    wave_step(ram, lamp + 0xC, real(ram, c + 0x20));
    if (one < real(ram, lamp + 0x18))
        sdk::rand_lcg(ram); // its use is overwritten
    F both = real(ram, lamp + 0xC) * real(ram, lamp);
    if (two < both)
        both = two;
    put(ram, lamp + 0x18, both < one ? one : both);
}

#if defined(T4R_CHECK_KEPT)
constexpr bool kCheckKept = true;
#else
constexpr bool kCheckKept = false;
#endif

// The way back from the bind pose, a matrix a bone: a rig's bind pose stays as it is loaded, so what was worked out from the same numbers is
// kept. Only this side of the game's memory: nothing of it is stored there.
std::atomic<u32> s_binds{1}; // another number each time they were written (binds_anew)
struct Back {
    u32 rig = 0, at = 0, made = 0, turn = 0;
    bool whole = false;
    Mat root{}, inverse{};
    std::vector<Mat> bind, back;
    std::vector<Rows4> plain; // `back` in ordinary floats
};
Back& back_of(u32 rig) {
    T4R_THREAD_LOCAL Back all[2]; // the two fighters'
    for (Back& b : all)
        if (b.rig == rig)
            return b;
    T4R_THREAD_LOCAL u32 turn = 0;
    Back& b = all[turn++ & 1];
    b.rig = rig, b.whole = false;
    return b;
}

// 0x182BB8: from the bind pose to the camera, a matrix a bone.
void bones_ready(std::span<u8> ram, u32 rig, const Mat& view, Back& known) {
    const u32 bones = rd32(ram, rig + 0x18C), bind = rd32(ram, rig + 0x194), to = rd32(ram, rig + 0x190), n = rd32(ram, rig + 0x178);
    if (known.bind.size() != n)
        known.bind.assign(n, Mat{}), known.back.assign(n, Mat{}), known.plain.assign(n, Rows4{}), known.whole = false;
    const Rows4 seen = Rows4::of(view);
    // For the picture the pose itself is only read when it was written, and a bone of it in sixteen each time.
    const u32 made = s_binds, turn = known.turn++;
    const bool still = !exact_picture && known.whole && known.at == bind && known.made == made;
    known.at = bind, known.made = made;
    const Mat root = load_m(ram, bind);
    if (n && std::memcmp(&root, &known.root, sizeof root) != 0)
        known.root = root, known.inverse = rigid_inverse(root), known.whole = false;
    for (u32 k = 0; k < n; k++) {
        if (!still || !known.whole || (k + turn) % 16 == 0 || kCheckKept)
            if (const Mat own = load_m(ram, bind + 0x40 * k); !known.whole || std::memcmp(&own, &known.bind[k], sizeof own) != 0) {
                if (kCheckKept && still)
                    std::fprintf(stderr, "kept: bone %u of the rig at 0x%X has another bind pose\n", k, rig);
                known.bind[k] = own, known.back[k] = rigid_inverse(mat_mul(own, known.inverse)), known.plain[k] = Rows4::of(known.back[k]);
            }
        if (exact_picture) {
            store_m(ram, to + 0x40 * k, mat_mul(mat_mul(known.back[k], load_m(ram, bones + 0x90 * k + 0x40)), view));
            continue;
        }
        // Only the picture has these: what hits and pushes goes by the bones themselves.
        const Rows4 bone = Rows4::ram(ram, bones + 0x90 * k + 0x40);
        u8* const out = ram.subspan(to + 0x40 * k, 0x40).data();
        for (u32 r = 0; r < 4; r++)
            moved(seen.r, moved(bone.r, known.plain[k].r[r])).to(out + 16 * r);
    }
    known.whole = n != 0;
}

// The bones that wait for the fighters' drawing, which alone reads them: a helper may do both.
struct Waiting {
    u32 rig = 0;
    Mat view{};
    Back* known = nullptr; // the game's thread's
};
struct Bones {
    bool may = false;
    u32 n = 0;
    Waiting of[2];
};
T4R_THREAD_LOCAL Bones s_bones;

// 0x1FF930: the rig's constants for the geometry programs.
void rig_ready(std::span<u8> ram, StepCall call, u32 rig, const Mat& view) {
    store(ram, rig, normalize3(sub4(V4{{0, 0, 0, 0x3F800000}}, load(ram, rig + 0x160))));
    copy_m(ram, rig + 0x20, Out{ram, call}(0x216658, {0}));
    Mat lamps = transpose(load_m(ram, rig + 0xE0));
    for (u32 k = 0; k < 3; k++) {
        lamps[k].v[3] = 0;
        lamps[k] = normalize3(vec_mat(view, lamps[k]));
    }
    store(ram, rig + 0x10, lamps[0]);
    lamps = transpose(lamps);
    lamps[0].v[3] = lamps[1].v[3] = lamps[2].v[3] = 0, lamps[3] = V4{};
    store_m(ram, rig + 0x60, lamps);
    copy_m(ram, rig + 0xA0, rig + 0x120);
    wr32(ram, rig + 0xAC, rd32(ram, 0x35741C));
    wr32(ram, rig + 0xBC, rd32(ram, 0x357420));
}

void end_list(std::span<u8> ram, u32 at) {
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, at + k, k ? 0 : 0x70000000);
}

} // namespace

void binds_anew() { s_binds++; }
void bones_may_wait(bool may) { s_bones.may = may && !exact_picture, s_bones.n = 0; }
const void* bones_waiting(u32 rig) {
    for (u32 k = 0; k < s_bones.n; k++)
        if (s_bones.of[k].rig == rig)
            return &s_bones.of[k];
    return nullptr;
}
void bones_work(std::span<u8> ram, const void* waiting) {
    const Waiting& it = *static_cast<const Waiting*>(waiting);
    bones_ready(ram, it.rig, it.view, *it.known);
}

void lamps_ready(std::span<u8> ram, StepCall call, u32 set, u32 to, u32 sp) {
    const Out out{ram, call};
    const u32 own = own_lamps(ram, call);
    wr32(ram, 0x357984, own);
    store_m(ram, to, Mat{});
    store_m(ram, to + 0x40, Mat{});
    const u32 at = own ? 0x2C61C0 : 0x1B21790 + 0x50 * set, lamps = rd32(ram, at + 4);
    Mat turn{};
    if (own) { // they turn with the camera
        const Mat back = rigid_inverse(turn_along(ram, call, load(ram, lamps + 0x10), sp));
        out(0x216718, {sp + 0x90, 0});
        out(0x2166C0, {sp + 0x80, 0});
        V4 look = sub4(load(ram, sp + 0x80), load(ram, sp + 0x90));
        look.v[3] = 0;
        turn = mat_mul(back, turn_along(ram, call, look, sp));
    }
    for (u32 k = 0; k < 3; k++) {
        const u32 lamp = lamps + 0x30 * k;
        const V4 way = own ? vec_mat(turn, load(ram, lamp + 0x10)) : load(ram, lamp + 0x10);
        store(ram, to + 0x40 + 0x10 * k, load(ram, lamp));
        for (u32 j = 0; j < 3; j++)
            wr32(ram, to + 0x10 * j + 4 * k, way.v[j]);
    }
    store(ram, to + 0x70, load(ram, rd32(ram, at)));
    if (rd32(ram, 0x2A8BF8) != 10)
        return;
    flicker(ram, 0x1B21750, 0x3553E0);
    flicker(ram, 0x1B21730, 0x355408);
    for (u32 k = 0; k < 2; k++) {
        V4 c = scale3(load(ram, to + 0x40 + 0x10 * k), rd32(ram, k ? 0x1B21748 : 0x1B21768));
        for (u32& x : c.v)
            x = lt(0x437F0000, x) ? 0x437F0000 : lt(x, 0) ? 0 : x;
        store(ram, to + 0x40 + 0x10 * k, c);
    }
}

void fighters_ready(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (!s_bones.may)
        chains_over();
    u32 at = 0x357958;
    for (u32 i = 0; i < 2; i++)
        if (out(0x215E60, {0x40, i}) != 0 && out(0x215600, {i}) != 0)
            wr32(ram, at, rd32(ram, rd32(ram, kFighters + 4 * i) + 0xF08)), at += 4;
    wr32(ram, 0x357960, at);
    for (u32 i = 0; i < 2; i++) {
        if (out(0x215E60, {0x40, i}) == 0)
            continue;
        const u32 fighter = rd32(ram, kFighters + 4 * i), rig = rd32(ram, fighter + 0xF08);
        lamps_ready(ram, call, rd32(ram, rig + 0x174), rig + 0xE0, sp);
        const Mat view = load_m(ram, out(0x216640, {0}));
        if (s_bones.may && bones_waiting(rig) == nullptr)
            s_bones.of[s_bones.n++] = {rig, view, &back_of(rig)};
        else
            bones_ready(ram, rig, view, back_of(rig));
        store(ram, rig + 0x160, vec_mat(view, load(ram, rd32(ram, rig + 0x18C) + 0x7C0)));
        if (const s32 want = s32(rd32(ram, rig + 0x1F0)); want < 0) // the costume to show
            wr32(ram, rig + 0x1EC, 0);
        else if (want < s32(rd32(ram, rig + 0x1E8)))
            wr32(ram, rig + 0x1EC, u32(want));
        wr32(ram, rig + 0x1F0, 0xFFFFFFFF);
        if (rd32(ram, rig + 0x208 + 0xB0 * rd32(ram, rig + 0x1EC)) < 2)
            rig_ready(ram, call, rig, view);
        // 0x182A80: where the head is on the screen
        const V4 head = mat_mul(load_m(ram, rd32(ram, rig + 0x18C) + 0x790), wide_x == 1 ? load_m(ram, out(0x216670, {0})) : console_matrix())[3];
        const V4 place = scale4(head, ee::div(0x3F800000, head.v[3]));
        wr32(ram, fighter + 0xDA8, u32(ee::to_int(place.v[0])));
        wr32(ram, fighter + 0xDAC, u32(ee::to_int(place.v[2])));
    }
}

void draw_frame(std::span<u8> ram, StepCall call) {
    const ee::Chopping chopping;
    const Out out{ram, call};
    draw_list_set(kDrawList);
    draw_sprites_start(ram, call);
    draw_rigs_start(ram);
    out(0x22A490);
    draw_list_split(ram);
    out(0x256B40);
    const bool fighters = out(0x215E78, {2}) != 0;
    if (fighters) {
        out(0x1FF888, {0, 0});
        for (u32 i = 0; i < 2; i++)
            if (out(0x215E60, {0x40, i}) != 0 && out(0x215600, {i}) != 0)
                out(0x244648, {rd32(ram, rd32(ram, kFighters + 4 * i) + 0xF08)});
        out(0x1FF888, {1, 0});
        out(0x1FF888, {2, 0});
    }
    out(0x196940);
    out(0x20DB98);
    if (fighters) {
        if (out(0x215E50, {8}) == 0)
            out(0x1FF888, {0, 1});
        out(0x1FF888, {1, 1});
        out(0x1FF888, {2, 1});
    }
    out(0x23A778);
    for (u32 i = 0; i < 2; i++) {
        if (out(0x215E60, {0x40, i}) == 0 || out(0x215600, {i}) == 0)
            continue;
        const u32 fighter = rd32(ram, kFighters + 4 * i);
        out(0x246DC8, {fighter});
        out(0x247F80, {fighter});
    }
    out(0x248498);
    out(0x249A68);
    out(0x1FEFE0);
    draw_rigs_over(ram);
    draw_beside_over(ram, call);
    draw_cloth_over(ram, call); // the last: a helper is at the cloth for the longest
    end_list(ram, draw_list_at());
}

} // namespace t4r::fight
