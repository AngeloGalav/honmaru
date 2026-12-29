#include "fight/input.h"

#include <cstring>
#include <initializer_list>
#include "base/rounding.h"
#include "fight/cpu_ai.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "platform/side.h"

namespace t4r::fight {
namespace {

// The globals and tables (docs/specs/input.md) — addresses are facts from the executable.
constexpr u32 kTableSelect = 0x35600C;
constexpr u32 kCountdown = 0x356010;
constexpr u32 kRaw = 0x356020;
constexpr u32 kEdge = 0x356028;
constexpr u32 kPulse = 0x356030;
constexpr u32 kOn = 0x356038;
constexpr u32 kMapped = 0x356040;
constexpr u32 kMappedEdge = 0x356048;
constexpr u32 kMerged = 0x356050;
constexpr u32 kTableDefault = 0x2A8F70;
constexpr u32 kTableCustom = 0x2A8FB0;
constexpr u32 kHoldCounters = 0x357D18;

} // namespace

void input_remap(std::span<u8> ram, u32 port, u32 raw) {
    u32 table = (rd32(ram, kTableSelect) != 0 ? kTableCustom : kTableDefault) + port * 0x20;
    u32 acc = 0;
    for (u32 i = 0; i < 16; i++)
        if ((raw >> i) & 1)
            acc |= rd16(ram, table + 2 * i);
    if ((acc & 0x5000) == 0x5000)
        acc &= ~0x5000u;
    if ((acc & 0xA000) == 0xA000)
        acc &= ~0xA000u;
    acc &= 0xFFFF;
    u32 old = rd32(ram, kMapped + 4 * port);
    wr32(ram, kMapped + 4 * port, acc);
    wr32(ram, kMappedEdge + 4 * port, (acc ^ old) & acc);
}

void input_buttons(std::span<u8> ram, u32 port, u32 raw) {
    u32 old = rd32(ram, kRaw + 4 * port);
    wr32(ram, kRaw + 4 * port, raw);
    u32 edge = (old ^ raw) & raw;
    wr32(ram, kEdge + 4 * port,
         s32(rd32(ram, kCountdown)) > 0 ? edge & 0xFFFFF70Fu : edge);
    u32 pulse = 0, on = 0;
    for (u32 j = 0; j < 16; j++) { // MSB first: counter j tracks raw bit 15 - j
        pulse <<= 1;
        on <<= 1;
        u32 counter = kHoldCounters + 0x10 * port + j;
        if ((raw & (0x8000u >> j)) == 0) {
            wr8(ram, counter, 0);
        } else if ((edge & (0x8000u >> j)) == 0) {
            u32 n = (rd8(ram, counter) + 1) & 0xFF;
            wr8(ram, counter, u8(n));
            if (n >= 0x14) {
                on |= 1;
                if ((n & 3) == 0)
                    pulse |= 1;
                if (n >= 0x18)
                    wr8(ram, counter, u8(n - 4));
            }
        } else {
            wr8(ram, counter, 1);
            pulse |= 1;
            on |= 1;
        }
    }
    wr32(ram, kPulse + 4 * port, pulse);
    wr32(ram, kOn + 4 * port, on);
}

void input_merge(std::span<u8> ram) {
    wr32(ram, kMerged + 0x00, rd32(ram, kRaw + 0) | rd32(ram, kRaw + 4));
    wr32(ram, kMerged + 0x04, rd32(ram, kEdge + 0) | rd32(ram, kEdge + 4));
    wr32(ram, kMerged + 0x08, rd32(ram, kPulse + 0) | rd32(ram, kPulse + 4));
    wr32(ram, kMerged + 0x0C, rd32(ram, kOn + 0) | rd32(ram, kOn + 4));
}

void input_frame(std::span<u8> ram, u32 raw0, u32 raw1) {
    if (s32(rd32(ram, kCountdown)) > 0)
        wr32(ram, kCountdown, rd32(ram, kCountdown) - 1);
    input_remap(ram, 0, raw0);
    input_buttons(ram, 0, raw0);
    input_remap(ram, 1, raw1);
    input_buttons(ram, 1, raw1);
    input_merge(ram);
}

u32 pad_active(std::span<u8> ram, u32 port) { return rd32(ram, 0x357D84 + 4 * port); }

u32 pad_active_p2(std::span<u8> ram) { return rd32(ram, 0x357D8C); }

void pad_active_set(std::span<u8> ram, u32 port, u32 v) { wr32(ram, 0x357D84 + 4 * port, v); }

void global_357D58_set(std::span<u8> ram, u32 v) { wr32(ram, 0x357D58, v); }

u32 global_357D58_get(ByteSpan ram) { return rd32(ram, 0x357D58); }

u32 pad_present_scan(std::span<u8> ram, s32 stop) {
    for (s32 i = 1; i >= 0; --i) {
        if (i == stop)
            continue;
        if (rd32(ram, 0x357D84 + 4 * u32(i)) != 0)
            return 1;
    }
    return 0;
}

void input_rings_clear(std::span<u8> ram, u32 obj) {
    wr32(ram, obj + 0x6D8, 0);
    wr32(ram, obj + 0x6DC, 0);
    wr32(ram, obj + 0x6E0, 0);
    wr16(ram, obj + 0x6E4, 0);
    wr16(ram, obj + 0x6E6, 0);
    wr16(ram, obj + 0x6E8, 0);
    for (u32 i = 0; i < 0x100; i++) { // the three 256-entry rings (+0xAEA rides this loop:
        wr16(ram, obj + 0x6EA + 2 * i, 0); // the original reuses its cursor register)
        wr16(ram, obj + 0x8EA + 2 * i, 0);
        wr16(ram, obj + 0xAEA + 2 * i, 0);
    }
    for (u32 i = 0; i < 0x19; i++) { // the three 25-entry change logs
        wr16(ram, obj + 0xCEA + 2 * i, 0);
        wr16(ram, obj + 0xD1C + 2 * i, 0);
        wr16(ram, obj + 0xD4E + 2 * i, 0);
    }
}

void input_reacquire(std::span<u8> ram, u32 obj) {
    wr16(ram, obj + 0x6CC, 0x20);
    wr16(ram, obj + 0x6CA, 0);
    wr16(ram, obj + 0x6CE, 0);
    const u32 port = rd16(ram, obj + 0x3E) & 1;
    wr32(ram, obj + 0x6D4, rd32(ram, kMapped + 4 * port)); // the jal delay slot
    input_rings_clear(ram, obj); // the jal 0x19D838
}

u32 input_history_record(std::span<u8> ram, u32 obj) {
    const u32 i25 = u32(s32(rd32(ram, obj + 0x6E0)) % 25); // the div-by-25 remainder
    const u16 btn = rd16(ram, obj + 0x6CA);
    const u16 held = rd16(ram, obj + 0x6CC);
    const u16 fresh = rd16(ram, obj + 0x6CE);
    bool log_full = false, log_held = false;
    if (rd32(ram, obj + 0x6D8) != 0) {
        if ((btn & 0xF0) != (rd16(ram, obj + 0x6E4) & 0xF0))
            log_held = true;
        else if (held != rd16(ram, obj + 0x6E6))
            log_full = true;
    } else if (rd32(ram, obj + 0x6CA) != rd32(ram, obj + 0x6E4) ||
               s32(rd32(ram, obj + 0x6CA)) < 0 || // one side is sign-extended, the other isn't: never equal
               fresh != rd16(ram, obj + 0x6E8))
        log_full = true;
    if (log_held || log_full) {
        wr16(ram, obj + 0xCEA + 2 * i25, log_held ? u16(btn & 0xF0) : btn);
        wr16(ram, obj + 0xD1C + 2 * i25, held);
        wr16(ram, obj + 0xD4E + 2 * i25, log_held ? 0 : fresh);
        const u32 old = rd32(ram, obj + 0x6E0);
        wr32(ram, obj + 0x6E0, old > 0x17 ? 0 : old + 1);
        if (log_held) {
            wr16(ram, obj + 0x6E8, 0);
            wr16(ram, obj + 0x6E4, u16(btn & 0xF0));
        } else {
            wr16(ram, obj + 0x6E8, fresh);
            wr16(ram, obj + 0x6E4, btn);
        }
        wr16(ram, obj + 0x6E6, held);
    }
    const s32 a1 = s32(rd32(ram, obj + 0x6DC));
    const s32 v0 = a1 >= 0 ? a1 : a1 + 0xFF; // the slt(-1, a1) / movn
    const u32 idx = u32(a1 - ((v0 >> 8) << 8)) << 1;
    wr16(ram, obj + 0x6EA + idx, btn);
    wr16(ram, obj + 0x8EA + idx, held);
    wr16(ram, obj + 0xAEA + idx, fresh);
    const u32 raw = rd32(ram, obj + 0x6DC);
    const u32 nxt = raw > 0xFE ? 0 : raw + 1;
    wr32(ram, obj + 0x6DC, nxt); // the jr delay slot
    return nxt;
}

u32 input_sync_round_reset(std::span<u8> ram, u32 f, u32 act) {
    const u32 p = rd16(ram, f + 0x3E);
    if (p >= 2)
        return 0;
    const u32 pad = rd32(ram, 0x3577C0);
    const u32 mapped = kMapped + 4 * p;
    if (flow_replay_mode(ram) != 0) {
        switch (u32(act - 2)) { // the table at 0x309EF0: the AI word into kMapped[p]
            case 0:
            case 1: {
                const u32 v = rd32(ram, pad + 8 * p + 0x20);
                wr32(ram, mapped, v);
                return v;
            }
            case 2:
            case 3:
                wr32(ram, mapped, rd32(ram, pad + 4 * p + 0x30));
                return mapped;
            case 4:
            case 5:
            case 6:
            case 7: {
                const u32 v = rd32(ram, pad + 8 * p + 0x24);
                wr32(ram, mapped, v);
                return v;
            }
            default:
                return 0x310000; // the beqz delay slot's lui $v0, 0x31
        }
    }
    const u32 v = rd32(ram, mapped);
    switch (u32(act - 2)) { // the table at 0x309F10: kMapped[p] back into the pad block
        case 0:
        case 1:
            wr32(ram, pad + 8 * p + 0x20, v);
            return mapped;
        case 2:
        case 3:
            wr32(ram, pad + 4 * p + 0x30, v);
            return mapped;
        case 4:
        case 5:
        case 6:
        case 7: {
            const u32 slot = pad + 8 * p + (rd32(ram, 0x356078) % 10) * 0x70;
            wr32(ram, slot + 0x24, v);
            return slot;
        }
        default:
            return 0x310000; // the beqz delay slot's lui $v0, 0x31
    }
}

void input_command_match(std::span<u8> ram, u32 obj, u32 side, u32 mapped, u32 edge) {
    u32 held = 5, fresh = 5;
    if (side < 2) {
        const u32 cur = mapped & 0xF000;
        u32 now;
        if (edge & 0xF000)
            now = (edge | mapped) & 0xF000;
        else
            now = (rd16(ram, obj + 0x6D4) & 0xF000) != cur ? cur : 0;
        const u32 table = 0x30A090 + 0x12 * side;
        for (u32 k = 1; k <= 9; k++) {
            const u32 e = rd16(ram, table + 2 * (k - 1));
            if (e == now)
                fresh = k;
            if (e == cur)
                held = k;
        }
    }
    if (fresh == 5 && ((rd16(ram, obj + 0x6CC) & 0x20) || held != 5))
        fresh = 0;
    if (rd8(ram, obj + 0x179) == 0 || (rd32(ram, obj + 0x268) & 0xFFFFFF) == 0) {
        if ((mapped & 0x90) == 0x90 && (edge & 0x90)) {
            wr8(ram, obj + 0x26A, 1);
        } else if (edge & 0x80) {
            wr8(ram, obj + 0x268, 1);
        } else if (edge & 0x10) {
            wr8(ram, obj + 0x269, 1);
        } else {
            wr8(ram, obj + 0x26A, 0);
            wr8(ram, obj + 0x268, 0);
            wr8(ram, obj + 0x269, 0);
        }
    }
    u32 buttons = (mapped & 0x80) ? 0x10 : 0x100;
    buttons |= (mapped & 0x10) ? 0x20 : 0x200;
    buttons |= (mapped & 0x40) ? 0x40 : 0x400;
    buttons |= (mapped & 0x20) ? 0x80 : 0x800;
    if (edge & 0x80) buttons |= 1;
    if (edge & 0x10) buttons |= 2;
    if (edge & 0x40) buttons |= 4;
    if (edge & 0x20) buttons |= 8;
    u32 h = 1u << (held & 0xF), f = 1u << (fresh & 0xF);
    if (mapped & 4) { h |= 0x2000; f |= 0x2000; }
    if (mapped & 8) { h |= 0x4000; f |= 0x4000; }
    if (edge & 4) { h |= 0x800; f |= 0x800; }
    if (edge & 8) { h |= 0x1000; f |= 0x1000; }
    wr16(ram, obj + 0x6CA, u16(buttons));
    wr16(ram, obj + 0x6CC, u16(h));
    wr16(ram, obj + 0x6CE, u16(f));
    wr32(ram, obj + 0x6D4, mapped);
}

void input_live_tick(std::span<u8> ram, u32 f, u32 sp, InputCall call) {
    auto c = [&](u32 addr, std::initializer_list<u32> a = {}) {
        return call(ram, addr, a.begin(), u32(a.size()));
    };
    const u32 M = sp + 4, E = sp + 8;
    // The computer's routine leaves both unwritten when it has nothing to say; the original then reads what the
    // stack holds, zero in every state tested.
    wr32(ram, M, 0);
    wr32(ram, E, 0);
    auto G = [&] { return rd32(ram, 0x2A8BF8); }; // re-read at each test, as the original does
    auto other = [&] { return rd32(ram, 0x2A9420 + 4 * ((u32(s32(s16(rd16(ram, f + 0x3C)))) + 1) & 1)); };
    auto face = [&] { c(0x2164F0, {f, other()}); };
    auto pad = [&] {
        const u32 m = rd32(ram, 0x356040 + 4 * rd16(ram, f + 0x3E));
        wr32(ram, M, m);
        wr32(ram, E, (m ^ rd32(ram, f + 0x6D4)) & m);
    };
    auto zero = [&] {
        wr32(ram, E, 0);
        wr32(ram, M, 0);
    };
    auto from_record = [&](u32 rec) {
        const u32 m = rd16(ram, rec);
        wr32(ram, M, m);
        wr32(ram, E, (m ^ rd32(ram, f + 0x6D4)) & m);
    };
    auto ai = [&] { c(0x1C3A08, {f, M, E}); };
    auto script = [&](u32 k) { c(0x19E7C8, {f, k, M, E}); };
    u32 side = 0;
    switch (rd8(ram, f + 0x19D)) {
    case 0: { // the pad
        const u32 R = rd32(ram, 0x3577C8);
        if (R == 2 && !(G() == 7 && c(0x1AA100) != 0)) {
            const u32 rec = c(0x19C028, {f});
            face();
            if (c(0x1AA0E0) != 0 && c(0x1AA308) == 0) {
                wr8(ram, f + 0x19E, 0);
            } else {
                if (rd8(ram, rec + 3) & 0x80)
                    wr32(ram, f + 0x6D4, 0x7FFFFFFF);
                side = rd8(ram, rec + 3) & 0x7F;
                wr8(ram, f + 0x19E, u8(side));
            }
            from_record(rec);
            break;
        }
        if (G() == 9) {
            if (c(0x1BB590) == 0x15) {
                face();
                ai();
                break;
            }
            if (c(0x197A28) == 0x13 || c(0x197A28) == 0xE || c(0x197A28) == 0xF) {
                zero();
                if ((rd32(ram, f + 0xC8) & 4) && rd16(ram, f + 0x15C) == rd16(ram, rd32(ram, f + 0xC0) + 0x10))
                    wr32(ram, M, 0x1000);
                break;
            }
        }
        if (c(0x1A90A0) != 0)
            wr32(ram, f + 0x6D4, 0x7FFFFFFF);
        face();
        pad();
        side = rd8(ram, f + 0x19E);
        bool keep = true, hold = false;
        if (c(0x25C028) != 0) {
            if (c(0x25C570) != 0) {
                keep = false;
                hold = c(0x1B2B30) == 0;
                c(0x1B2B38, {1});
            } else {
                c(0x1B2B38, {0});
            }
        }
        if (G() == 7 && c(0x1AC398) != 0 && c(0x1AC3A8, {rd32(ram, M)}) == 0) {
            zero();
        } else if (!keep) {
            if ((rd32(ram, f + 0xC8) & 4) && rd16(ram, f + 0x15C) == rd16(ram, rd32(ram, f + 0xC0) + 0x10))
                wr32(ram, M, 0x1000);
            else if (!hold || c(0x1A0308, {f, 0x8001}) == rd32(ram, f + 0xC0))
                zero();
            else
                wr32(ram, M, 0x8000);
        }
        if (rd32(ram, 0x3577C8) == 1) {
            const u32 bit = c(0x1A90A0) != 0 ? 0x80u : 0u;
            c(0x19BF80, {f, rd8(ram, f + 0x19E) | bit, rd32(ram, M)});
        }
        break;
    }
    case 1: { // scripted
        bool pick = false;
        if (c(0x1AA0E0) != 0 && c(0x1AA100) == 0)
            pick = true;
        else if (c(0x1AD4B0) != 0)
            pick = true;
        if (pick) {
            wr32(ram, E, 0);
            wr32(ram, M, 0);
            static const u8 kScript[12] = {4, 1, 5, 1, 1, 1, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x16};
            const u32 k = c(0x1AA150) - 1;
            script(k < 12 ? kScript[k] : 1);
            break;
        }
        if (G() == 8) {
            zero();
            script(4);
            break;
        }
        if (G() == 7 && c(0x1AA100) == 0) {
            zero();
            static const u8 kDemo[15] = {4, 5, 2, 3, 6, 4, 0x13, 0x12, 0x14, 0x15, 0, 0, 0xC, 8, 9};
            const u32 k = c(0x1AC2E8);
            if (k == 10) {
                face();
                pad();
                side = rd8(ram, f + 0x19E);
            } else if (k == 11) {
                ai();
            } else {
                script(k < 15 ? kDemo[k] : 1);
            }
            break;
        }
        if (rd32(ram, 0x3577C8) == 2) {
            const u32 rec = c(0x19C028, {f});
            c(0x1C3A08, {f, sp, sp + 2});
            if (c(0x1AA0E0) != 0 && G() == 7)
                wr8(ram, f + 0x19E, 0);
            else
                wr8(ram, f + 0x19E, rd8(ram, rec + 3));
            from_record(rec);
            break;
        }
        face();
        bool use_ai = true;
        if (c(0x25C028) != 0 && (c(0x25C560) != 0 || rd8(ram, f + 0x19B) == 0))
            use_ai = false;
        if (use_ai)
            ai();
        else
            zero();
        if (rd32(ram, 0x3577C8) == 1)
            c(0x19BF80, {f, rd8(ram, f + 0x19E), rd32(ram, M)});
        break;
    }
    case 2: // the CPU
        c(0x253FF0, {c(0x253FD0, {rd16(ram, f + 0x3E)}), M, E});
        break;
    case 3:
        zero();
        break;
    case 4: {
        zero();
        if (c(0x25C028) == 0 || c(0x25C560) != 0)
            break;
        bool random = true;
        if (!(c(0x1B3F80, {f}) == 0 && rd16(ram, f + 0x2E4) >= 0x5A) && rd8(ram, f + 0x19B) != 0)
            random = false;
        if (!random) {
            ai();
        } else if (s32(rd32(ram, f + 0x6BC)) > 0) {
            const s32 r = s32(c(0x2A2538));
            if (r % 6 == 0)
                ai();
        }
        break;
    }
    default: // the sltiu guard: straight to the tail, the locals as the stack holds them
        break;
    }
    if (rd32(ram, f + 0x6BC) == 0)
        zero();
    input_command_match(ram, f, side, rd32(ram, M), rd32(ram, E));
    c(0x19D8D8, {f});
}

void input_fighter_tick(std::span<u8> ram, u32 f, InputCall call) {
    const u32 st = rd32(ram, f + 0x6D0);
    if (st == 0)
        call(ram, 0x19E700, &f, 1);
    else if (st < 3)
        call(ram, 0x19F200, &f, 1);
}

namespace {

// Those behind the fight think beside the two who fight: what they read of these (where they stand and lean, whether they lie or are hit) does not change
// while these think, and nobody asks where they stand themselves. One who looks for walls does it by the scene's queries, which the two may be at:
// from there on they are left to the game.
T4R_THREAD_LOCAL u32 s_own = 0; // the frame of 0x19F200 there
struct Crowd {
    static constexpr u32 kLower = 0x4000, kFrame = 0x80, kDepth = 0x600; // the helper's stack is so far below; of 0x19F200; with all below it
    static constexpr u32 kUnwritten = 0x7FC0DEAD;                        // as in second_motion.cpp
    std::span<u8> ram;
    u32 first = 0, sp = 0; // sp: the caller's frame
    s32 n = 0, done = 0;
    u8 kept[kDepth];
    u32 low() const { return sp - kLower - kDepth; }

