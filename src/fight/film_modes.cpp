// The film's modes (J8.5), ported from docs/specs/replay_motion.md section 5.

#include "fight/film_modes.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kOne = 0x3F800000;
constexpr u32 kNone = 0x3575A8, kWriter = 0x3575B0, kReader = 0x3575B8;     // the film's {object, routine} of a record

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
void pair(std::span<u8> ram, u32 to, u32 from) {
    wr32(ram, to, rd32(ram, from));
    wr32(ram, to + 4, rd32(ram, from + 4));
}
void use(std::span<u8> ram, u32 tape, u32 writer, u32 reader) {
    pair(ram, tape + 0x18, writer);
    pair(ram, tape + 0x20, reader);
}
// The mode's own routine at `entry` of its table.
void own(const Out& out, u32 mode, u32 entry) {
    const u32 table = rd32(out.ram, mode + 0x28);
    out(rd32(out.ram, table + entry + 4), {mode + u32(half(out.ram, table + entry))});
}
void at_start(std::span<u8> ram, u32 mode) { // the moment: the first frame
    wr32(ram, mode + 0x18, 0);
    wr32(ram, mode + 0xC, 1);
    wr32(ram, mode + 0x10, 1);
    wr32(ram, mode + 0x14, kOne);
}
void slot_of(const Out& out, u32 tape, u32 from) { // the tape's present slot from its first (+0x10) or last (+0x14)
    wr32(out.ram, tape + 0xC, rd32(out.ram, tape + from));
    out(0x268CB0, {tape, tape + 0xC});
}

} // namespace

u32 film_record_start(std::span<u8> ram, StepCall call, u32 mode, u32 film) {
    const Out out{ram, call};
    at_start(ram, mode);
    wr32(ram, mode + 0x1C, kOne);
    wr32(ram, mode + 0x20, 1);
    wr32(ram, mode + 0x24, 0);
    const u32 tape = rd32(ram, film);
    wr32(ram, mode, tape);
    use(ram, tape, kWriter, kNone);
    for (s32 k = 0; k < word(ram, tape); k++) {
        const u32 slot = rd32(ram, tape + 8) + 0x50 * u32(k);
        out(0x268CD8, {slot});
        wr32(ram, slot, 0);
    }
    wr32(ram, tape + 4, 0);
    wr32(ram, tape + 0x14, ~0u);
    wr32(ram, tape + 0x10, ~0u);
    out(0x268BE8, {film});
    return 1;
}

u32 film_play_start(std::span<u8> ram, StepCall call, u32 mode, u32 film) {
    const Out out{ram, call};
    wr32(ram, mode + 0x2C, 0x7E70);
    wr32(ram, mode + 0x30, 3);
    wr32(ram, mode + 0x1C, kOne);
    wr32(ram, mode + 0x20, 1);
    wr32(ram, mode + 0x38, 0);
    wr32(ram, mode + 0x34, 0);
    at_start(ram, mode);
    wr32(ram, mode + 0x24, 0);
    const u32 tape = rd32(ram, film);
    wr32(ram, mode, tape);
    if (rd32(ram, tape + 4) == 0) {
        out(0x2686A0, {film});
        return 0;
    }
    use(ram, tape, kNone, kReader);
    slot_of(out, tape, 0x10);
    wr32(ram, mode + 0x3C, rd32(ram, tape + 4));
    out(0x268BB0, {film});
    return 1;
}

u32 film_restore_start(std::span<u8> ram, StepCall call, u32 mode, u32 film) {
    const Out out{ram, call};
    const u32 tape = rd32(ram, film);
    wr32(ram, mode, tape);
    use(ram, tape, kNone, kReader);
    slot_of(out, tape, 0x14);
    out(0x268BB0, {film});
    return 1;
}

u32 film_pause_start(std::span<u8> ram, StepCall call, u32 mode, u32 film) {
    const u32 tape = rd32(ram, film);
    wr32(ram, mode, tape);
    use(ram, tape, kNone, kReader);
    Out{ram, call}(0x268BB0, {film});
    return 1;
}

void film_resume(std::span<u8> ram, StepCall call, u32 mode, u32 film, bool record) {
    use(ram, rd32(ram, mode), record ? kWriter : kNone, record ? kNone : kReader);
    Out{ram, call}(record ? 0x268BE8 : 0x268BB0, {film});
}

void film_again(std::span<u8> ram, StepCall call, u32 mode, u32 film) { // 8, with the film passed on
    const u32 table = rd32(ram, mode + 0x28);
    Out{ram, call}(rd32(ram, table + 0xC), {mode + u32(half(ram, table + 8)), film});
}

void film_record_slot(std::span<u8> ram, StepCall call, u32 mode) {
    const u32 slot = Out{ram, call}(0x267730, {rd32(ram, mode)});
    wr32(ram, mode + 4, slot);
    for (u32 k = 0; k < 16; k++)
        wr32(ram, slot + 4 + 4 * k, 0);
    wr32(ram, slot + 0x48, rd32(ram, slot + 0x44));
    wr32(ram, slot, 2);
}

void film_record_step(std::span<u8> ram, StepCall call, u32 mode) {
    const u32 slot = rd32(ram, mode + 4);
    wr32(ram, slot, rd32(ram, slot) == 2 ? 3 : 1);
    own(Out{ram, call}, mode, 0x40);
}

void film_record_drop(std::span<u8> ram, StepCall call, u32 mode) {
    const u32 slot = rd32(ram, mode + 4);
    if (rd32(ram, slot) != 2)
        return;
    Out{ram, call}(0x268CD8, {slot});
    wr32(ram, slot, 1);
}

