// What a round's end and start set aside and put back, and the soft reset (J8.5), ported from
// docs/specs/fight_reset.md.

#include "fight/fight_reset.h"
#include "fight/stage_walk.h"

#include <cstdio>
#include <initializer_list>
#include <string>

#include "base/ee_float.h"
#include "sdk/trig.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kRecord = 0x3577C0, kFighters = 0x3577BC, kStageFlags = 0x3577C4, kArea = 0x3577E0;
constexpr u32 kSayAt = 0x357A00, kSaid = 0x357A04;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
void copy(std::span<u8> ram, u32 to, u32 from, u32 n) {
    for (u32 k = 0; k < n; k += 4)
        wr32(ram, to + k, rd32(ram, from + k));
}
void say(std::span<u8> ram, u8 v) {
    const u32 at = rd32(ram, kSayAt);
    ram[at] = v;
    wr32(ram, kSayAt, at + 1);
    wr32(ram, kSaid, rd32(ram, kSaid) + 1);
}
// An unsigned word as a float, the compiler's way.
F unsigned_num(u32 v) {
    if (s32(v) >= 0)
        return num(s32(v));
    const F h = num(s32(v >> 1 | (v & 1)));
    return h + h;
}

} // namespace

// ---- the soft reset --------------------------------------------------------------------------------------

void fight_stop_draw(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 at : {0x1DE768u, 0x1F7670u, 0x1FE5B8u, 0x1FBAA8u, 0x27DFA8u})
        out(at);
    out(0x2024A0, {0});
    out(0x2024A0, {1});
    out(0x2028B8);
}

void practice_clear(std::span<u8> ram, StepCall call) {
    for (u32 at : {0x3580D0u, 0x3580D4u, 0x3580BCu, 0x3580C0u, 0x3580C4u, 0x3580C8u, 0x3580CCu})
        wr32(ram, at, 0);
    Out{ram, call}(0x1AB230);
}

void replay_pair_clear(std::span<u8> ram) {
    for (u32 k = 0; k < 2; k++) {
        wr32(ram, 0x3577A8 + 4 * k, 0);
        wr32(ram, 0x3577B0 + 4 * k, 0);
    }
}

void versus_clear(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x1AD450, {0});
    out(0x1AD430, {0});
    out(0x1AA0D0, {0});
    out(0x1AA5F0);
    out(0x1A9F38);
    out(0x1AD4A0, {0});
    out(0x1AD4C0, {0});
}

void fight_stop_all(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x1DDFF8);
    out(0x2686A0, {0x2DFBB8});
    for (u32 p = 0; p < 2; p++) {
        out(0x197BD8, {p, 0});
        out(0x2155E8, {p, 1});
    }
    for (u32 at : {0x1BE528u, 0x1A9060u, 0x19AD60u, 0x1AC798u})
        out(at);
    out(0x1DFFD8, {0});
    out(0x251030);
    out(0x1EFCE8);
}

u32 soft_reset(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x231730) != 0 || out(0x215E78, {1}) == 0 || rd32(ram, 0x35786C) == 0 || out(0x201BA0) == 0 || out(0x2695A8) == 0)
        return 0;
    out(0x1DE050);
    out(0x19ABF8);
    out(0x1A8F30);
    out(0x225308, {0});
    out(0x1DDE90);
    out(0x19AAE8, {0});
    out(0x20DDF0);
    out(0x196F60, {2});
    return 1;
}

// ---- a round's record ------------------------------------------------------------------------------------

void round_record_open(std::span<u8> ram, StepCall call, u32 first) {
    const Out out{ram, call};
    const u32 rec = rd32(ram, kRecord);
    wr16(ram, rec + 2, u16(out(0x197A98)));
    wr16(ram, rec + 4, u16(out(0x1A7270)));
    wr32(ram, rec + 0x1C, 0);
    wr32(ram, 0x357E08, out(0x1DDE30, {out(0x197B58)}));
    for (u32 p = 0; p < 2; p++) {
        const u32 f = rd32(ram, 0x2A9420 + 4 * p);
        wr16(ram, rec + 0x38 + 2 * p, rd16(ram, f + 0x40));
        wr16(ram, rec + 0x3C + 2 * p, rd16(ram, f + 0x42));
        wr16(ram, rec + 0x40 + 2 * p, rd16(ram, f + 0x48));
        wr16(ram, rec + 0x44 + 2 * p, ram[f + 0x19D]);
        wr32(ram, rec + 0xC + 4 * p, rd32(ram, f + 0x6BC));
        wr32(ram, rec + 0x14 + 4 * p, rd32(ram, f + 0x6C0));
        wr32(ram, rec + 0x50 + 0x10 * p, 0);
        wr32(ram, f + 0xD80, rec + 0x48 + 0x10 * p);
    }
    if (first != 1)
        return;
    const u32 stage = out(0x20CAB8, {2});
    const u32 n = stage != 0 ? rd32(ram, stage + 0x50) : 0; // the things that can break
    wr32(ram, rec + 0x458, n);
    wr32(ram, rec + 0x68, n);
    if (stage == 0)
        return;
    const u32 objects = rd32(ram, stage + 0x54), now = rd32(ram, rec + 0x6C), start = rd32(ram, rec + 0x45C);
    for (s32 i = 0; i < s32(n); i++) {
        const u32 v = rd32(ram, objects + 0x70 * u32(i) + 0x60);
        for (u32 to : {start, now}) {
            wr32(ram, to + 8 * u32(i), v);
            wr32(ram, to + 8 * u32(i) + 4, 0);
        }
    }
}

