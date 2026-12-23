// Training against the clock (J8.8), ported from docs/specs/practice.md §6.

#include "fight/training.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kCourse = 0x2B61E0, kStepNow = kCourse + 4, kTime = kCourse + 8, kClock = kCourse + 0xC, kPending = kCourse + 0x14, kCode = kCourse + 0x18;
constexpr u32 kReady = 150; // frames before the clock starts
constexpr u32 kRecords = 0x36E998; // four of 12 bytes a character: three letters, the frames at +8
constexpr u32 kTable = 0x1CE6320, kYours = 0x1CE6480, kYourDigits = 0x1CE64D0, kLetters = 0x1CE64F8, kEntry = 0x1CE65E0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 word(u32 at) const { return rd32(ram, at); }
    s32 half(u32 at) const { return s16(rd16(ram, at)); }
    void set(u32 at, u32 v) const { wr32(ram, at, v); }
    // The three letters of a name.
    void name(u32 objects, u32 letters, u32 pictures) const {
        u32 i = 0;
        for (; i < 3 && ram[letters + i] != 0; i++) {
            const u32 o = word(objects + 4 * i);
            const s32 letter = s32((*this)(0x1FBB58, {u32(s32(s8(ram[letters + i])))}));
            wr16(ram, o + 0x52, letter >= 0);
            if (letter >= 0)
                (*this)(0x236848, {o, word(pictures + 4 * u32(letter))});
        }
        for (; i < 3; i++)
            wr16(ram, word(objects + 4 * i) + 0x52, 0);
    }
    // Two digits, the units first.
    void digits(u32 list, u32 id, u32 v, u32 pictures) const {
        u32 at = (*this)(0x235930, {list, id});
        for (u32 k = 0; k < 2; k++, at += 4, v /= 10) {
            wr16(ram, word(at) + 0x52, 1);
            (*this)(0x236848, {word(at), word(pictures + 4 * (v % 10))});
        }
    }
};

} // namespace

u32 training_frame(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 time = sp + 0x10, code = sp + 0x20, moves = sp + 0x30; // the two words at sp: a print's last ones
    const u32 one = out.word(0x2A9420), self = ram[one + 0x19D] != 0 ? out.word(0x2A9424) : one;
    const u32 other = out.word(0x2A9420 + 4 * ((rd16(ram, self + 0x3E) + 1) % 2));
    const u32 file = out.word(self + 0x54), chain = out.word(file + 0x13C), all = out.word(file + 0x154);
    const auto runs = [&] { return out(0x197A48) != 0; };
    const auto starts = [&] { return u32(out.half(out.word(file + 0x16C) + 4 * out.word(kCourse))); };
    const auto step = [&](u32 k) { return rd16(ram, chain + 2 * k); };
    if (out.word(kPending) != 0) {
        out(0x198DD0, {0x17});
        out.set(kStepNow, starts());
    }
    if (runs() && s32(out.word(kClock)) < 0x57F39)
        out.set(kClock, out.word(kClock) + 1);
    if (out.word(file + 0x170) == 0)
        return 1;
    if (const s32 did = out.half(self + 0x2D4); did != -1 && s32(out.word(kClock)) >= s32(kReady) && s32(step(out.word(kStepNow))) == did) {
        out.set(kStepNow, out.word(kStepNow) + 1);
        out(0x2248A0, {0x10A9, 0, 0x100});
        if (step(out.word(kStepNow)) == 0) { // the last one: the time, its code and the table
            out.set(kTime, out.word(kClock) - kReady);
            out.set(time, out.word(kTime));
            out(0x1E9C30, {time});
            if (out.word(time + 4) > 99)
                out.set(time + 4, 99), out.set(time + 8, 59), out.set(time + 12, 99);
            const u32 figure = out.word(time + 4) * 10000 + out.word(time + 8) * 100 + out.word(time + 12);
            out(0x20C198, {code, out(0x1D3E40, {self}), figure});
            out(0x20BCD0, {code, kCode});
            out(0x24E618, {self, time, kCode});
            out(0x215410, {1});
        }
        wr16(ram, self + 0x2D4, 0xFFFF);
    }
    const bool done = step(out.word(kStepNow)) == 0;
    if (!done && runs()) {
        const auto print = [&](u32 text) { out(0x22BAF8, {text, 2, 0x10, 0x178, 0x1A}); };
        if (s32(out.word(kClock)) <= s32(kReady)) {
            print(0x30CA50);
        } else {
            out.set(time, out.word(kClock) - kReady);
            out(0x1E9C30, {time});
            if (out.word(time + 4) < 100)
                out(0x22BAF8, {0x30CA80, 2, 0x10, 0x178, 0x1A, out.word(time + 4), out.word(time + 8), out.word(time + 12)});
            else
                print(0x30CA68);
        }
    }
    if (runs() && step(out.word(kStepNow)) != 0) { // its name and buttons, with the moves it is made of
        const u32 move = all + 0x38 * step(out.word(kStepNow));
        u32 n = 0;
        if (out.half(move + 0x2C) != -1 && out.half(move + 0x32) != 9)
            for (s32 k = out.half(move + 0x2C); step(u32(k)) != 0; k++)
                out.set(moves + 4 * n++, all + 0x38 * step(u32(k)));
        out.set(moves + 4 * n, move);
        out(0x24A750, {self, moves, n + 1, 0});
        u32 count = 0;
        while (step(starts() + count) != 0)
            count++;
        out.set(sp, 2), out.set(sp + 8, count);
        out(0x22BAF8, {0x30CA98, 0x10, 0x20, 0x18, 4, out.word(kStepNow) - starts() + 1, 0x78, 0x1A});
    }
    if (out.half(self + 0x94) > ram[out.word(self + 0xC0) + 0x31])
        wr16(ram, self + 0x2D4, 0xFFFF);
    for (u32 f : {self, other})
        out.set(f + 0x6BC, out.word(f + 0x6C0));
    return done;
}

