#include "fight/input.h"
#include "fight/frame.h"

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

} // namespace t4r::fight