void round_record_copy(std::span<u8> ram, u32 k) {
    const u32 rec = rd32(ram, kRecord), fighters = rd32(ram, kFighters), flags = rd32(ram, kStageFlags);
    if (k == 1)
        for (u32 i = 1; i < 10; i++)
            wr16(ram, rec + 0x70 * i, 0);
    k = k > 9 ? 9 : k;
    const u32 to = rec + 0x70 * k;
    copy(ram, to, rec, 0x70);
    copy(ram, fighters + 0xB9A0 * k, fighters, 0xB9A0);
    copy(ram, flags + 0x400 * k, flags + 0x2400, 0x400);
    for (u32 p = 0; p < 2; p++)
        wr32(ram, to + 0x54 + 0x10 * p, fighters + 0xB9A0 * k + 0x5CD0 * p);
    wr16(ram, to, 1);
    wr32(ram, to + 0x6C, flags + 0x400 * k);
    copy(ram, flags + 0x2400, flags, 0x400);
}

// ---- the sound program's bytes ---------------------------------------------------------------------------

void sound_say_volume(std::span<u8> ram, s32 channel, u32 value) {
    const u32 at = rd32(ram, kSayAt);
    const bool known = channel >= 0 && channel < 4;
    if (known)
        ram[at] = u8(channel | 0x20);
    ram[at + known] = u8(value);
    wr32(ram, kSayAt, at + known + 1);
    wr32(ram, kSaid, rd32(ram, kSaid) + 2);
}

void sound_say_mono(std::span<u8> ram, u32 on) { say(ram, on == 1 ? 0x11 : 0x10); }

void sound_volumes(std::span<u8> ram, StepCall call) {
    for (u32 k = 0; k < 4; k++)
        Out{ram, call}(0x222E08, {k, rd32(ram, 0x2CC790 + 4 * k)});
}

// ---- the stage -------------------------------------------------------------------------------------------

void stage_area_nearest(std::span<u8> ram, StepCall call, u32 fold) {
    const Out out{ram, call};
    const u32 a = rd32(ram, 0x2A9420) + 0xE00, b = rd32(ram, 0x2A9424) + 0xE00;
    const F half = F::raw(0x3F000000);
    F best = real(ram, 0x3560A8);
    const u32 stage = out(0x20CAB8, {0});
    if (stage == 0)
        return;
    const u32 n = rd32(ram, stage + 0x30), areas = rd32(ram, stage + 0x34);
    if (n == 0)
        return;
    const F x = (real(ram, a) + real(ram, b)) * half, z = (real(ram, a + 8) + real(ram, b + 8)) * half;
    for (u32 i = 0; i < n; i++) {
        const u32 at = areas + 0xD0 * i;
        const F dx = x - (real(ram, at + 0x30) + real(ram, at + 0x90)) * half;
        const F dz = z - (real(ram, at + 0x38) + real(ram, at + 0x98)) * half;
        const F far = ee::sqrt(dx * dx + dz * dz);
        if (far < best) {
            wr32(ram, kArea, i);
            best = far;
        }
    }
    if (fold == 0)
        return;
    if (out(0x197A98) == 5) {
        if (rd32(ram, kArea) == 3)
            wr32(ram, kArea, 0);
    } else if (out(0x197A98) == 3 && rd32(ram, kArea) == 2) {
        wr32(ram, kArea, 1);
    }
}

