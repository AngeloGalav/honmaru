// The records (J8.5), ported from docs/specs/records_screen.md.

#include "fight/records_screen.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kWait = 0x356008, kPageAt = 0x356924, kKind = 0x357934, kEntry = 0x357938, kCount = 0x35793C;
constexpr u32 kPages = 0x3103B8; // the pages' kinds in order: 5 back to the third, 0xFF the end
constexpr u32 kRows = 0x39AF38;  // rows of 0x18: +0 place, +4 character, +8 its id, +0xC use, +0x10 value, +0x14 name
constexpr u32 kPage = 0x39AEA8, kStep = kPage, kLeft = kPage + 4, kScroll = kPage + 0xC, kScrollF = kPage + 0x10, kFrom = kPage + 0x14,
              kSpan = kPage + 0x18, kPhase = kPage + 0x1C;
constexpr u32 kNew = 0x39AEC8, kNewPad = kNew + 4, kNewWho = kNew + 8, kNewRow = kNew + 0xC, kCursor = kNew + 0x10, kGlow = kNew + 0x14,
              kTyped = kNew + 0x18, kEntered = kNew + 0x19, kLetters = kNew + 0x1A;
constexpr u32 kShown = 0x39AEE8; // the use pages' counters
constexpr u32 kAlphabet = 0x310430;
constexpr s32 kRowHeight = 0x4B0; // in 1/16 pixels
constexpr u32 kSaves = 0x36C5F8, kMine = 0x36EE18;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    void state(u32 s) const { (*this)(0x197A18, {s}); }
    bool paused() const { return (*this)(0x1A8F70) != 0; }
    F cosine(F v) const { return F::raw((*this)(0x297988, {}, {v.bits})); }
    F sine(F v) const { return F::raw((*this)(0x297B30, {}, {v.bits})); }
};

s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
F wave(F v) { return (v + F::raw(0x3F800000)) * F::raw(0x3F000000); } // -1..1 to 0..1
u32 alpha_of(F v) { return u32(ee::to_int(v * F::raw(0x43000000))); }

void copy_name(std::span<u8> ram, const Out& out, u32 to, u32 from) {
    out(0x22B258, {to, from, 3});
    wr8(ram, to + 3, 0);
}

// A character's costume entry; the sixteenth has another one when it is open.
u32 costume(const Out& out, u32 who) {
    if (who != 15)
        return out(0x1E2F50, {who, 0});
    const u32 plain = out(0x1E2F50, {15, 0}), other = out(0x1E2F50, {who, 2});
    return out(0x1E2DA0, {other}) != 0 ? other : plain;
}

} // namespace

void sprite_add(std::span<u8> ram, StepCall call, const SpriteList& list, const u32* v, u32 scale) {
    if (word(ram, list.at) >= s32(list.most) || v[0] >= list.kinds)
        return;
    const u32 to = Out{ram, call}(0x205CE8, {list.file}) + 0x28 * rd32(ram, list.at);
    wr32(ram, list.at, rd32(ram, list.at) + 1);
    for (u32 k = 0; k < 7; k++)
        wr32(ram, to + 4 * k, v[k]);
    wr32(ram, to + 0x1C, scale);
    if (list.file == kRecordsFaces.file)
        wr32(ram, to + 0x20, 0x808080);
}

void records_bar(std::span<u8> ram, StepCall call, u32 light, u32 corners, u32 color, u32 alpha) {
    constexpr u32 kBars = 0x356918;
    if (word(ram, kBars) >= 0x40)
        return;
    const u32 to = Out{ram, call}(0x205CE8, {0x90}) + 0xA0 * rd32(ram, kBars);
    wr32(ram, to + 4, 1);
    for (u32 k = 0; k < 0x40; k += 4)
        wr32(ram, to + 0x10 + k, rd32(ram, corners + k));
    for (u32 k = 0; k < 3; k++)
        wr8(ram, to + 0x90 + k, ram[color + k]);
    wr32(ram, to + 0x98, light);
    wr32(ram, to + 0x94, alpha);
    wr32(ram, kBars, rd32(ram, kBars) + 1);
}