u32 training_record_enter(std::span<u8> ram, StepCall call, u32 character, u32 frames) {
    const Out out{ram, call};
    const u32 who = out(0x1E2FA0, {character}), table = kRecords + 0x30 * who;
    for (u32 k = 0; k < 4; k++) {
        if (frames >= out.word(table + 12 * k + 8))
            continue;
        out.set(0x36EE18, 1);
        out.set(0x36EE1C, who);
        out.set(0x36EE20, k);
        for (u32 i = 3; i > k; i--)
            for (u32 b = 0; b < 12; b += 4)
                out.set(table + 12 * i + b, out.word(table + 12 * i - 12 + b));
        return k;
    }
    return ~0u;
}

void training_code(std::span<u8> ram, StepCall call, u32 to, u32 character, u32 time) {
    const Out out{ram, call};
    const u32 version = out(0x20BC40), who = out(0x20BB50, {character});
    const auto put = [&](u32 value, u32 at, u32 bits) { out(0x1FF2E0, {to, value, at, bits}); };
    put(3, 5, 2);
    put(3, 0x17, 2);
    put(who, 7, 5);
    put(version, 0xC, 1);
    const u32 any = out(0x20BC48, {5});
    put(any, 0, 5);
    put(any, 0x23, 5);
    put(time >> 15 & 31, 0xD, 5);
    put(time >> 10 & 31, 0x12, 5);
    put(time >> 5 & 31, 0x19, 5);
    put(time & 31, 0x1E, 5);
    put(time >> 15 & 31, 0x28, 5);
    put(time & 7, 0x2D, 3);
}

void training_results_open(std::span<u8> ram, StepCall call, u32 who, u32 time, u32 code, u32 sp) {
    const Out out{ram, call};
    const u32 parts = sp, first = sp + 0x10, last = sp + 0x20;
    const u32 character = u32(out.half(who + 0x42)), side = u32(out.half(who + 0x3C)), figure = u32(out.half(who + 0x48));
    out.set(0x3573FC, 0);
    out(0x24CDD8);
    out.set(kEntry + 0x20, ~0u);
    out.set(kEntry + 0x14, kLetters);
    out.set(kEntry + 0x1C, 0);
    out.set(kEntry, side);
    out.set(kEntry + 4, character);
    out.set(kEntry + 8, ~0u);
    out.set(kEntry + 0xC, 0);
    out.set(kEntry + 0x10, 0);
    u32 id = out(0x1E2FC0, {out(0x1E2FA0, {figure})});
    if (id == 0x15 && out(0x1E2DA0, {out(0x1E2F50, {0xF, 2})}) != 0)
        id = 0xD;
    const u32 face = out(0x27E000, {id}), name = out(0x27E048, {id});
    const s32 place = s32(out(0x1EA4C0, {figure, out.word(time)}));
    if (place < 0) {
        out(0x248AB8, {side, 0});
    } else {
        out(0x1EA788, {3, figure, out.word(time), u32(place)});
        out(0x248AB8, {side, code});
    }
    u32 record = out(0x1EA940, {character});
    for (u32 k = 0; k < 4; k++, record += 12) {
        const u32 base = 0x7E5 + 100 * k;
        out(0x236848, {out(0x2358F8, {kTable, base}), face});
        out(0x236848, {out(0x2358F8, {kTable, base + 1}), name});
        out.set(parts, out.word(record + 8));
        out(0x1E9C30, {parts});
        for (u32 i = 0; i < 3; i++)
            out.digits(kTable, base + 0x15 + 2 * i, out.word(parts + 12 - 4 * i), out.word(0x357AF8));
        const u32 letters = out(0x235930, {kTable, base + 0x1D});
        const bool new_one = s32(k) == place;
        if (new_one) { // its name is to be written
            out(0x1FBE70);
            out.set(kEntry + 8, 0xE10);
            out.set(kEntry + 0xC, record);
            for (u32 i = 0; i < 4; i++)
                ram[record + i] = 0;
            out.set(kEntry + 0x10, letters);
            out(0x236AE8, {out.word(letters + 8), first, last});
            wr16(ram, kEntry + 0x18, u16(ee::to_int(out.word(last)) + 0x142));
            wr16(ram, kEntry + 0x1A, u16(-0xE0 - ram[out(0x22C210, {6}) + 7] - ee::to_int(out.word(first + 4))));
        }
        out.name(letters, record, kLetters);
        if (new_one)
            out.set(kEntry + 0x1C, 1);
        for (u32 i = 0; i < 3; i++)
            out(0x236980, {out.word(letters + 4 * i), 0x1CE65D0});
    }
    for (u32 i = 0; i < 3; i++)
        out.digits(kYours, 0xA8F + 2 * i, out.word(time + 12 - 4 * i), kYourDigits);
}

