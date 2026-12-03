#include "fight/demo.h"

namespace t4r::fight {

namespace {

constexpr u32 kMode = 0x2A8BF8;   // game mode; 9 = demo playback
constexpr u32 kSub = 0x357D38;    // playback sub-state; 4 = playing back
constexpr u32 kMask = 0x3579E0;   // per-slot enable bits
constexpr u32 kRecOff = 0x2DDF20; // recorder switch (non-zero = recording off)
constexpr u32 kRecBase = 0x357468; // pointer to the recorder struct
constexpr u32 kTotal = 0x357804;  // recorder: total events
constexpr u32 kValue = 0x357808;  // recorder: last value
constexpr u32 kCycle = 0x35780C;  // recorder: % 50 cycle counter

// The original's 0x263D20.
bool rec_blocked(ByteSpan ram) { return rd32(ram, kRecOff) != 0; }

} // namespace

bool demo_active(ByteSpan ram) { return rd32(ram, kMode) == 9 && rd32(ram, kSub) == 4; }

bool demo_bit(ByteSpan ram, u32 mask, s32 idx) {
    return (rd32(ram, kMask) & (mask << (u32(idx) & 31))) != 0;
}

void demo_record(std::span<u8> ram, s64 count, u16 value) {
    if (rec_blocked(ram))
        return;
    u32 base = rd32(ram, kRecBase); // the original reloads this pointer at every check
    if (s16(rd16(ram, base + 0x1DE2)) < count) {
        do {
            wr16(ram, base + 0x1DE2, u16(rd16(ram, base + 0x1DE2) + 1));
            const u32 add = count < 10 ? u32(count * 100) : 1000u; // mult1 low 32 bits
            wr32(ram, base + 0x1780, rd32(ram, base + 0x1780) + add);
            base = rd32(ram, kRecBase);
        } while (s16(rd16(ram, base + 0x1DE2)) < count);
    }
    wr16(ram, base + 0x1DE0, value);
    wr16(ram, base + 0x1DE6, 0x80);
}

void demo_hit_event(std::span<u8> ram) {
    const s32 rem = (s32(rd32(ram, kCycle)) + 1) % 50; // MIPS div: sign follows the dividend
    const s32 total = s32(rd32(ram, kTotal)) + 1;
    wr32(ram, kValue, 0x80);
    wr32(ram, kTotal, u32(total));
    demo_record(ram, total, 0x80);
    wr32(ram, kCycle, u32(rem)); // the original stores this in the call's delay slot
}

bool demo_fighter(ByteSpan ram, u32 ptr) { return rd32(ram, kRecBase) + 0x7E0 == ptr; }

void demo_throw_link(std::span<u8> ram, u32 fighter, u32 other) {
    if (rd32(ram, fighter + 0x4C) != 0 || rd8(ram, fighter + 0x19D) != 0)
        return;
    wr32(ram, 0x3577FC, 0);
    wr32(ram, 0x357800, 0);
    if (demo_fighter(ram, rd32(ram, fighter + 0x68)))
        wr32(ram, fighter + 0x68, other);
}

} // namespace t4r::fight