void records_load(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x201AD0, {0x57, 0, 0, out(0x205FC0, {0, 0x32900})});
    out(0x201AD0, {0x4F, 0, 0, out(0x205CE8, {0x46})});
    out(0x201AD0, {0x54, 0, 0, out(0x205CE8, {0x84})});
    for (u32 at = 0x356908; at <= 0x356918; at += 4)
        wr32(ram, at, 0);
    out(0x24F080);
}

void records_pictures_ready(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x24F0A0) == 0)
        return;
    const u32 packed = out(0x205FC0, {0, 0x32900});
    out(0x197CC8, {packed, out(0x205CE8, {0x8C})});
    const auto upload = [&](u32 pictures, u32 table, u32 count) {
        const u32 a = out(0x205CE8, {pictures}), b = out(0x205CE8, {table});
        return out(0x24F220, {a, b, count}) == 0;
    };
    const bool one = upload(0x8C, 0x8D, 0xB), two = upload(0x46, 0x48, 0x18), three = upload(0x84, 0x85, 0x1B);
    if (!one || !two || !three)
        return;
    for (u32 at = 0x356908; at <= 0x356918; at += 4)
        wr32(ram, at, 0);
    out(0x24F090);
}

u32 per_mille(u32 part, u32 whole) {
    if (part >= whole && whole != 0)
        return 1000;
    for (; whole > 0x3FFFFF; whole >>= 1)
        part >>= 1;
    return whole == 0 ? 0 : part * 1000 / whole;
}

s32 use_pairs(std::span<u8> ram, StepCall call, u32 pairs, u32 count, u32 sp) {
    const Out out{ram, call};
    wr32(ram, count, 0);
    for (u32 who = 0; who < 19; who++)
        if (out(0x1EAC90, {who}) != 0 || out(0x1E2DD8, {who}) != 0) { // used before, or open
            const u32 n = rd32(ram, count);
            wr32(ram, count, n + 1);
            wr16(ram, sp + 2 * n, u16(who));
        }
    s32 total = 0;
    for (s32 k = 0; k < word(ram, count); k++) {
        const u32 who = rd16(ram, sp + 2 * u32(k)), to = pairs + 8 * u32(k);
        wr32(ram, to, who);
        const u32 use = out(0x1EAC90, {who});
        wr32(ram, to + 4, use);
        total += s32(use);
    }
    out(0x22B5D0, {pairs, rd32(ram, count), 0});
    return total;
}

s32 use_rows(std::span<u8> ram, StepCall call, u32 rows, u32 sp) {
    const Out out{ram, call};
    const u32 total = out(0x1EACE0, {sp, sp + 0xA0});
    s32 last = -1;
    u32 place = 0;
    for (s32 k = 0; k < word(ram, sp + 0xA0); k++) {
        const u32 row = rows + 0x18 * u32(k), pair = sp + 8 * u32(k);
        const s32 use = word(ram, pair + 4);
        wr32(ram, row, last == use ? place : u32(k)); // the same place for the same use
        last = use;
        place = rd32(ram, row);
        const u32 part = out(0x1EA9D0, {u32(use), total});
        wr32(ram, row + 0xC, part);
        wr32(ram, row + 4, rd32(ram, pair));
    }
    return word(ram, sp + 0xA0);
}

