// The replay/record director, ported from the facts in docs/specs/replay_director.md (the
// original's 0x19C1B0). No arguments, no return value used; every callee is unported and runs
// through the dispatcher hook, as the original jal'd it.

#include "fight/replay_director.h"

namespace t4r::fight {

namespace {

constexpr u32 kMode = 0x3577C8;       // 0 normal, 1 record, 2 replay
constexpr u32 kRecBuf = 0x3577C0;     // record buffer pointer (+0x1C = frame counter)
constexpr u32 kFramePtr0 = 0x3577D0;  // per-fighter current frame-data pointer
constexpr u32 kDone = 0x2AC860;       // replay stream exhausted flag
constexpr u32 kFighter0 = 0x2A9420;   // fighter pointers, stride 0xF20
constexpr u32 kTick = 0x35601C;       // phase tick counter
constexpr u32 kKind = 0x2A8BF8;       // kind word
constexpr u32 kGate54 = 0x356054;     // tail gate word (& 0x8F0)

} // namespace

void replay_director(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 mode = rd32(ram, kMode);
    if (mode != 2) {
        if (mode == 1) { // §1: the record frame counter
            const u32 buf = rd32(ram, kRecBuf);
            wr32(ram, buf + 0x1C, rd32(ram, buf + 0x1C) + 1);
        }
    } else {
        if (rd32(ram, kDone) == 0) {
            // §2: one frame step per fighter. Every path stores base + idx*4 at
            // 0x3577D0 + i*4 (the advance path stores the incremented idx); the stream's own
            // fields are never written.
            for (u32 i = 0; i < 2; i++) {
                const u32 f = rd32(ram, kFighter0) + i * 0xF20;
                const u32 stream = rd32(ram, f + 0xD80);
                const u32 base = rd32(ram, stream + 0xC);
                u32 idx = rd32(ram, stream + 0x4);
                const u32 cnt = rd32(ram, stream + 0x0);
                const auto store = [&] { wr32(ram, kFramePtr0 + i * 4, base + idx * 4); };
                if (call(ram, 0x001AA0E0, nullptr, 0) != 0 &&
                    call(ram, 0x001AA360, nullptr, 0) != f) {
                    store();
                    continue;
                }
                if (call(ram, 0x001AC4A0, nullptr, 0) != 0 && rd32(ram, f + 0x4C) == 0 &&
                    rd8(ram, f + 0x19D) == 1) {
                    store();
                    continue;
                }
                if (call(ram, 0x001AA0E0, nullptr, 0) != 0 && rd32(ram, kTick) < 0x1F) {
                    if (call(ram, 0x001AA0E0, nullptr, 0) == 0) {
                        store();
                        continue;
                    }
                    const u32 a0 = idx * 4;
                    if (call(ram, 0x001AD4B0, &a0, 1) == 0) {
                        store();
                        continue;
                    }
                }
                if (rd8(ram, base + idx * 4 + 2) != cnt + 1) {
                    store();
                    continue;
                }
                idx += 1;
                if (idx >= rd32(ram, stream + 0x8))
                    wr32(ram, kDone, 1);
                store();
            }
        }
        if (rd32(ram, kDone) != 0) {
            // §3: playback state 2 -> 3 (countdown 8); the kind-7 starter when idle.
            if (call(ram, 0x001AA0C0, nullptr, 0) != 0)
                call(ram, 0x001A9FC0, nullptr, 0);
            if ((rd32(ram, kKind) ^ 7) == 0 && call(ram, 0x001AA0E0, nullptr, 0) == 0) {
                const u32 z1[2] = {0, 1}; // 19BE08 clears 0x2AC860 and writes 0x3577C8 = a0
                call(ram, 0x0019BE08, z1, 2);
                const u32 z0[1] = {0};
                call(ram, 0x001AC478, z0, 1);
            }
        }
        // §4: the apply block when the countdown expired. Each jal's delay slot sets the
        // callee's a0 (the callee sees the post-delay-slot registers, spec Traps): 98DD0
        // gets 0x19, A9050 gets 1, AA0D0 gets 0 on both paths.
        if (call(ram, 0x001AA060, nullptr, 0) != 0) {
            call(ram, 0x0019AC20, nullptr, 0);
            const u32 z0[1] = {0};
            if (call(ram, 0x001AA0E0, nullptr, 0) != 0) {
                const u32 f0a[1] = {rd32(ram, kFighter0)};
                u32 v = call(ram, 0x001AA398, f0a, 1); // A398(f0)
                const u32 a1[2] = {rd32(ram, kFighter0), v};
                v = call(ram, 0x0019A2E0, a1, 2); // 9A2E0(f0, v)
                const u32 f1a[1] = {rd32(ram, kFighter0 + 4)};
                v = call(ram, 0x001AA398, f1a, 1); // A398(f1) — the 0x19C39C delay slot
                const u32 a2[2] = {rd32(ram, kFighter0 + 4), v};
                v = call(ram, 0x0019A2E0, a2, 2); // 9A2E0(f1, v)
                call(ram, 0x001AD450, z0, 1); // AD450(0) — the 0x19C3B0 delay slot
                call(ram, 0x001AC8F8, z0, 1);
                const u32 x19[1] = {0x19};
                call(ram, 0x00198DD0, x19, 1); // 98DD0(0x19) — the 0x19C3C0 delay slot
                wr8(ram, 0x2A8BFC, 1); // the sb at 0x19C3CC
                const u32 one[1] = {1};
                call(ram, 0x001A9050, one, 1); // A9050(1) — the 0x19C3D4 delay slot
                const u32 f0b[1] = {rd32(ram, kFighter0)};
                call(ram, 0x001AD730, f0b, 1);
                const u32 f1b[1] = {rd32(ram, kFighter0 + 4)};
                call(ram, 0x001AD730, f1b, 1);
                const u32 f0c[1] = {rd32(ram, kFighter0)};
                call(ram, 0x001AEB38, f0c, 1);
                const u32 f1c[1] = {rd32(ram, kFighter0 + 4)};
                call(ram, 0x001AEB38, f1c, 1);
                call(ram, 0x001AA0D0, z0, 1); // AA0D0(0) — the 0x19C3FC delay slot
            } else {
                call(ram, 0x001AA0D0, z0, 1); // AA0D0(0)
            }
            return; // the b at 0x19C400 jumps to the epilogue: the tail below does NOT run
        }
    }

    // §5: the tail, reached on every path except the apply chain above.
    call(ram, 0x001AABD8, nullptr, 0);
    if (call(ram, 0x001DFFD0, nullptr, 0) == 0)
        return;
    if (call(ram, 0x0019AAA8, nullptr, 0) == 0)
        return;
    if ((rd32(ram, kGate54) & 0x8F0) == 0)
        return;
    for (const u32 c : {1u, 2u, 0xBu, 0x17u, 0x1Au}) // the getter is called up to five times
        if (call(ram, 0x001BB590, nullptr, 0) == c)
            return;
    if (rd32(ram, kTick) < 3)
        return;
    const u32 z0[1] = {0};
    call(ram, 0x0019AAE8, z0, 1);
    call(ram, 0x001DE050, z0, 1);
    call(ram, 0x001DFFD8, z0, 1);
    // The 0x19C4E8 delay slot of the DFFE8 jal copies v0 BEFORE DFFE8 runs: a0 = DFFE0's
    // return (lb 0x357890); the 0x19C4F4 delay slot then sets a1 = DFFE8's (lb 0x357891).
    const u32 v0 = call(ram, 0x001DFFE0, nullptr, 0);
    const u32 v1 = call(ram, 0x001DFFE8, nullptr, 0);
    const u32 vv[2] = {v0, v1};
    call(ram, 0x00197888, vv, 2);
}

} // namespace t4r::fight