s32 name_entry(std::span<u8> ram, StepCall call, u32 side, u32 character, u32 left, u32 name) {
    const Out out{ram, call};
    constexpr u32 kAt = 0x357940, kPicked = 0x357948, kDone = 0x35794C, kTouched = 0x357950, kAlphabet = 0x310430;
    constexpr s32 kBack = 0x34, kEnd = 0x35;
    if (out.word(kDone) != 0)
        return -1;
    const u32 pressed = out.word(0x356028 + 4 * (side & 1)), repeats = out.word(0x356030 + 4 * (side & 1));
    s32 letter = s8(ram[kPicked + out.word(kAt)]);
    if ((repeats & 0xA000) != 0) {
        out.set(kTouched, 1);
        if ((repeats & 0x2000) != 0)
            letter = s8(letter + 1);
        if ((repeats & 0x8000) != 0)
            letter = s8(letter - 1);
        letter = letter < 0 ? kEnd : letter > kEnd ? 0 : letter;
        ram[kPicked + out.word(kAt)] = u8(letter);
        out(0x2248A0, {8, 0, 0x100});
    }
    if ((pressed & 0xF0) != 0) {
        out.set(kTouched, 1);
        out(0x2248A0, {9, 0, 0x100});
        const u32 at = out.word(kAt);
        if (letter == kBack) {
            if (s32(at) > 0)
                ram[kPicked + at] = kEnd, out.set(kAt, at - 1);
        } else {
            if (u8(letter) >= kBack)
                letter = kEnd;
            out.set(kAt, at + 1);
            ram[kPicked + at] = u8(letter);
            if (s32(at + 1) < 3)
                ram[kPicked + at + 1] = u8(letter);
            else
                out.set(kDone, 1);
        }
    }
    const s32 time = s32(out.word(left));
    out.set(left, u32(time - 1));
    if (time < 1) {
        out(0x2248A0, {9, 0, 0x100});
        out.set(kDone, 1);
        out.set(kAt, 3);
    }
    for (u32 k = 0; k < 3; k++) { // the two arrows show only where the next letter goes
        const s32 of = s8(ram[kPicked + k]);
        u8 ch = of < 0 ? ' ' : ram[kAlphabet + u32(of)];
        if ((ch == '<' || ch == '>') && k != out.word(kAt))
            ch = ' ';
        ram[name + k] = ch;
    }
    if (out.word(kDone) == 0)
        return s32(out.word(kAt));
    if (out.word(kTouched) == 0 || out(0x1FBAD0, {name}) != 0) { // nothing written, or what can't be: the character's own
        out(0x22B258, {name, out(0x1FBBC0, {character}), 3});
        ram[name + 3] = 0;
    }
    return -1;
}