void records_rows(std::span<u8> ram, StepCall call, s32 kind, u32 sp) {
    const Out out{ram, call};
    const u32 saves = out(0x1EA970), mine = out(0x1E9F20);
    wr32(ram, kCount, 0);
    const bool time = kind == 0, wins = kind == 1, force = kind == 4, entry = rd32(ram, kEntry) != 0;
    if (kind == 2) {
        wr32(ram, kCount, out(0x1EB7F0, {kRows}));
        return;
    }
    if (!time && !wins && !force)
        return;
    const auto add = [&](u32 id, u32 value) {
        const u32 n = rd32(ram, kCount);
        wr32(ram, sp + 8 * n, id);
        wr32(ram, sp + 8 * n + 4, rd32(ram, value));
        wr32(ram, kCount, n + 1);
    };
    const u32 table = saves + (wins ? 0x11D0 : 0); // 20 entries of 12 bytes for each character
    if (force)
        for (u32 k = 0; k < 20; k++)
            add(k, saves + 0x2730 + 12 * k + 8);
    else if (entry) // the new record's character alone
        for (u32 k = 0; k < 20; k++)
            add(rd32(ram, mine + 4), table + 0xF0 * rd32(ram, mine + 4) + 12 * k + 8);
    else
        for (u32 who = 0; who < 19; who++)
            if (out(0x1E2DD8, {who}) != 0)
                add(who, table + 0xF0 * who + 8);
    out(0x22B5D0, {sp, rd32(ram, kCount), time ? 1u : 0u}); // times go up, the rest down
    s32 last = -1;
    u32 place = 0;
    for (s32 k = 0; k < word(ram, kCount); k++) {
        const u32 row = kRows + 0x18 * u32(k), pair = sp + 8 * u32(k), id = rd32(ram, pair);
        if (force) {
            const u32 who = rd16(ram, saves + 0x2734 + 12 * id);
            wr32(ram, row + 8, who);
            wr32(ram, row + 4, out(0x1E2FA0, {who}));
        } else {
            wr32(ram, row + 4, id);
        }
        const s32 value = word(ram, pair + 4);
        wr32(ram, row + 0x10, u32(value));
        wr32(ram, row, last == value ? place : u32(k));
        last = value;
        place = rd32(ram, row);
        copy_name(ram, out, row + 0x14, force ? saves + 0x2730 + 12 * id : table + 0xF0 * id + (entry ? 12 * u32(k) : 0));
    }
}

void records_page_start(std::span<u8> ram, StepCall call) {
    u32 step = 0;
    if (rd32(ram, kEntry) == 1) {
        const u32 row = rd32(ram, Out{ram, call}(0x1E9F20) + 8);
        wr32(ram, kNewRow, row);
        step = s32(row) >= 0 ? 4 : 0;
    }
    wr32(ram, kStep, step);
    wr32(ram, kPage + 8, 0);
    wr32(ram, kLeft, 0);
    wr32(ram, kScroll, rd32(ram, kCount) * u32(kRowHeight) - 0x4F0);
    for (u32 k = 0; k < 19; k++)
        wr32(ram, kShown + 4 * k, 0);
}

bool name_is_refused(std::span<u8> ram, StepCall call, u32 name) {
    for (u32 k = 0; k < 6; k++)
        if (Out{ram, call}(0x22B120, {rd32(ram, 0x2BF888 + 4 * k), name}) == 0)
            return true;
    return false;
}

void records_heading(std::span<u8> ram, StepCall call, u32 scale) {
    const Out out{ram, call};
    const auto put_one = [&](u32 kind, u32 how, u32 x, u32 y, u32 size, F s) { out(0x1FAC10, {kind, how, x, y, 0xFFF0, size, size}, {s.bits}); };
    const s32 kind = word(ram, kKind);
    const F s = F::raw(scale);
    if (kind == 4) { // Tekken Force: over the darkened picture
        wr32(ram, 0x35691C, 1);
        put(ram, 0x356920, s);
        put_one(10, 1, 0xF80, 0x2E0, 0x100, s + s);
        return;
    }
    const u32 title = kind == 1 ? 2 : kind == 2 ? 4 : 3, column = kind == 1 ? 5 : kind == 2 ? 7 : 6;
    put_one(0, 2, 0x1400, 0x390, 0x100, s);
    const F faint = s * real(ram, 0x3553A8);
    put_one(title, 3, 0x1400, 0x200, 0x100, faint);
    put_one(8, 2, 0xF00, 0x340, 0xCC, faint);
    put_one(1, 1, 0x2270, 0x2A0, 0x100, s);
    put_one(column, 2, 0xD00, 0x240, 0x100, s);
}