void stage_objects_at_break(std::span<u8> ram, StepCall call, u32 film) {
    const Out out{ram, call};
    const u32 stage = out(0x20CAB8, {2});
    if (stage == 0)
        return;
    u32 object = rd32(ram, stage + 0x54), state = rd32(ram, 0x1B33B20);
    // A step's list: {count, next, count pairs of (kind, model)}; kind 2 shows, kind 3 hides.
    const auto mark = [&](u32 step, bool done) {
        for (s32 i = 0; i < word(ram, step); i++) {
            const u32 kind = rd32(ram, step + 8 + 8 * u32(i)), model = rd32(ram, step + 12 + 8 * u32(i));
            if ((kind == 2 || kind == 3) && model != 0)
                ram[model + 0xA6] = (kind == 2) == done, stage_object_touched(ram, model);
        }
    };
    for (s32 left = word(ram, stage + 0x50); left > 0; left--, state += 0x20, object += 0x70) {
        const s32 at = word(ram, state + 0x18);
        const u32 list = rd32(ram, object + 0x68);
        const s32 steps = word(ram, list + 4);
        if (at == 0)
            continue;
        for (s32 k = at; k >= 0; k--) { // all undone, from the last
            if (k >= steps)
                continue;
            u32 step = list + 0xC;
            for (s32 i = 0; i < k; i++)
                step = rd32(ram, step + 4);
            mark(step, false);
        }
        u32 step = list + 0xC;
        for (s32 k = 0; k <= s32(out(0x269E08, {film, u32(left)})) && k < steps; k++) {
            mark(step, true);
            step = rd32(ram, step + 4);
        }
    }
}

void stage8_objects_find(std::span<u8> ram, StepCall call, u32 model) {
    const Out out{ram, call};
    constexpr u32 kGlyphs = 0x1CE64F8, kOthers = 0x1CE6320, kMarks = 0x1CE6480, kLetters = 0x329E80;
    if (model == 0 || rd32(ram, 0x2A8BF8) != 8)
        return;
    wr32(ram, kOthers + 0x28, 0);
    wr32(ram, kMarks + 0x28, 0);
    const auto append = [&](u32 list, u32 most, u32 part) {
        if (const u32 n = rd32(ram, list + 0x28); n < most) {
            wr32(ram, list + 0x30 + 4 * n, part);
            wr32(ram, list + 0x28, n + 1);
        }
    };
    const s32 n = word(ram, model + 0x28);
    for (s32 i = 0; i < n; i++) {
        const u32 part = rd32(ram, model + 0x30 + 4 * u32(i));
        const s32 id = word(ram, part + 0x54);
        const auto raise = [&] { put(ram, part + 0x44, real(ram, part + 0x44) + F::raw(0x43E00000)); };
        const auto glyph = [&](s32 c) { return s32(out(0x1FBB58, {u32(c)})); };
        const auto set = [&](s32 k) { wr32(ram, kGlyphs + 4 * u32(k), part); };
        const auto within = [&](u32 from, u32 count) { return u32(id) - from < count; };
        if (id == 7) {
            wr32(ram, 0x357AF4, part);
            raise();
        }
        if (id < 2000)
            continue;
        if (id == 0x7D5) {
            wr32(ram, 0x357AF0, part);
            raise();
        } else if (within(0x9C4, 9)) {
            set(glyph(s8(id + 0x6D)));
        } else if (within(0xA28, 0x1A)) {
            set(id - 0xA28);
        } else if (within(0x283C, 0x1B)) {
            if (within(0x283C, 0x1A))
                if (const s32 k = glyph(s8(ram[kLetters + u32(id) - 0x283C])); k >= 0)
                    set(k);
        } else if (within(0xAF0, 10)) {
            wr32(ram, 0x1CE64D0 + 4 * (u32(id) - 0xAF0), part);
        } else if (within(0xA8C, 9)) {
            append(kMarks, 8, part);
        } else {
            if (id == 0x7FA)
                set(glyph('0'));
            append(kOthers, 0x4C, part);
        }
    }
    wr32(ram, 0x357AF8, kGlyphs + 4 * out(0x1FBB58, {'0'}));
    const u32 object = rd32(ram, out(0x2358F8, {kOthers, 0x802}) + 0x68);
    copy(ram, 0x1CE65D0, object + 0x20, 0x10);
}

void stage5_group_tag(std::span<u8> ram, StepCall call, u32 k, u32 tag) {
    const Out out{ram, call};
    const auto set = [&](u32 id_at) { wr16(ram, out(0x2358F8, {rd32(ram, 0x1E3410C), rd32(ram, id_at)}) + 0x52, u16(tag)); };
    set(0x310950 + 4 * k);
    for (u32 row = 0; row < 3; row++) {
        for (u32 side = 0; side < 2; side++) {
            const u32 at = 4 * side + 8 * row + 0x18 * k;
            set(0x310878 + at);
            for (u32 i = 0; i < 3; i++)
                set(0x310578 + 4 * side + 0x48 * k + 0x18 * i + 8 * row);
            set(0x3107B8 + at);
        }
        set(0x310970 + 4 * row + 0xC * k);
    }
    for (u32 side = 0; side < 2; side++)
        set(0x3109D0 + 4 * side + 8 * k);
}

// ---- the screen ------------------------------------------------------------------------------------------