u32 training_results_frame(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (out(0x201A88, {0x6C}) == 0)
        return 1;
    bool done = false;
    const u32 letters = out.word(kEntry + 0x10), name = out.word(kEntry + 0xC);
    if (s32(out.word(0x3573FC)) >= 12) {
        if (out.word(kEntry + 0x1C) == 0) {
            done = true;
        } else {
            const u32 at = out(0x1FBE98, {out.word(kEntry), out.word(kEntry + 4), kEntry + 8, name});
            out.name(letters, name, out.word(kEntry + 0x14));
            done = s32(at) < 0;
            if (!done) { // the seconds left, and the mark under the letter
                out(0x22BAF8, {0x329E60, 6, 7, u32(out.half(kEntry + 0x18)), u32(out.half(kEntry + 0x1A)), u32(s32(out.word(kEntry + 8)) / 60)});
                out(0x236AE8, {out.word(letters + 4 * at), sp, sp + 0x10});
                const F light = F::raw(out(0x2481F8, {out.word(kEntry + 0x20) != at}));
                out(0x22BAF8, {0x329E70, u32(ee::to_int((light * F(255.0f)).bits)), 2, u32(ee::to_int(out.word(sp)) + 0x13C),
                               u32(-0xE0 - ee::to_int(out.word(sp + 0x14))), 0x15});
            }
            out.set(kEntry + 0x20, at);
        }
    }
    if (name != 0 && letters != 0)
        for (u32 k = 0; k < 3; k++) {
            const u8 ch = ram[name + k];
            out(0x236980, {out.word(letters + 4 * k), ch == '<' || ch == '>' ? 0x2D7810u : 0x1CE65D0u});
        }
    out.set(0x3573F8, 1);
    if (done)
        out(0x231AE8);
    return done;
}

void training_results_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kStep = 0x3573FC, kLast = 12;
    const u32 at = (F::raw(ee::from_int(s32(out.word(kStep)))) / F(12.0f)).bits;
    if (out.word(0x3573F8) == 0 || out(0x201A88, {0x6C}) == 0)
        return;
    out(0x24CB90, {}, {at});
    out(0x24CDE8, {out.word(0x357AF0), out.word(0x357AF4)}, {0x3F800000});
    out(0x1D5990, {sp, out(0x248160)});
    out.set(sp + 0x34, (F::raw(out.word(sp + 0x34)) - F(448.0f)).bits);
    out(0x235610, {sp, out(0x248170)});
    out(0x235968, {kTable}, {at});
    out(0x2359A0, {kTable});
    out(0x235968, {kYours}, {at});
    const bool sliding = s32(out.word(kStep)) < s32(kLast);
    const bool naming = out.word(kEntry + 0x1C) != 0 && s32(out.word(kEntry + 0x20)) >= 0;
    if (sliding || naming || out(0x248B48) == 0) // the time and the code take turns
        out(0x2359A0, {kYours});
    if (sliding)
        out.set(kStep, out.word(kStep) + 1);
    out.set(0x3573F8, 0);
}

void mark_frame(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    if (out(0x197A48) == 0)
        return;
    // Three phases: frames 0 and 1, 2 to 39, from 40 on. In each a value goes to its next goal by equal steps.
    const auto go = [&](u32 value, u32 step, s32 time, F first, F second, F third) {
        const F now = F::raw(out.word(o + value));
        if (time == 0)
            out.set(o + step, ((first - now) / F(2.0f)).bits);
        else if (time == 2)
            out.set(o + step, ((second - now) / F(38.0f)).bits);
        else if (time == 40)
            out.set(o + step, ((third - now) / F(20.0f)).bits);
        out.set(o + value, (now + F::raw(out.word(o + step))).bits);
    };
    const s32 life = s32(out.word(o + 0x5C));
    if (rd16(ram, o + 0x1C) == 0) {
        wr16(ram, o + 0x1C, 1);
    } else {
        const s32 time = s32(out.word(o + 0x58));
        const auto k = [&](u32 at) { return F::raw(out.word(at)); };
        const F none = F::raw(0);
        for (s32 kind = s32(out.word(o + 0x50)); kind > 0; kind--) {
            if (kind == 3) {
                go(0x78, 0x70, time, k(0x355AA8), k(0x355AB0), k(0x355ABC));
                go(0x74, 0x68, time, k(0x355AAC), k(0x355AB4), none);
                go(0x48, 0x6C, time, none, k(0x355AB8), k(0x355AC0));
            } else if (kind == 2) {
                go(0x8C, 0x84, time, k(0x355AC4), k(0x355ACC), k(0x355AD8));
                go(0x88, 0x7C, time, k(0x355AC8), k(0x355AD0), none);
                go(0x38, 0x80, time, none, k(0x355AD4), k(0x355ADC));
            } else if (kind == 1) {
                go(0x64, 0x60, time, F(1.0f), F(1.0f), F(0.5f));
            }
        }
        out.set(o + 0x58, u32(time + 1));
    }
    if (life >= 0 && life <= s32(out.word(o + 0x58)))
        out.set(o + 0x18, out.word(o + 0x18) | 0x10000);
    out(0x248480, {o});
}

} // namespace t4r::fight