    static u32 call(std::span<u8> ram, u32 addr, const u32* a, u32) {
        switch (addr) {
        case 0x253FD0: return scene_transform_addr(ram, a[0]);
        case 0x253FF0: return cpu_ai_tick(ram, a[0], a[1], a[2], s_own - 0x500);
        case 0x19D8D8: return input_history_record(ram, a[0]);
        default: throw FormatError("the crowd: a call it does not know");
        }
    }
    void work() {
        s_own = sp - kLower - kFrame;
        crowd_stands(ram, true);
        for (done = 0; done < n; done++) {
            const u32 f = first + 0xF20 * u32(done);
            if (cpu_ai_asks_walls(ram, scene_transform_addr(ram, rd16(ram, f + 0x3E))))
                break;
            input_live_tick(ram, f, s_own, call);
        }
        crowd_stands(ram, false);
    }
};
T4R_THREAD_LOCAL Crowd s_crowd;

bool crowd_start(std::span<u8> ram, u32 first, s32 n, bool known) {
    if (!known || n < 4 || !side().any() || !dispatch_unwatched())
        return false;
    for (const u32 at : {0x2A9420u, 0x2A9424u})
        if (rd8(ram, rd32(ram, at) + 0x19D) == 2) // one of the two thinks as they do: what cpu_ai.cpp keeps of them is there once
            return false;
    for (s32 i = 0; i < n; i++) {
        const u32 f = first + 0xF20 * u32(i), st = rd32(ram, f + 0x6D0);
        if (st < 1 || st > 2 || rd8(ram, f + 0x19D) != 2)
            return false;
    }
    Crowd& it = s_crowd;
    it.ram = ram, it.first = first, it.n = n, it.sp = dispatch_sp();
    std::memcpy(it.kept, ram.data() + it.low(), it.kDepth);
    for (u32 k = 0; k < it.kDepth; k += 4)
        wr32(ram, it.low() + k, it.kUnwritten);
    side().start(Side::kCrowd, 1, [&it](u32) {
        const ee::Chopping chopping;
        it.work();
    });
    return true;
}
// How many of them are done.
s32 crowd_over(std::span<u8> ram) {
    side().over(Side::kCrowd);
    Crowd& it = s_crowd;
    for (u32 k = 0; k < it.kDepth; k += 4)
        if (const u32 v = rd32(ram, it.low() + k); v != it.kUnwritten)
            wr32(ram, it.low() + it.kLower + k, v);
    std::memcpy(ram.data() + it.low(), it.kept, it.kDepth);
    return it.done;
}

} // namespace

void input_fighters_tick(std::span<u8> ram, InputCall call) {
    const s32 n = s32(call(ram, 0x1B9DF8, nullptr, 0));
    const u32 zero = 0;
    u32 x = call(ram, 0x1B9E08, &zero, 1);
    const u32 st = rd32(ram, 0x2DFBBC);
    const bool known = call == static_cast<InputCall>(hook_call), fights = st != 0x2DFC44 && st != 0x2DFC84;
    const bool beside = fights && crowd_start(ram, x, n, known);
    if (fights) {
        input_fighter_tick(ram, rd32(ram, 0x2A9420), call);
        input_fighter_tick(ram, rd32(ram, 0x2A9424), call);
    }
    const s32 done = beside ? crowd_over(ram) : 0;
    if (done == n)
        return;
    crowd_stands(ram, known && dispatch_unwatched());
    for (s32 i = done; i < n; i++)
        input_fighter_tick(ram, x + 0xF20 * u32(i), call);
    crowd_stands(ram, false);
}

} // namespace t4r::fight
