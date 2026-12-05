#pragma once

// Generators of the transition-walk tests (diff_requirements.cpp), shared with the transition
// end-to-end test: fighter input words and history rings, command-sequence tables and list
// entries. No game data.

#include "harness.h"

namespace t4r::diff::walk {

// A direction word: mostly numpad one-hot bits (plus the "freshly entered" bit and the L1/R1
// bits 0x800..0x4000), sometimes anything below 0x8000.
inline u16 gen_dir(Rng& r) {
    if (r.chance(0.15))
        return 0;
    if (r.chance(0.15))
        return u16(r.range(0, 0x7FFF));
    u16 d = u16(1u << r.range(1, 9));
    if (r.chance(0.3))
        d |= u16(1u << r.range(1, 9));
    if (r.chance(0.3))
        d |= 0x400;
    if (r.chance(0.3))
        d |= u16(0x800u << r.range(0, 3));
    return d;
}

inline u16 gen_btn(Rng& r) {
    switch (r.range(0, 9)) {
    case 0: return 0;
    case 1: return u16(0x4000 + r.range(0, 4));
    case 2: return u16(r.range(0, 0xFFFF));
    default: {
        u16 b = u16(r.range(1, 0xF));
        if (r.chance(0.4)) b |= u16(r.range(0, 0xF) << 4);
        if (r.chance(0.2)) b |= u16(r.range(0, 0xF) << 8);
        if (r.chance(0.5)) b |= r.chance(0.5) ? 0x1000 : 0x2000;
        return b;
    }
    }
}

// One frame of fighter input: K (+0x6CA), D (+0x6CC), P (+0x6CE).
struct Frame {
    u16 k, d, p;
};

inline Frame gen_frame(Rng& r) {
    Frame f;
    f.k = r.chance(0.1) ? 0x4004 : u16(r.range(0, 0xFFF));
    if (r.chance(0.5)) {
        // Consistent buttons: pressed implies held, released = not held.
        u16 held = u16(r.range(0, 0xF)), pressed = u16(held & r.range(0, 0xF));
        f.k = u16(pressed | held << 4 | (~held & 0xF) << 8);
    }
    const u16 dirs[] = {0x20, 0x40, 0x10, 0x02, 0x04, 0x08, 0x80, 0x100, 0x200};
    f.d = dirs[r.range(0, 8)];
    if (r.chance(0.3)) f.d |= u16(0x800u << r.range(0, 3));
    if (r.chance(0.1)) f.d = u16(r.range(0, 0xFFFF));
    f.p = r.chance(0.5) ? 1 : f.d;
    if (r.chance(0.1)) f.p = u16(r.range(0, 0xFFFF));
    return f;
}

// Fighter input words and 256-frame history rings. History values favour neutral (0x20) and the
// dash directions so the dash counters are reached.
inline void gen_input(Ee& ee, Rng& r, u32 f) {
    Frame now = gen_frame(r);
    ee.w16(f + 0x6CA, now.k);
    ee.w16(f + 0x6CC, now.d);
    ee.w16(f + 0x6CE, now.p);
    ee.w32(f + 0x6D0, r.chance(0.2) ? 1u : u32(r.range(0, 3)));
    s32 idx = r.chance(0.1) ? s32(r.range(-3, 300)) : s32(r.range(0, 255));
    ee.w32(f + 0x6DC, u32(idx));
    const bool runs = r.chance(0.6);
    u16 run_val = 0x20;
    int run_left = 0;
    for (u32 i = 0; i < 256; i++) {
        Frame h = gen_frame(r);
        if (runs) {
            if (run_left-- <= 0) {
                const u16 v[] = {0x20, 0x40, 0x10, 0x20, 0x08};
                run_val = v[r.range(0, 4)];
                run_left = int(r.range(0, 12));
            }
            h.d = run_val;
            if (r.chance(0.05)) h.d |= 0x8000;
        }
        ee.w16(f + 0x6EA + 2 * i, h.k);
        ee.w16(f + 0x8EA + 2 * i, h.d);
        ee.w16(f + 0xAEA + 2 * i, h.p);
    }
}

// Command-sequence table at header+0x12C: rows {u16 W, u16 N, ptr steps} at seq_rows, steps at seq_steps.
inline void gen_sequences(Ee& ee, Rng& r, u32 header, int rows, u32 seq_rows = 0x19000, u32 seq_steps = 0x19400) {
    ee.w32(header + 0x12C, seq_rows);
    u32 steps = seq_steps;
    for (int i = 0; i < rows; i++) {
        const u32 n = u32(r.chance(0.05) ? 0 : r.range(1, 5));
        ee.w16(seq_rows + 8 * i + 0, u16(r.chance(0.1) ? r.range(0, 2) : r.range(2, 30)));
        ee.w16(seq_rows + 8 * i + 2, u16(n));
        ee.w32(seq_rows + 8 * i + 4, steps + 4); // a step before the first is readable (n == 0)
        for (u32 s = 0; s <= n; s++) {
            ee.w16(steps + 4 * s, r.chance(0.15) ? u16(0) : r.chance(0.5) ? u16(0x20 << r.range(0, 1) >> r.range(0, 1)) : gen_dir(r));
            ee.w16(steps + 4 * s + 2, r.chance(0.4) ? 0 : gen_btn(r));
        }
        steps += 4 * (n + 1);
    }
}

inline void gen_entry(Ee& ee, Rng& r, u32 e, u16 dir_override = 0) {
    u16 dir = gen_dir(r);
    if (dir_override)
        dir = dir_override;
    else if (r.chance(0.2))
        dir = r.chance(0.5) ? u16(0x8001 + r.range(0, 1)) : u16(0x8005 + r.range(0, 5));
    ee.w16(e + 0, dir);
    ee.w16(e + 2, gen_btn(r));
    u32 flags = u32(r.range(0, 0xFFFFFFFF));
    if (r.chance(0.5)) flags &= 0x7FFFF;
    ee.w32(e + 0x0C, flags);
    ee.w8(e + 0x13, r.chance(0.15) ? u8(r.range(1, 255)) : 0);
}

} // namespace t4r::diff::walk