void records_name_entry(std::span<u8> ram, StepCall call, s32 y) {
    const Out out{ram, call};
    const u32 pad = rd32(ram, kNewPad);
    const u32 repeat = rd32(ram, 0x356030 + 4 * pad), pressed = rd32(ram, 0x356028 + 4 * pad);
    s32 letter = s8(ram[kLetters + rd32(ram, kCursor)]);
    out(0x22BAF8, {0x310260, 1, 7, 0x1B4, u32(y + 0x33), u32(word(ram, kLeft) / 60)});
    if (repeat & 0xA000) {
        wr8(ram, kTyped, 1);
        if (repeat & 0x2000)
            letter = s8(letter + 1);
        if (repeat & 0x8000)
            letter = s8(letter - 1);
        letter = letter < 0 ? 0x35 : letter;
        letter = letter > 0x35 ? 0 : letter;
        wr8(ram, kLetters + rd32(ram, kCursor), u8(letter));
        out(0x2248A0, {8, 0, 0x100});
    }
    if (pressed & 0xF0) {
        out(0x2248A0, {9, 0, 0x100});
        const s32 at = word(ram, kCursor);
        if (letter == 0x34) { // back
            if (at > 0) {
                wr8(ram, kLetters + u32(at), 0x35);
                wr32(ram, kCursor, rd32(ram, kCursor) - 1);
            }
        } else {
            if (u8(letter) >= 0x34) // the end mark
                letter = 0x35;
            wr8(ram, kLetters + u32(at), u8(letter));
            if (word(ram, kCursor) < 2) {
                const u32 next = rd32(ram, kCursor) + 1;
                wr32(ram, kCursor, next);
                wr8(ram, kLetters + next, u8(letter));
            } else {
                wr8(ram, kEntered, 1);
            }
        }
    }
    for (s32 k = 0; k <= word(ram, kCursor); k++) {
        const s32 mine = s8(ram[kLetters + u32(k)]);
        s32 shown = mine < 0 ? ' ' : s8(ram[kAlphabet + u32(mine)]);
        if (mine >= 0 && shown == '>' && k != word(ram, kCursor))
            shown = ' ';
        const u32 x = u32(k * 0x34 + 0x1D0);
        out(0x22BAF8, {0x310270, 3, shown == '<' || shown == '>' ? 0x15u : 0x18u, x, u32(y - 1), u32(shown)});
        if (k == word(ram, kCursor))
            out(0x22BAF8, {0x310280, 3, 0x15, alpha_of(wave(out.sine(real(ram, 0x357930)))), x, u32(y + 0xB), u32(shown)});
    }
    if (!out.paused())
        put(ram, 0x357930, real(ram, 0x357930) + real(ram, 0x3553AC));
    if (word(ram, kLeft) <= 0) { // out of time
        out(0x2248A0, {9, 0, 0x100});
        wr8(ram, kEntered, 1);
    }
}

namespace {

// The name is in: into the row and the save's table, then to the memory card.
void enter_name(std::span<u8> ram, const Out& out, u32 sp) {
    const u32 who = rd32(ram, kNewWho), saves = out(0x1EA970), entry = 12 * rd32(ram, out(0x1E9F20) + 8);
    const u32 kind = rd32(ram, kKind);
    if (kind < 2 || kind == 4) {
        const u8 typed = ram[kTyped];
        for (u32 k = 0; k < 3; k++) {
            const u8 c = ram[kAlphabet + u32(s32(s8(ram[kLetters + k])))];
            wr8(ram, sp + k, c == '<' || c == '>' ? ' ' : c);
        }
        wr8(ram, sp + 3, 0);
        if (typed == 0 || out(0x1FBAD0, {sp}) != 0) // the character's own name instead
            copy_name(ram, out, sp, out(0x1FBBC0, {who}));
        copy_name(ram, out, kRows + 0x18 * rd32(ram, kNewRow) + 0x14, sp);
        copy_name(ram, out, saves + entry + (kind == 4 ? 0x2730 : 0xF0 * who + (kind == 1 ? 0x11D0 : 0)), sp);
        out(0x231AE8);
    }
    wr32(ram, kLeft, 60);
    wr32(ram, kStep, 7);
    wr32(ram, kGlow, 0);
    out(0x222F80, {~0u, 120, 0});
}

} // namespace

