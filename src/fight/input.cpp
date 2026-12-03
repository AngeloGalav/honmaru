#include "fight/input.h"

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

void global_357D58_set(std::span<u8> ram, u32 v) { wr32(ram, 0x357D58, v); }

u32 pad_present_scan(std::span<u8> ram, s32 stop) {
    for (s32 i = 1; i >= 0; --i) {
        if (i == stop)
            continue;
        if (rd32(ram, 0x357D84 + 4 * u32(i)) != 0)
            return 1;
    }
    return 0;
}

} // namespace t4r::fight