void film_record_next(std::span<u8> ram, StepCall call, u32 mode) {
    const u32 tape = rd32(ram, mode);
    s32 n = word(ram, mode + 0xC) + 1;
    if (word(ram, tape) < n)
        n = word(ram, tape);
    wr32(ram, mode + 0xC, u32(n));
    wr32(ram, mode + 0x18, 0);
    put(ram, mode + 0x14, ee::int_to_f(n));
    Out{ram, call}(0x267800, {tape, 1});
    wr32(ram, mode + 0x20, 1);
}

void film_play_step(std::span<u8> ram, StepCall call, u32 mode, u32 film) {
    const Out out{ram, call};
    own(out, mode, 0x40);
    const F left = ee::int_to_f(word(ram, rd32(ram, mode) + 4)) - F::raw(0x42F00000) - real(ram, rd32(ram, 0x2DFBBC) + 0x1C) * F::raw(0x41F00000);
    if (left < real(ram, mode + 0x14)) // the last two seconds, slowly
        wr32(ram, rd32(ram, film + 4) + 0x1C, rd32(ram, 0x355F24));
    if (rd32(ram, mode + 0x24) == 0)
        return;
    if (rd32(ram, out(0x267458)) == 0 || rd32(ram, out(0x267478, {film})) == 0)
        out(0x2684F0, {film, 4});
    else
        wr32(ram, rd32(ram, film + 4) + 0x1C, kOne);
}

void film_play_next(std::span<u8> ram, StepCall call, u32 mode) {
    const Out out{ram, call};
    const F at = real(ram, mode + 0x14) + real(ram, mode + 0x1C);
    wr32(ram, mode + 0x10, rd32(ram, mode + 0xC));
    put(ram, mode + 0x14, at);
    const s32 frame = s32(out(0x29F110, {}, {at.bits}));
    const u32 tape = rd32(ram, mode);
    wr32(ram, mode + 0xC, u32(frame));
    put(ram, mode + 0x18, at - ee::int_to_f(frame));
    if (frame >= word(ram, tape + 4)) { // past the end: from the start again
        slot_of(out, tape, 0x10);
        at_start(ram, mode);
        wr32(ram, mode + 0x24, 1);
    } else if (frame > 0) {
        wr32(ram, mode + 0x24, 0);
    } else if (rd32(ram, out(0x267478)) != 0) { // before the start: the end
        slot_of(out, tape, 0x14);
        const u32 last = rd32(ram, tape + 4);
        wr32(ram, mode + 0x24, 1);
        wr32(ram, mode + 0xC, last);
        wr32(ram, mode + 0x10, last);
        wr32(ram, mode + 0x18, 0);
        put(ram, mode + 0x14, ee::int_to_f(s32(last)));
    } else {
        slot_of(out, tape, 0x10);
        at_start(ram, mode);
        wr32(ram, mode + 0x24, 0);
    }
    const u32 by = rd32(ram, mode + 0xC) - rd32(ram, mode + 0x10);
    if (by != 0)
        out(0x267800, {rd32(ram, mode), by});
    wr32(ram, mode + 0x20, by != 0);
}

void film_restore_step(std::span<u8> ram, StepCall call, u32 film) {
    const Out out{ram, call};
    const bool off = rd32(ram, out(0x267458)) == 0 || rd32(ram, out(0x267478, {film})) == 0;
    out(0x2684F0, {film, off ? 4u : 2u});
}

u32 film_allows(ByteSpan ram, u32 which, u32 mode, u32 to) {
    switch (which) {
    case 0x267A50: // stop
        return to == 1 || to == 2 ? 7 : 0;
    case 0x267CF0: // record
        return to == 2 ? (word(ram, mode + 0xC) < 1 ? 0 : 7) : to == 1 || to == 4 ? 7 : to == 3 ? 5 : 0;
    case 0x268030: // play
        return to == 1 || to == 2 || to == 4 || to == 5 ? 7 : to == 3 ? 5 : 0;
    case 0x2683D8: // restore
        return to == 2 || to == 4 ? 7 : 0;
    default: // pause
        return to == 4 ? 7 : to == 1 || to == 2 || to == 6 ? 3 : 0;
    }
}

u32 film_move(std::span<u8> ram, StepCall call, u32 film, s32 by) {
    wr32(ram, film + 0xC, rd32(ram, film + 0xC) + u32(by));
    Out{ram, call}(0x268CB0, {film, film + 0xC});
    return rd32(ram, film + 8) + rd32(ram, film + 0xC) * 0x50;
}

u32 film_cut(std::span<u8> ram, StepCall call, u32 film, s32 frames) {
    const Out out{ram, call};
    wr32(ram, film + 4, u32(word(ram, film) <= frames ? frames : frames - 1));
    wr32(ram, film + 0x14, rd32(ram, film + 0xC) - 1);
    out(0x268CB0, {film, film + 0x14});
    for (s32 k = word(ram, film + 0xC); k <= word(ram, film) + word(ram, film + 0xC); k++) {
        if (rd32(ram, out(0x267730, {film})) == 3) { // the oldest whole one is the first
            slot_of(out, film, 0xC);
            wr32(ram, film + 0x10, rd32(ram, film + 0xC));
            return 1;
        }
        out(0x267800, {film, 1});
    }
    return 0;
}

void film_marks(std::span<u8> ram, u32 film, u32 write, u32 read) {
    pair(ram, film + 0x174, write);
    pair(ram, film + 0x17C, read);
}

} // namespace t4r::fight