void records_page(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    F fade = F::raw(0x3F800000);
    u32 alpha = 0x80;
    const auto wait = [&] { // a frame less, unless paused
        if (!out.paused())
            wr32(ram, kLeft, rd32(ram, kLeft) - 1);
        return word(ram, kLeft) > 0;
    };
    const auto to = [&](u32 step, u32 left) {
        wr32(ram, kLeft, left);
        wr32(ram, kStep, step);
    };
    const auto fade_out = [&] {
        to(3, 60);
        wr32(ram, kPhase, 0);
    };
    const auto gone = [&](u32 step) {
        fade = F();
        alpha = 0;
        wr32(ram, kStep, step);
    };
    switch (rd32(ram, kStep)) {
    case 0:
        if (s32(out(0x197A28)) >= 3)
            to(1, rd32(ram, kCount) * u32(kRowHeight));
        break;
    case 1: // from the last row up to the first
        if (!out.paused()) {
            wr32(ram, kScroll, rd32(ram, kScroll) - 0x28);
            wr32(ram, kLeft, rd32(ram, kLeft) - 0x28);
        }
        if (word(ram, kLeft) <= 0)
            to(2, 300);
        break;
    case 2:
        if (wait())
            break;
        if (rd32(ram, kKind) == 2)
            wr32(ram, kStep, 11);
        else
            fade_out();
        break;
    case 3:
        fade = wave(out.cosine(real(ram, kPhase)));
        alpha = alpha_of(fade);
        if (!out.paused()) {
            put(ram, kPhase, real(ram, kPhase) + real(ram, 0x3553B0));
            wr32(ram, kLeft, rd32(ram, kLeft) - 1);
        }
        if (word(ram, kLeft) <= 0)
            gone(9);
        break;
    case 4: { // to the new record's row
        const F from = ee::int_to_f(word(ram, kScroll));
        wr32(ram, kPhase, rd32(ram, 0x3553B4));
        to(5, 60);
        put(ram, kScrollF, from);
        put(ram, kFrom, from);
        put(ram, kSpan, from - ee::int_to_f((word(ram, kCount) - word(ram, kNewRow)) * kRowHeight) - from);
        out(0x222EF0, {0xF});
        break;
    }
    case 5:
        if (!out.paused()) {
            const F part = wave(out.cosine(real(ram, kPhase)));
            put(ram, kPhase, real(ram, kPhase) + real(ram, 0x3553B8));
            wr32(ram, kLeft, rd32(ram, kLeft) - 1);
            const F at = part * real(ram, kSpan) + real(ram, kFrom);
            wr32(ram, kScroll, u32(ee::to_int(at)));
            put(ram, kScrollF, at);
        }
        if (word(ram, kLeft) <= 0) {
            const F at = real(ram, kFrom) + real(ram, kSpan);
            to(6, 3600);
            put(ram, kScrollF, at);
            wr32(ram, kScroll, u32(ee::to_int(at)));
        }
        break;
    case 6:
        wait();
        if (ram[kEntered] == 1)
            enter_name(ram, out, sp);
        break;
    case 7:
        if (!out.paused()) {
            put(ram, kGlow, real(ram, kGlow) + real(ram, 0x3553BC));
            wr32(ram, kLeft, rd32(ram, kLeft) - 1);
        }
        if (word(ram, kLeft) <= 0) {
            wr32(ram, kStep, 8);
            out(0x231B00);
        }
        break;
    case 8:
        if (out(0x231730) == 0)
            fade_out();
        break;
    case 9:
        if (rd32(ram, kEntry) == 1) { // the new record is over: all the pages from the first
            out(0x1FBAA8);
            if (rd32(ram, kKind) != 4)
                wr32(ram, kPageAt, ~0u);
        }
        gone(10);
        break;
    case 10: gone(10); break;
    case 11: break;
    default: out(0x1FBAA8); break;
    }

    out(0x1FBCE8, {}, {fade.bits});
    out(0x1EF7A0, {0xFFF0});
    const auto text = [&](u32 format, u32 font, u32 color, u32 a, u32 x, s32 y, u32 v) { out(0x22BAF8, {format, font, color, a, x, u32(y), v}); };
    s32 row = word(ram, kScroll) / kRowHeight;
    for (s32 line = 0; line < 7; line++, row++) {
        if (row < 0 || row >= word(ram, kCount))
            continue;
        const s32 top = line * kRowHeight - word(ram, kScroll) % kRowHeight, y = top >> 4;
        const u32 at = kRows + 0x18 * u32(row), counter = kShown + 4 * u32(row);
        const auto picture = [&](u32 list, u32 kind, u32 how, u32 x, s32 py) {
            out(list, {kind, how, x, u32(py), 0xFFF0, 0x100, 0x100}, {fade.bits});
        };
        picture(0x1FACE0, 9, 2, 0x1400, top + 0x320);
        if (const s32 tens = (row + 1) / 10; tens != 0)
            text(0x310290, 4, 0x13, alpha, 0x17, y + 10, u32(tens));
        text(0x310290, 4, 0x13, alpha, 0x38, y + 10, u32((row + 1) % 10));
        text(0x3102A0, 2, 0x13, alpha, 0x69, y + 0x1C, out(0x1FBB98, {u32(row)})); // ST, ND, RD, TH
        const u32 who = costume(out, rd32(ram, at + 4));
        const u32 face = out(0x24F108, {out(0x1E2FF8, {who})});
        picture(0x1FADB0, 0x1A, 2, 0xCA0, top + 0x1E0);
        picture(0x1FADB0, face, 1, 0xCA0, top + 0x1E0);
        const u32 name = out(0x24F0C0, {out(0x1E2FF8, {who})});
        picture(0x1FAE88, name, 1, (0xED - rd32(ram, 0x3103D0 + 4 * name)) << 4, top + 0x3A0);

        const s32 kind = word(ram, kKind);
        if (kind == 1) {
            const u32 wins = rd32(ram, at + 0x10);
            text(wins < 2 ? 0x3102E0 : 0x3102F8, 2, 0x14, alpha, 0xFD, y + 0x11, wins);
        } else if (kind == 0) {
            const s32 time = s32(rd32(ram, at + 0x10) * 100 / 60);
            text(0x3102B0, 2, 0x14, alpha, 0xFD, y + 0x11, u32(time / 6000));
            out(0x22BAF8, {0x3102C0, 2, 0x14, alpha, 0x12A, u32(y + 0x11)});
            text(0x3102B0, 2, 0x14, alpha, 0x13B, y + 0x11, u32(time / 100 % 60));
            out(0x22BAF8, {0x3102D0, 2, 0x14, alpha, 0x16D, u32(y + 0x11)});
            text(0x3102B0, 2, 0x14, alpha, 0x182, y + 0x11, u32(time % 100));
        } else if (kind == 4) {
            text(0x310310, 2, 0x14, alpha, 0xFD, y + 0x11, rd32(ram, at + 0x10));
        } else if (kind == 2) { // how often it was used, counting up, and its bar
            const s32 use = word(ram, at + 0xC);
            if (word(ram, counter) >= use)
                wr32(ram, counter, u32(use));
            text(0x310320, 2, 0x14, alpha, 0xF0, y + 0x11, u32(word(ram, counter) / 10));
            out(0x22BAF8, {0x310330, 2, 0x14, alpha, 0x13B, u32(y + 0x11)});
            text(0x310340, 2, 0x14, alpha, 0x150, y + 0x11, u32(word(ram, counter) % 10));
            if (!out.paused() && y >= 0x27)
                wr32(ram, counter, rd32(ram, counter) + 4);
            const u32 color = out(0x24F120, {out(0x24F0F0, {out(0x1E2FF8, {who})})});
            const s32 most = word(ram, kRows + 0xC);
            const s32 full = most != 0 ? word(ram, counter) * 0xBA0 / most : 0, length = full < 0xBA0 ? full : 0xBA0;
            const s32 left = 0x25C0 - length, right = 0x26C0 - length;
            const auto bar = [&](u32 light, std::initializer_list<s32> corners) {
                u32 to4 = sp + 0x10;
                for (const s32* c = corners.begin(); c != corners.end(); c += 2, to4 += 0x10) {
                    wr32(ram, to4, u32(c[0]));
                    wr32(ram, to4 + 4, u32(top + c[1]));
                    wr32(ram, to4 + 8, 0xFFF0);
                    wr32(ram, to4 + 0xC, 0);
                }
                out(0x1FAF58, {light, sp + 0x10, color}, {0x3FC00000});
            };
            bar(4, {left, 0x80, 0x25C0, 0x80, right, 0x100, 0x26C0, 0x100});  // the top edge
            bar(2, {left, 0x80, right, 0x100, left, 0x300, right, 0x380});    // the left one
            bar(1, {right, 0x100, 0x26C0, 0x100, right, 0x380, 0x26C0, 0x380}); // the front
        }
        if (kind != 0 && kind != 1 && kind != 4)
            continue;
        const bool fresh = row == word(ram, kNewRow);
        if (rd32(ram, kStep) == 6 && fresh) {
            out(0x1FC108, {u32(y)});
        } else if (rd32(ram, kStep) != 5 || !fresh) {
            text(0x3102A0, 3, 0x10, alpha, 0x1D0, y - 1, at + 0x14);
            if (rd32(ram, kStep) == 7 && fresh)
                text(0x3102A0, 3, 0x18, alpha_of(wave(out.cosine(real(ram, kGlow)))), 0x1D0, y - 1, at + 0x14);
        }
    }
    out(0x1EF7A0, {0xFFFFFF0});
}