void screen_offset(std::span<u8> ram, s32 x, s32 y) {
    constexpr u32 kDisplay = 0x1CCAF58;
    const bool wide = ram[0x1CCAFB4] != 0;
    const u32 v = ((u32(x) << (wide ? 1 : 2)) + rd16(ram, 0x1CCAFA8) & 0xFFF)
                | (((u32(y) << (wide ? 0 : 1)) + rd16(ram, 0x1CCAFAA) & 0x7FF) << 12);
    for (u32 at : {kDisplay, kDisplay + 0x28})
        wr32(ram, at, (rd32(ram, at) & 0xFF800000) | v);
}

void round_result_text(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 how = out(0x1BB5E8), text = rd32(ram, 0x30B998 + 12 * how);
    const s32 length = s32(out(0x22B330, {text}));
    out(0x1EFD20, {u32((0x280 - length * 0x34) >> 1), 0xC2, how == 1 ? 0xEu : 7u, 3, text, 0x3C}, {0x40000000});
}

void move_shares(std::span<u8> ram, StepCall call, u32 f, u32 to) {
    const u32 list = rd32(ram, f + 0x54);
    const s32 n = word(ram, list + 0x158);
    if (n <= 0)
        return;
    const u32 counts = rd32(ram, list + 0x19C);
    F total;
    for (s32 i = 0; i < n; i++)
        total = total + unsigned_num(rd32(ram, counts + 4 * u32(i)));
    for (s32 i = 0; i < n; i++) {
        const F share = total == F() ? F() : unsigned_num(rd32(ram, counts + 4 * u32(i))) * real(ram, 0x354EC8) / total;
        wr16(ram, to + 2 * u32(i), u16(ee::to_int(share)));
    }
    Out{ram, call}(0x29BDD0, {}, {total.bits});
}

u32 ram_sprintf(std::span<u8> ram, u32 to, u32 format, const u32* args, u32 n, bool& ok) {
    std::string text;
    u32 next = 0;
    ok = true;
    const auto arg = [&] {
        ok = ok && next < n;
        return ok ? args[next++] : 0;
    };
    for (u32 p = format; ram[p] != 0 && ok; p++) {
        if (ram[p] != '%') {
            text += char(ram[p]);
            continue;
        }
        std::string spec = "%";
        for (p++; (ram[p] >= '0' && ram[p] <= '9') || ram[p] == '-'; p++)
            spec += char(ram[p]);
        const char kind = char(ram[p]);
        char number[64];
        if (kind == '%') {
            text += '%';
        } else if (kind == 'c') {
            text += char(arg());
        } else if (kind == 's' && spec.size() == 1) {
            for (u32 s = arg(); ok && ram[s] != 0; s++)
                text += char(ram[s]);
        } else if ((kind == 'd' || kind == 'x' || kind == 'X' || kind == 'u') && spec.size() < 5) {
            std::snprintf(number, sizeof number, (spec + kind).c_str(), arg());
            text += number;
        } else {
            ok = false;
        }
    }
    if (!ok)
        return 0;
    for (u32 i = 0; i < text.size(); i++)
        ram[to + i] = u8(text[i]);
    ram[to + u32(text.size())] = 0;
    return u32(text.size());
}

void demo_game_over(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const s32 n = s32(rd32(ram, 0x35792C));
    s32 bright = 0x40;
    if (n >= 0x12D) {
        bright = 0;
        if (n < 0x168) {
            const F at = F::raw(rd32(ram, 0x356900));
            const F c = F::raw(sdk::cosf(at.bits));
            wr32(ram, 0x356900, (at + F::raw(rd32(ram, 0x3553A4))).bits);
            bright = ee::to_int((c + F::raw(0x3F800000)) * F::raw(0x3F000000) * F::raw(0x42800000));
        }
    }
    out(0x22BAF8, {0x3101F8, 2, 0x10, u32(bright), 0xC6, 0xD1});
}

void stage_sound_carried(std::span<u8> ram, StepCall call, u32 source, u32 sp) {
    const Out out{ram, call};
    const u32 f = out(0x1B9E08, {rd32(ram, source + 0x34)});
    if (f == 0 || (rd32(ram, f + 0x4C) >= 3 && rd32(ram, f + 0x4C) < 7))
        return;
    for (u32 i = 0; i < 16; i += 4)
        wr32(ram, sp + i, rd32(ram, f + 0xE00 + i));
    out(0x221778, {sp, sp + 0x10, sp + 0x14}, {rd32(ram, 0x3557C0), rd32(ram, 0x3557C4)});
    out(0x2246E8, {rd16(ram, source + 4)}, {rd32(ram, sp + 0x10), rd32(ram, sp + 0x14)});
}

} // namespace t4r::fight