void records_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto draw = [&] {
        out(0x1FD1E0);
        out(0x1FC420);
    };
    const auto wait = [&] {
        if (!out.paused())
            wr32(ram, kWait, rd32(ram, kWait) - 1);
        return word(ram, kWait) > 0;
    };
    switch (out(0x197A28)) {
    case 0:
        out(0x22A030, {0});
        out(0x1A8F30);
        out(0x197A58, {1});
        out(0x197DA8, {0});
        if (rd32(ram, 0x2A8BF8) == 9) { // the stage behind: Tekken Force's by how far it went
            const u32 part = rd32(ram, 0x2A8C28) & 3;
            const bool six = part == 0 || (part != 1 && (out(0x20E038, {2}) & 1) != 0);
            out(0x197A88, {six ? 6u : 3u});
        } else if (out(0x197A98) > 10) {
            out(0x197A88, {out(0x20E038, {11})});
        }
        out(0x202930);
        out(0x1FB0F0);
        if (rd32(ram, kEntry) == 0)
            out(0x231B00);
        out.state(1);
        break;
    case 1:
        if ((rd32(ram, kEntry) == 0 && out(0x231730) != 0) || out(0x202850) == 0 || out(0x1FB178) == 0)
            break;
        out(0x22A980, {out(0x197A98) == 5 ? 8u : 0u});
        out(0x197DA8, {1});
        for (u32 step : {0x215628u, 0x2566D8u, 0x20D3F8u, 0x1FB1C8u})
            out(step);
        out(0x1FD218, {rd32(ram, kKind)});
        out(0x1FBC38);
        out(0x21BD00, {0x2CA7B0, 0, out(0x205CE8, {0xB})});
        out(0x2186E8, {0x2CA6D0});
        out(0x2186E8, {0x2CA5F0});
        out(0x1A74C0, {4});
        out(0x1BA508);
        wr32(ram, kWait, 60);
        out.state(2);
        out(0x250CD8, {60, 0, 0, 0});
        break;
    case 2:
        draw();
        if (!wait())
            out.state(3);
        break;
    case 3: {
        draw();
        if (word(ram, kStep) < 10)
            break;
        const u32 at = rd32(ram, kPageAt) + 1, kind = rd32(ram, kPages + 4 * at);
        wr32(ram, kPageAt, at);
        wr32(ram, kKind, kind);
        if (kind == 5) {
            wr32(ram, kPageAt, 2);
            wr32(ram, kKind, rd32(ram, kPages + 8));
        } else if (kind != 0xFF) { // the next page
            out(0x1FD218, {kind});
            out(0x1FBC38);
            break;
        }
        wr32(ram, kWait, 60);
        out.state(4);
        out(0x250C78, {0x3E, 0, 0, 0});
        break;
    }
    case 4:
        draw();
        if (!wait()) {
            out(0x197DA8, {0});
            out.state(5);
        }
        break;
    case 5: {
        constexpr u32 kTurn = 0x356974; // the logo and the demo take turns
        out(0x250D40, {0, 0, 0}, {0x43000000});
        out(0x22A980, {0});
        out(0x1FB2B8);
        if (rd32(ram, kKind) == 0xFF) {
            out(0x196F60, {5});
            break;
        }
        if ((rd32(ram, kTurn) & 1) == 0)
            out(0x196F60, {5});
        else
            out(0x1DD7F8, {10, 0});
        wr32(ram, kTurn, rd32(ram, kTurn) ^ 1);
        break;
    }
    default: break;
    }
}

void card_save_names(std::span<u8> ram, StepCall call, u32 work) {
    const Out out{ram, call};
    wr32(ram, work + 0x18, 0);
    wr32(ram, work + 0x180, 3);
    wr32(ram, work + 0xE0, out(0x205CE8, {0x99}));
    wr32(ram, work + 0xE4, 0xC400);
    out(0x2A2A00, {work + 0x5C, 0x357248, 0x31F480, 0x31F490});
    out(0x2A2A00, {work + 0x1C, 0x357228, work + 0x5C});
    wr32(ram, work + 0xDC, out(0x231750, {work + 0x9C}));
}

bool card_save_start(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kWork = 0x1CD58C0;
    if (ram[kWork] != 0) // busy
        return false;
    if (ram[kWork + 3] != 0 && out(0x1E2118) != 0) { // something to save, and autosave is on
        out(0x2318E0, {kWork});
        out(0x231AB0, {kWork, 0x25, 200});
    }
    return true;
}

u32 card_language(std::span<u8> ram, StepCall call, u32 to) {
    const Out out{ram, call};
    const u32 language = out(0x197C80);
    out(0x2A2A00, {to, 0x357228, rd32(ram, 0x31F374 + 8 * language)});
    return language;
}

void figures_place(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    u32 p = out(0x1B9E08, {0});
    for (s32 left = s32(out(0x1B9DF8)); left > 0; left--, p += 0xF20)
        out(0x1A25A8, {p, rd32(ram, p + 0x60)});
}

void figures_keep(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    s32 left = s32(out(0x1B9DF8));
    for (u32 p = out(0x1B9E08, {0}); left > 0; left--, p += 0xF20) {
        wr16(ram, p + 0x96, rd16(ram, p + 0x94));
        wr32(ram, p + 0x5C, rd32(ram, p + 0xB8));
        out(0x1A6348, {p});
    }
}

} // namespace t4r::fight
