// The memory card's driver, its message box and the replays' files (J8.8), ported from docs/specs/saves.md §4, §7.

#include "fight/card.h"

#include <algorithm>
#include <array>
#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kSystemFile = 0x99, kIcons = 0x9A, kReplayFile = 0x71; // resources
constexpr u32 kBuffer = 0x357A60;                                    // where the system data's file is
constexpr u32 kPath = kCardDriver + 0xB0, kSlash = 0x357208, kAll = 0x357210, kDot = 0x357218, kDots = 0x357220;
constexpr u32 kSystemBytes = 0xC400, kKey = 0x3578D0, kAlphabet = 0x30FBA8, kModes = 0x2BD888;
constexpr u32 kHeader = 0x357DC0, kHeaderBytes = 0x2C4, kWords = 0x3577BC, kRounds = 0x3577C0, kEvents = 0x3577C4;
constexpr u32 kFighters = 0x2A9420, kInputLists = 0x3577D0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 word(u32 at) const { return rd32(ram, at); }
    s32 value(u32 at) const { return s32(rd32(ram, at)); }
    void set(u32 at, u32 v) const { wr32(ram, at, v); }
};

void copy(std::span<u8> ram, u32 to, u32 from, u32 n) {
    std::copy_n(ram.begin() + from, n, ram.begin() + to);
}

// The blocks of the system data's file: where in it, where in RAM, how many bytes.
struct Block {
    u32 at, ask, bytes; // ask = the routine that gives the address, 0 = the table inside the program
};
constexpr Block kBlocks[] = {{5, 0x1E2050, 0x88}, {0x8D, 0x1EA970, 0x2820}, {0x28AD, 0x1EAB50, 0x164}, {0x2A11, 0x1B22D8, 0x3C00}, {0x6611, 0, 0xC8}};

} // namespace

// --- the driver ---

void card_driver_reset(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(kMcInit);
    for (u32 k : {0u, 4u, 8u, 0xCu, 0x84u, 0x88u, 0x54u, 0x58u, 0x48u, 0x4Cu, 0x50u, 0x64u, 0x68u, 0x6Cu, 0x70u, 0x74u, 0x78u, 0x8Cu})
        out.set(kCardDriver + k, 0);
    std::fill_n(ram.begin() + kCardDriver + 0x90, 0x20, u8(0));
}

s32 card_wait(std::span<u8> ram, StepCall call, u32 d) {
    const Out out{ram, call};
    if (out.word(d + 8) == 0)
        return -1;
    if (const s32 now = s32(out(kMcSync, {1, d + 8, d + 0x54})); now != 1)
        return now;
    const s32 end = out.value(d + 0x54);
    const u32 what = out.word(d + 8);
    out.set(d + 0x58, 1);
    if (end == -2) { // a card without a format
        out.set(d + 0x5C, 1);
        out.set(d + 0x50, 0);
    } else if (end == -1) { // another card
        if (what == 0x10)
            out.set(d + 0x58, 0);
        else
            out.set(d + 0x5C, 1), out.set(d + 0x50, 1);
    } else if (end < 0) {
        if (end >= -7) // full, missing, refused
            return out.set(d + 8, 0), 1;
        if (what == 1) {
            if (out.word(d + 0x48) != 1) {
                if (out.word(d + 0x48) == 3)
                    return out.set(d + 8, 0), 1;
                out.set(d + 0x58, 0);
            }
        } else {
            out.set(d + 0x58, 0);
        }
    } else if (what == 1) {
        if (out.word(d + 0x50) == 0)
            out.set(d + 0x54, u32(-2));
    } else if (what == 2) {
        out.set(d + 0x28, u32(end));
    } else if (what == 0xD) {
        out.set(d + 0x34, u32(end));
    } else if (what == 0x10 || what == 0x11) {
        out.set(d + 0x50, what == 0x10);
    }
    out.set(d + 8, 0);
    return 1;
}

u32 card_kind(std::span<u8> ram, u32 d) {
    const u32 s = rd32(ram, d + 0x64) | (rd32(ram, d + 0x50) == 0 ? 4 : 0);
    if ((s & 1) != 0)
        return 9;
    if ((s & 2) != 0)
        return 8;
    if ((s & 4) != 0)
        return 7;
    if ((s & 0x140) != 0)
        return 6;
    if ((s & 0x20) != 0)
        return (s & 0x10) != 0 ? 5 : 4;
    return (s & 8) != 0 ? 2 : 1;
}

void card_status_make(std::span<u8> ram, u32 d) {
    const auto w = [&](u32 k) { return rd32(ram, d + k); };
    u32 s = w(0x58) == 0;
    s |= w(0x48) != 2 ? 2 : 0;
    s |= w(0x5C) != 0 ? 8 : 0;
    s |= w(0x60) != 0 ? 0x10 : 0;
    s |= w(0x68) == 0 ? 0x20 : 0;
    s |= w(0x6C) != 0 ? 0x40 : 0;
    s |= w(0x70) != 0 ? 0x80 : 0;
    s |= w(0x74) != 0 ? 0x100 : 0;
    s |= w(0x78) != 0 ? 0x800 : 0;
    wr32(ram, d + 0x64, s);
}

u32 card_command(std::span<u8> ram, StepCall call, u32 fn, const u32* a) {
    const Out out{ram, call};
    const u32 d = a[0], port = out.word(d), slot = out.word(d + 4);
    const auto w = [&](u32 k) { return out.word(d + k); };
    u32 what = 0, end = 0;
    switch (fn) {
    case 0x22DAB8: what = 1, end = out(kMcGetInfo, {port, slot, d + 0x48, d + 0x4C, d + 0x50}); break;
    case 0x22DB08: what = 2, end = out(kMcOpen, {port, slot, w(0x14), w(0x24)}); break;
    case 0x22DB50: what = 3, end = out(kMcClose, {w(0x28)}); break;
    case 0x22DB90: what = 5, end = out(kMcRead, {w(0x28), w(0x1C), w(0x20)}); break;
    case 0x22DBD8: what = 6, end = out(kMcWrite, {w(0x28), w(0x1C), w(0x20)}); break;
    case 0x22DC20: what = 0xF, end = out(kMcDelete, {port, slot, w(0x14)}); break;
    case 0x22DC68: what = 0xD, end = out(kMcGetDir, {port, slot, a[1], a[2], a[3], a[4]}); break;
    case 0x22DCF8: what = 0xB, end = out(kMcMkdir, {port, slot, a[1]}); break;
    case 0x22DD50: what = 0xC, end = out(kMcChdir, {port, slot, w(0x18), w(0x44)}); break;
    case 0x22DD98: what = 0x10, end = out(kMcFormat, {port, slot}); break;
    case 0x22DDD8: what = 0x11, end = out(kMcUnformat, {port, slot}); break;
    default: return 0;
    }
    if (end != 0)
        return end;
    if (fn == 0x22DC68)
        out.set(d + 0x18, a[1]), out.set(d + 0x24, a[2]), out.set(d + 0x30, a[3]), out.set(d + 0x2C, a[4]);
    else if (fn == 0x22DCF8)
        out.set(d + 0x18, a[1]);
    out.set(d + 8, what);
    return 0;
}

u32 card_blocks(std::span<u8> ram, const u32* a, u32 stack) {
    s32 n = 0, files = 0, bytes = s32(a[0]);
    for (; bytes != -1; files++) { // a file takes whole kilobytes, and half of one for its entry
        n += (bytes + 0x3FF > -1 ? bytes + 0x3FF : bytes + 0x7FE) >> 10;
        bytes = s32(files < 7 ? a[1 + files] : rd32(ram, stack + 8 * u32(files - 7)));
    }
    return u32(n + (files + 2) / 2 + 2);
}

u32 card_request_save(std::span<u8> ram, StepCall call, const u32* a) {
    const Out out{ram, call};
    if (out.word(kCardDriver + 0x84) != 0 || out.word(kCardDriver + 0xC) != 0)
        return 1;
    const auto req = [&](u32 k, u32 v) { out.set(kCardRequest + k, v); };
    const s32 kind = s32(a[0]);
    const std::array<u32, 3> icon = kind == 1 ? std::array<u32, 3>{2, 0x3C2A, 0x31F250} : kind == 2 ? std::array<u32, 3>{3, 0x3C72, 0x31F260} : std::array<u32, 3>{1, 0x3C90, 0x31F240};
    req(0x20, 2);
    req(0x30, 0), req(0x34, 0x3C4), req(0x38, 0x31F230);
    for (u32 k = 0; k < 3; k++)
        req(0x3C + 4 * k, icon[k]);
    for (u32 k = 0; k < 7; k++)
        req(4 * k, a[k]);
    req(0x1C, out(0x22CD28, {a[6], 0x3C4, icon[1], ~0u}));
    return 0;
}

u32 card_request_read(std::span<u8> ram, const u32* a) {
    if (rd32(ram, kCardDriver + 0x84) != 0 || rd32(ram, kCardDriver + 0xC) != 0)
        return 1;
    for (const auto& [k, i] : {std::pair<u32, u32>{0, 0}, {4, 1}, {8, 2}, {0xC, 3}, {0x10, 4}, {0x24, 5}, {0x28, 6}})
        wr32(ram, kCardRequest + k, a[i]);
    wr32(ram, kCardRequest + 0x2C, 0);
    return 0;
}

u32 card_ask(std::span<u8> ram, u32 state) {
    if (rd32(ram, kCardDriver + 0x84) != 0)
        return 1;
    wr32(ram, kCardDriver + 0x84, state);
    wr32(ram, kCardDriver + 0x10, 1);
    return 0;
}

u32 card_status(std::span<u8> ram) {
    const auto w = [&](u32 k) { return rd32(ram, kCardDriver + k); };
    return w(0x64) | (w(0x50) == 0 ? 4 : 0) | (w(0x84) != 0 || w(0x88) != 0 ? 0x8000 : 0);
}

void card_scramble(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    for (const Block& b : kBlocks)
        copy(ram, p + b.at, b.ask != 0 ? out(b.ask) : 0x2CF560, b.bytes);
    out.set(p + 1, kSystemBytes);
    u8 sum = 0;
    for (u32 i = 1; i < kSystemBytes; i++)
        sum = u8(sum + ram[p + i]);
    u8 last = ram[p] = u8(-sum);
    for (u32 i = 1; i < kSystemBytes; i++)
        last = ram[p + i] = u8(ram[p + i] + 5 * last + 1);
    out(0x280620, {0});
}

u32 card_unscramble(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    u8 last = ram[p], sum = last;
    for (u32 i = 1; i < kSystemBytes; i++) {
        const u8 c = ram[p + i];
        ram[p + i] = u8(c - (5 * last + 1));
        sum = u8(sum + ram[p + i]);
        last = c;
    }
    if (sum != 0 || out.word(p + 1) != kSystemBytes)
        return 0;
    for (const Block& b : kBlocks)
        copy(ram, b.ask != 0 ? out(b.ask) : 0x2CF560, p + b.at, b.bytes);
    return 1;
}

u32 text_join(std::span<u8> ram, StepCall call, u32 to, std::span<const u32> parts) {
    const Out out{ram, call};
    u32 at = to;
    for (u32 from : parts) {
        if (from == 0)
            break;
        while (const u8 c = ram[from++]) {
            const bool two = out(0x1EC678, {c}) != 0; // a letter of two bytes
            ram[at++] = c;
            if (two)
                ram[at++] = ram[from++];
        }
    }
    ram[at] = 0;
    return at - to;
}

void card_driver_step(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 d = kCardDriver, q = kCardRequest;
    const auto dw = [&](u32 k) { return out.word(d + k); };
    const auto dv = [&](u32 k) { return out.value(d + k); };
    const auto rq = [&](u32 k) { return out.word(q + k); };
    const auto put = [&](u32 k, u32 v) { out.set(d + k, v); };
    const auto go = [&](u32 state) { put(0xC, state); };
    static_cast<void>(sp);
    u32 icons[4];
    for (u32 i = 0; i < 4; i++)
        icons[i] = out(0x205CE8, {kIcons + i});
    out.set(kBuffer, out(0x205CE8, {kSystemFile}));
    const s32 wait = s32(out(0x22DE50, {d}));
    const u32 kind = out(0x22DFB0, {d});
    const auto folder = [&] { out(0x22B3C0, {kPath, kSlash, rq(4), 0}); };
    const auto enter = [&](u32 then) { out(0x22D088, {d, kPath, 0, then}); };
    const u32 state = dw(0xC);
    const s32 end = dv(0x54);
    switch (state) {
    case 0:
        if (dw(0x84) != 0) {
            go(dw(0x84));
            put(0x88, 1);
            put(0x84, 0);
        }
        return;
    case 1: // which card is it
        if (wait == -1)
            out(0x22DAB8, {d});
        if (wait != 1)
            return;
        put(0x60, dv(0x4C) < out.value(q + 0x1C));
        put(0x58, 1);
        if (end == 0)
            return go(2);
        if (end == -1 || end == -2) {
            put(0x50, end == -1);
            put(0x5C, 1);
            return go(end == -1 ? 2 : 4);
        }
        if (end != -5)
            put(0x58, 0);
        return go(4);
    case 2: // what the folder holds
        if (wait == -1) {
            out(0x22B3C0, {kPath, kSlash, rq(4), kAll, 0});
            out(0x22DC68, {d, kPath, 0, 0x310, out.word(kBuffer)});
        }
        if (wait != 1)
            return;
        for (u32 k : {0x68u, 0x6Cu, 0x70u, 0x74u})
            put(k, 0);
        if (end < 0)
            return go(4);
        folder();
        return enter(3);
    case 3: { // are the file and its two icons there
        const auto entry = [&](s32 i) { return dw(0x2C) + 0x40 * u32(i); };
        const s32 n = dv(0x34);
        put(0x80, 0);
        for (u32 file = 0; file < 2; file++)
            for (s32 i = 0; i < n; i++)
                if (out(0x22B120, {rq(0x38 + 12 * file), entry(i) + 0x20}) == 0) {
                    put(0x80, dw(0x80) | 1u << file);
                    break;
                }
        for (s32 i = 0; dw(0x80) == 3 && i < n; i++) {
            if (out(0x22B120, {rq(8), entry(i) + 0x20}) != 0)
                continue;
            put(0x68, 1);
            const u32 bytes = out.word(entry(i) + 0x10);
            if (rq(0) == 0 ? rq(0x18) != bytes : rq(0x18) < bytes)
                put(0x6C, 1);
            copy(ram, d + 0x90, entry(i), 0x10);
            if (dw(0x8C) != 0) {
                put(0x8C, 0);
                copy(ram, d + 0xA0, d + 0x90, 0x10);
            }
            if (out(0x22DE18, {d + 0x90, d + 0xA0, 0x10}) != 0)
                put(0x70, 1);
            break;
        }
        put(0x74, dw(0x68) == 0);
        [[fallthrough]];
    }
    case 4:
        put(0x88, 0);
        go(0);
        out(0x22DA40, {d});
        return;
    case 5: case 8: // open, to read or to write
        if (wait == -1) {
            put(0x78, 1);
            out(0x22DB08, {d});
        } else if (wait == 1) {
            go(end < 0 ? 1 : state + 1);
        }
        return;
    case 6: case 9:
        if (wait == -1)
            out(state == 6 ? 0x22DB90 : 0x22DBD8, {d});
        else if (wait == 1)
            go((state == 6 ? end <= dv(0x20) : end == dv(0x20)) ? state + 1 : 1);
        return;
    case 7: case 10: case 11: case 14: // close, delete, go into a folder
        if (wait == -1) {
            if (state == 11)
                put(0x78, 1);
            out(state == 11 ? 0x22DC20 : state == 14 ? 0x22DD50 : 0x22DB50, {d});
        } else if (wait == 1) {
            if (end != 0)
                return go(1);
            go(dw(0x10));
            if (state != 14)
                put(0x78, 0);
        }
        return;
    case 12: case 13: // format, take the format away
        if (wait == -1)
            out(state == 12 ? 0x22DD98 : 0x22DDD8, {d});
        else if (wait == 1)
            go(end != 0 ? 1 : dw(0x10));
        return;
    case 15: // the replays there are
        if (wait == -1) {
            put(0x78, 1);
            put(0x5C, 0);
            out(0x22B3C0, {kPath, kSlash, rq(4), kSlash, rq(8), 0});
            out(0x22DC68, {d, kPath, 0, rq(0x28), rq(0x24)});
        } else if (wait == 1) {
            go(1);
            if (end >= 0) {
                out.set(q + 0x2C, u32(end));
                go(dw(0x10));
                put(0x78, 0);
            }
        }
        return;
    case 16: // save: format or make the folder first
        put(0x5C, 0);
        if (kind == 4)
            return go(17);
        if (kind == 7) {
            out(0x22D0F8, {d, 17});
            return;
        }
        if (kind != 1 && kind != 2)
            return go(1);
        folder();
        return enter(0x16);
    case 17:
        if (wait == -1) {
            folder();
            out(0x22DCF8, {d, kPath});
        } else if (wait == 1) {
            if (end != 0)
                return go(1);
            folder();
            enter(18);
        }
        return;
    case 18:
        put(0x7C, 0);
        return go(19);
    case 19: case 20: { // the icons
        if (state == 19)
            go(20);
        const u32 file = dw(0x7C), row = q + 0x30 + 12 * file;
        if (file == 0) { // the first has the title and the names of the icon's three files
            const u32 sys = icons[rq(0x30)];
            out(0x22B1C0, {sys + 0xC0, rq(0xC)});
            wr16(ram, sys + 6, u16(rq(0x10)));
            for (u32 k : {0x104u, 0x144u, 0x184u})
                out(0x22B1C0, {sys + k, rq(0x44)});
        }
        out(0x22D0C0, {d, out.word(row + 8), 0x203, icons[out.word(row)], out.word(row + 4), 0x15});
        return;
    }
    case 21:
        put(0x7C, dw(0x7C) + 1);
        return go(dv(0x7C) < 2 ? 19 : 22);
    case 22:
        if (rq(0) == 0)
            out(0x22D108, {out.word(kBuffer)});
        out(0x22D0C0, {d, rq(8), 0x203, rq(0x14), rq(0x18), 0x17});
        return;
    case 23:
        if (rq(0) == 0)
            put(0x8C, 1);
        return go(2);
    case 24: // load
        put(0x5C, 0);
        if (kind != 1 && kind != 2)
            return go(1);
        folder();
        return enter(25);
    case 25:
        out(0x22D0A0, {d, rq(8), 1, rq(0x14), rq(0x18), 26});
        return;
    case 26:
        if (rq(0) == 0)
            put(out(0x22D5C0, {out.word(kBuffer)}) == 0 ? 0x78 : 0x8C, 1);
        return go(1);
    case 27: // delete a folder: what it holds, then itself
        if (wait == -1) {
            put(0x5C, 0);
            out(0x22B3C0, {kPath, kSlash, rq(4), kAll, 0});
            out(0x22DC68, {d, kPath, 0, 0x310, out.word(kBuffer)});
        } else if (wait == 1) {
            if (end < 0)
                return go(1);
            folder();
            enter(28);
        }
        return;
    case 28:
        for (; dw(0x34) != 0; put(0x34, dw(0x34) - 1)) {
            out(0x22B3C0, {kPath, dw(0x2C) + (dw(0x34) - 1) * 0x40 + 0x20, 0});
            if (out(0x22B120, {kDot, kPath}) != 0 && out(0x22B120, {kDots, kPath}) != 0) {
                out(0x22D0E0, {d, kPath, 28});
                put(0x34, dw(0x34) - 1);
                return;
            }
        }
        out(0x22B3C0, {kPath, kSlash, 0});
        return enter(29);
    case 29:
        folder();
        out(0x22D0E0, {d, kPath, 1});
        return;
    case 30:
        out(0x22B3C0, {kPath, kSlash, rq(4), kSlash, rq(8), 0});
        out(0x22D0E0, {d, kPath, 1});
        return;
    default: return;
    }
}

// --- the message box ---

void notice_text(std::span<u8> ram, StepCall call, u32 box, u32 id) {
    const Out out{ram, call};
    if (id == out.word(box))
        return;
    const u32 row = 0x31F4B0 + 8 * id;
    out.set(box, id);
    const u32 y = rd16(ram, row), kind = rd16(ram, row + 2), colour = out.word(row + 4);
    out.set(box + 0x14, 8);
    out.set(box + 0xC, kind);
    out.set(box + 0x34, y);
    out(0x1ECFE0, {box, out(0x205CE8, {0x5F}), id});
    out(0x1ED058, {box, colour});
}

u32 notice_line(std::span<u8> ram, StepCall call, u32 to, u32 from, u32 last, u32 sp) {
    const Out out{ram, call};
    for (;;) {
        const u8 c = ram[from++];
        if (c == 0 || c == 5 || c == 10) {
            ram[to] = 0;
            out.set(last, c != 10);
            return from;
        }
        if (c == '%') { // %d the blocks a save takes
            const u8 what = ram[from++];
            out(0x2A2A00, {sp, what == 'd' ? 0x356850u : 0x356858u, what == 'd' ? out.word(kCardRequest + 0x1C) : what});
            to = out(0x22B1C0, {to, sp});
            continue;
        }
        const bool two = out(0x1EC678, {c}) != 0;
        ram[to++] = c;
        if (two)
            ram[to++] = ram[from++];
    }
}

void notice_lines(std::span<u8> ram, StepCall call, u32 box, u32 file, u32 id, u32 sp) {
    const Out out{ram, call};
    u32 from = out(0x257D48, {id, file}), n = 0;
    out.set(sp, 0);
    if (id != 0)
        do
            from = out(0x1ECE90, {box + 0x58 + 0x100 * n++, from, sp});
        while (out.word(sp) == 0);
    out.set(box + 4, n);
}

void notice_goes_to(std::span<u8> ram, u32 frame, const u32* a) {
    const auto w = [&](u32 k) { return rd32(ram, frame + k); };
    const u32 now[5] = {w(0), w(4), w(8), w(0xC), w(0x10)};
    for (u32 k = 0; k < 4; k++) {
        wr32(ram, frame + 0x18 + 4 * k, a[k]);
        wr32(ram, frame + 0x28 + 4 * k, now[k]);
    }
    wr32(ram, frame + 0x38, a[4]);
    wr32(ram, frame + 0x3C, now[4]);
}

void notice_size(std::span<u8> ram, StepCall call, u32 box, u32 colour) {
    const Out out{ram, call};
    u32 lines = out.word(box + 4);
    s32 wide = 0;
    for (u32 i = 0; i < lines; i++)
        wide = std::max(wide, s32(out(0x22C2B0, {6, box + 0x58 + 0x100 * i})));
    if (const u32 kind = out.word(box + 0xC); kind != 0)
        lines += kind == 1 ? 1 : 3;
    if (lines == 0) // it closes to its middle
        out(0x1ECD38, {box + 0x18, 0x140, out.word(box + 0x1C) + u32(out.value(box + 0x24) / 2), 0, 0, colour});
    else
        out(0x1ECD38, {box + 0x18, u32(0x140 - ((wide + 0x18) >> 1)), out.word(box + 0x34), u32(wide) + 0x18, lines * 0x18 + 0x10, colour});
}

void notice_panel(std::span<u8> ram, StepCall call, const u32* a) {
    const Out out{ram, call};
    const u32 p = out(0x251088, {2}), at = p & 0x1FFFFFF; // the game writes past the cache
    const auto pair = [&](u32 k, u64 v) { wr64(ram, at + k, v); };
    pair(8, 0xEEEEE), pair(0x10, 0x51002);
    wr64(ram, at + 0x30, u64(s64(s32(a[5]))));
    wr16(ram, at + 0x40, u16((a[0] + 0x6C0) * 16)), wr16(ram, at + 0x42, u16((a[1] + 0x720) * 16));
    wr16(ram, at + 0x50, u16((a[0] + a[2] + 0x6C0) * 16)), wr16(ram, at + 0x52, u16((a[1] + a[3] + 0x720) * 16));
    out.set(at + 0x54, a[4] << 4), out.set(at + 0x44, a[4] << 4);
    pair(0, 0x51A3400000008001), pair(0x18, 0x48), pair(0x20, 0x44), pair(0x28, 0x43), pair(0x38, 1), pair(0x58, 5), pair(0x48, 5);
    out(0x2510A8, {p + 0x60, 2});
}

void notice_frame_draw(std::span<u8> ram, StepCall call, u32 frame) {
    const Out out{ram, call};
    const u32 part = out.word(frame + 0x14);
    const auto between = [&](u32 to, u32 from) { return u32((s32((to - from) * part) >> 8) + s32(from)); };
    for (u32 k = 0; k < 4; k++)
        out.set(frame + 4 * k, between(out.word(frame + 0x18 + 4 * k), out.word(frame + 0x28 + 4 * k)));
    const u32 to = out.word(frame + 0x38), from = out.word(frame + 0x3C);
    u32 colour = 0;
    for (u32 b = 0; b < 32; b += 8)
        colour |= (between(to >> b & 0xFF, from >> b & 0xFF) & 0xFF) << b;
    out.set(frame + 0x10, colour);
    if (out.word(frame + 8) != 0 && out.word(frame + 0xC) != 0)
        out(0x1ECBF8, {out.word(frame), out.word(frame + 4), out.word(frame + 8), out.word(frame + 0xC), 0xFFF1, colour});
}

void notice_draw(std::span<u8> ram, StepCall call, u32 box, u32 sp) {
    const Out out{ram, call};
    out.set(box + 0x2C, (8 - out.word(box + 0x14)) * 0x20);
    out(0x1ECD78, {box + 0x18});
    const u32 lines = out.word(box + 4);
    if (out.word(box + 0x14) != 0) // still opening
        return;
    const auto row = [&](u32 i) { return out.word(box + 0x1C) + i * 0x18 + 10; };
    for (u32 i = 0; i < lines; i++) {
        const u32 text = box + 0x58 + 0x100 * i;
        const u32 left = 0x140 - u32(s32(out(0x22C2B0, {6, text})) >> 1);
        out(0x22BAF8, {0x30FAD8, 6, 0xFFF1, left, row(i), 7, text});
    }
    const u32 kind = out.word(box + 0xC);
    const u32 word0 = sp + 0x20, word1 = sp + 0x40, whole = sp + 0x60, last = sp + 0x160;
    if (kind == 1) { // YES and NO
        const bool no = out.word(box + 0x10) == 0;
        const u32 between = no ? 0x356868 : 0x356860, first = no ? 0xB : 6, second = no ? 6 : 0xB;
        out.set(last, 0);
        const u32 file = out(0x205CE8, {0x61});
        for (u32 i = 0; i < 2; i++)
            out(0x1ECE90, {word0 + 0x20 * i, out(0x257D48, {i, file}), last});
        out(0x2A2A00, {whole, 0x356870, word0, between, word1});
        const u32 left = 0x140 - u32(s32(out(0x22C2B0, {6, whole}) + 0x18) >> 1);
        out.set(sp, between), out.set(sp + 8, second), out.set(sp + 0x10, word1); // the arguments past the eighth
        out(0x22BAF8, {0x30FAE8, left, row(lines), 6, 0xFFF1, first, word0, 0});
    } else if (kind != 0) { // one of three
        out.set(sp + 0x164, 0);
        const u32 file = out(0x205CE8, {0x60});
        for (u32 i = 0; i < 3; i++) {
            out(0x1ECE90, {word0, out(0x257D48, {i + 8, file}), sp + 0x164});
            const u32 y = row(lines + i);
            const bool here = out.word(box + 0x10) == i;
            if (here)
                out(0x22BAF8, {0x30FB00, 0xD2, y, 6, 0xFFF1, 0});
            out(0x22BAF8, {0x30FB10, 0xF0, y, 6, 0xFFF1, here ? 6u : 0xBu, word0});
        }
    }
}

u32 notice_answer(std::span<u8> ram, StepCall call, u32 box, u32 pressed, u32 held) {
    const Out out{ram, call};
    if (out.word(box + 0x14) != 0)
        return 0;
    const u32 now = out.word(box + 0x10);
    if ((pressed & 0x8F0) != 0) {
        out(0x2248A0, {now != 0 ? 8u : 0x1Eu, 0, 0x100});
        return 1;
    }
    const u32 to = (held & 0x2000) != 0 ? 0 : (held & 0x8000) != 0 ? 1 : now;
    if (to != now) {
        out(0x2248A0, {0xB, 0, 0x100});
        out.set(box + 0x10, to);
    }
    return 0;
}

u32 notice_answer_of_three(std::span<u8> ram, StepCall call, u32 box, u32 pressed) {
    const Out out{ram, call};
    if (out.word(box + 0x14) != 0)
        return 0;
    if ((pressed & 0x8F0) != 0) {
        out(0x2248A0, {8, 0, 0x100});
        return 1;
    }
    const u32 now = out.word(box + 0x10);
    const u32 to = out(0x22B4A8, {0, now - ((pressed & 0x1000) != 0) + (pressed >> 14 & 1), 2});
    if (to != now) {
        out(0x2248A0, {0xB, 0, 0x100});
        out.set(box + 0x10, to);
    }
    return 0;
}

// --- the replays' names ---

u32 bcd_value(u32 v) {
    u32 value = 0;
    for (u32 unit = 1; v != 0; v >>= 4, unit *= 10)
        value += (v & 15) * unit;
    return value;
}

u32 replay_mode_index(std::span<u8> ram, u32 mode) {
    u32 i = 0;
    while (i < 6 && rd32(ram, kModes + 4 * i) != mode)
        i++;
    return i;
}

u32 replay_key_digit(std::span<u8> ram, u32 c) {
    u32 i = 0;
    while (i < 0x5C && s8(ram[kAlphabet + i]) != s8(u8(c)))
        i++;
    return i;
}

void replay_key_write(std::span<u8> ram, u32 to, u64 key) {
    for (u32 i = 0; i < 8; i++) {
        const u64 base = i == 0 ? 0x5B : 0x5C;
        ram[to + i] = ram[kAlphabet + u8(key % base)];
        key /= base;
    }
    ram[to + 8] = 0;
}

u64 replay_key_read(std::span<u8> ram, u32 from) {
    u64 key = 0, unit = 1;
    for (u32 i = 0; i < 8; i++) {
        key += replay_key_digit(ram, ram[from + i]) * unit;
        unit *= i == 0 ? 0x5B : 0x5C;
    }
    return key;
}

void replay_stamp(std::span<u8> ram, StepCall call, u32 header, u32 prefix, u32 sp) {
    const Out out{ram, call};
    copy(ram, sp, out(0x222940), 8);
    out(kLocalClock, {sp});
    for (const auto& [to, from] : {std::pair<u32, u32>{1, 1}, {2, 2}, {3, 3}, {4, 5}, {5, 6}})
        ram[header + to] = ram[sp + from];
    wr16(ram, header + 6, ram[sp + 7]);
    u64 key = rd64(ram, kKey);
    const auto put = [&](u32 bit, u32 bits, u32 v) {
        const u64 mask = ((u64(1) << bits) - 1) << bit;
        key = (key & ~mask) | (u64(v) << bit & mask);
    };
    put(45, 6, bcd_value(ram[header + 1]));
    put(39, 6, bcd_value(ram[header + 2]));
    put(35, 4, bcd_value(ram[header + 3] % 12));
    put(23, 5, bcd_value(ram[header + 4]));
    put(28, 4, bcd_value(ram[header + 5]));
    put(32, 3, bcd_value(rd16(ram, header + 6)));
    put(20, 3, replay_mode_index(ram, ram[header + 0x11]));
    put(19, 1, ram[header + 0x10]);
    put(0, 5, ram[header + 0x12]);
    put(5, 7, ram[header + 0x13]);
    put(12, 7, ram[header + 0x14]);
    wr64(ram, kKey, key);
    replay_key_write(ram, out(0x22B1C0, {header + 0x20, prefix}), key);
}

u32 replay_entry_read(std::span<u8> ram, StepCall call, u32 entry, u32 prefix) {
    const Out out{ram, call};
    u32 name = entry + 0x20;
    for (; ram[prefix] != 0; prefix++)
        if (s8(ram[prefix]) != s32(ram[name++]))
            return 0;
    if (ram[name] == 'T') // Tekken-4, TechNN
        return 0;
    const u64 key = replay_key_read(ram, name);
    wr64(ram, kKey, key);
    ram[entry + 0x11] = u8(out.word(kModes + 4 * u32(key >> 20 & 7)));
    ram[entry + 0x10] = u8(key >> 19 & 1);
    ram[entry + 0x12] = u8(key & 0x1F);
    ram[entry + 0x13] = u8(key >> 5 & 0x7F);
    ram[entry + 0x14] = u8(key >> 12 & 0x7F);
    for (u32 k = 1; k < 6; k++)
        ram[entry + k] = u8(out(0x22AFD0, {ram[entry + k]}));
    wr16(ram, entry + 6, u16(out(0x22AFD0, {rd16(ram, entry + 6)})));
    return 1;
}

u32 replay_entries_keep(std::span<u8> ram, StepCall call, u32 n, u32 entries, u32 prefix) {
    const Out out{ram, call};
    u32 to = entries, kept = 0;
    for (u32 from = entries; s32(n) > 0; n--, from += 0x40) {
        if (out(0x1EE0A0, {from, prefix}) == 0)
            continue;
        if (from != to)
            copy(ram, to, from, 0x40);
        kept++;
        to += 0x40;
    }
    return kept;
}

// --- a replay ---
// 0x357DC0 is its header (0x2C4 bytes: +0 mark, +4 bytes, +8 rounds, +0xC where each round starts). A round is 0x70
// bytes, then the two players' buttons (a count and an address at +0x50 and +0x54, 0x10 a player), then the events
// (+0x68, +0x6C, 8 bytes each). Round 0 is the one played.

void replay_unpack(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 file = out(0x205CE8, {kReplayFile});
    copy(ram, kHeader, file, kHeaderBytes);
    out(0x19AC20);
    for (s32 i = out.value(kHeader + 8) - 1; i >= 0; i--) {
        u32 from = file + out.word(kHeader + 0xC + 4 * u32(i));
        const u32 round = out.word(kRounds) + 0x70 * u32(i + 1);
        copy(ram, round, from, 0x70);
        from += 0x70;
        for (u32 who = 0; who < 2; who++)
            out.set(round + 0x54 + 16 * who, out.word(kWords) + u32(i + 1) * 0xB9A0 + who * 0x5CD0);
        for (u32 who = 0; who < 2; who++)
            for (s32 k = 0; k < out.value(round + 0x50 + 16 * who); k++, from += 4)
                out.set(out.word(round + 0x54 + 16 * who) + 4 * u32(k), out.word(from));
        for (s32 k = 0; k < out.value(round + 0x68); k++, from += 8)
            wr64(ram, out.word(round + 0x6C) + 8 * u32(k), rd64(ram, from));
    }
    out(0x19AC20);
}

u32 replay_load(std::span<u8> ram, StepCall call, u32 name, u32 port) {
    const Out out{ram, call};
    constexpr u32 kAsked = 0x3577A4, kSettings = 0x2A8BF8;
    if (out.word(kAsked) == 0) {
        out(0x19BE08, {0, 0});
        out.set(kAsked, 1);
        out(0x231DE0, {out(0x205CE8, {kReplayFile}), 0x76F64, name, port});
        return 0;
    }
    if (out(0x231730) != 0)
        return 0;
    if (out(0x231740) == 1) {
        out(0x19CD20, {name});
        for (u32 who = 0; who < 2; who++) {
            const u32 f = out.word(0x2A9420 + 4 * who);
            for (const auto& [to, from] : {std::pair<u32, u32>{0x40, 0x357F78}, {0x42, 0x357F7C}, {0x48, 0x357F80}})
                wr16(ram, f + to, rd16(ram, from + 2 * who));
        }
        for (const auto& [to, from] : {std::pair<u32, u32>{0x2A8C10, 0x357E34}, {0x2A8C11, 0x357E35}, {0x2A8C0D, 0x357E31}, {0x2A8C0E, 0x357E32}, {0x2A8C1F, 0x357E43}, {0x2A8C20, 0x357E44}, {0x2A8C21, 0x357E45}})
            ram[to] = ram[from];
        ram[0x2A8C0F] = 1;
        out.set(0x2A8C28, out.word(0x357E4C)), out.set(0x2A8C2C, out.word(0x357E50));
        const u32 mode = out.word(0x357E1C);
        out.set(kSettings, mode);
        if (mode == 6 || mode == 4) { // the team's, the survival's block
            copy(ram, 0x2A8C3C, 0x357E60, mode == 6 ? 0xF4 : 0x110);
            if (mode == 6)
                out(0x1DE750, {out.word(0x2A8C48)}), out(0x1DE740);
        } else {
            out(0x1DE750, {out.word(0x357E14)});
            out(0x197AC8, {out.word(0x357E10)});
            out(0x1DE740);
        }
        out(0x19AD18);
        out(0x19B908, {1});
    }
    out.set(kAsked, 0);
    return 1;
}

u32 replay_save(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kWanted = 0x357794, kReady = 0x357798, kPort = 0x35779C;
    if (out.word(kWanted) == 0 || out.word(kReady) == 0)
        return 0;
    const u32 file = out(0x205CE8, {kReplayFile});
    copy(ram, sp, out(0x222940), 8);
    if (ram[sp] == 0) {
        out(kLocalClock, {sp});
        out(0x2A2A00, {kHeader + 0x30, 0x309F40, ram[sp + 7], ram[sp + 6], ram[sp + 5], ram[sp + 3], ram[sp + 2]});
    } else {
        out(0x2A2A00, {kHeader + 0x30, 0x309F60});
    }
    out.set(kHeader, 0x13154EA);
    u32 n = 0;
    for (u32 i = 1; i < 10; i++)
        n += rd16(ram, out.word(kRounds) + 0x70 * i) != 0;
    out.set(kHeader + 8, n);
    copy(ram, file, kHeader, kHeaderBytes);
    u32 to = file + kHeaderBytes;
    for (u32 i = 0; i < n; i++) {
        out.set(file + 0xC + 4 * i, to - file);
        const u32 round = out.word(kRounds) + 0x70 * (i + 1);
        copy(ram, to, round, 0x70);
        to += 0x70;
        for (u32 who = 0; who < 2; who++)
            for (u32 k = 0; k < out.word(round + 0x50 + 16 * who); k++, to += 4)
                out.set(to, out.word(out.word(round + 0x54 + 16 * who) + 4 * k));
        for (u32 k = 0; k < out.word(round + 0x68); k++, to += 8)
            wr64(ram, to, rd64(ram, out.word(round + 0x6C) + 8 * k));
    }
    const u32 bytes = (to - file + 0x3F) & ~0x3Fu;
    out.set(file + 4, bytes);
    const u32 mark = sp + 0x10; // the replay's entry, for its name
    ram[mark + 0x10] = out.word(kHeader + 0x1C4) == 0;
    ram[mark + 0x11] = ram[kHeader + 0x5C];
    ram[mark + 0x12] = ram[kHeader + 0x1C8];
    ram[mark + 0x13] = ram[kHeader + 0x1C0];
    ram[mark + 0x14] = ram[kHeader + 0x1C2];
    out(0x231D08, {file, bytes, mark, out.word(kPort)});
    out.set(kReady, 0);
    out.set(kWanted, 0);
    out(0x19AC20);
    return 1;
}

void replay_round(std::span<u8> ram, u32 round) {
    round = std::min(round, 9u);
    const u32 words = rd32(ram, kWords), rounds = rd32(ram, kRounds), events = rd32(ram, kEvents);
    copy(ram, rounds, rounds + 0x70 * round, 0x70);
    copy(ram, words, words + 0xB9A0 * round, 0xB9A0);
    copy(ram, events, events + 0x400 * round, 0x400);
    for (u32 who = 0; who < 2; who++)
        wr32(ram, rounds + 0x54 + 16 * who, words + 0x5CD0 * who);
    wr32(ram, rounds + 0x6C, events);
}

void replay_seed(std::span<u8> ram, StepCall call) {
    Out{ram, call}(0x1A7278, {rd16(ram, rd32(ram, kRounds) + 4)});
}

// The round's inputs from their first entry, and the stage's breakables as the replay kept them.
void replay_round_begin(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 things = out(0x20CAB8, {2});
    replay_seed(ram, call);
    for (u32 who = 0; who < 2; who++) {
        const u32 inputs = rd32(ram, rd32(ram, kFighters + 4 * who) + 0xD80);
        wr32(ram, inputs, 0);
        wr32(ram, inputs + 4, 0);
        wr32(ram, kInputLists + 4 * who, rd32(ram, inputs + 0xC));
    }
    if (things == 0 || rd32(ram, 0x2A8BF8) == 7 || out(0x19AA98) == 0)
        return;
    const s32 count = s32(rd32(ram, things + 0x50));
    for (s32 i = 0; i < count; i++) {
        const u32 thing = rd32(ram, things + 0x54) + 0x70 * u32(i), round = rd32(ram, kRounds);
        for (s32 k = 0; k < s32(rd32(ram, round + 0x68)); k++) {
            const u32 event = rd32(ram, round + 0x6C) + 8 * u32(k), to = rd32(ram, thing + 0x6C);
            if (rd32(ram, event) != rd32(ram, thing + 0x60))
                continue;
            wr32(ram, to + 0x10, rd32(ram, event + 4));
            copy(ram, to, 0x309F30, 16);
        }
    }
}

// The entry of a fighter's inputs for this frame: each lasts as many frames as its third byte says, and its fourth
// is how many presses it adds to the fighter's count.
u32 replay_input(std::span<u8> ram, StepCall call, u32 fighter) {
    constexpr u32 kOver = 0x2AC860, kNoInput = 0x356090;
    const Out out{ram, call};
    const u32 at = rd32(ram, fighter + 0xD80), list = rd32(ram, at + 0xC), entry = list + 4 * rd32(ram, at + 4);
    const bool counted = out(0x1AA0E0) != 0;
    if (counted && rd32(ram, 0x35601C) <= 30)
        return entry;
    if (rd32(ram, kOver) != 0)
        return kNoInput;
    if (counted)
        for (u32 k = 0x276; k > 0x273; k--)
            ram[fighter + k] = ram[fighter + k - 1];
    const u32 frames = rd32(ram, at) + 1;
    wr32(ram, at, frames);
    if (ram[entry + 2] != frames)
        return entry;
    const u32 next = rd32(ram, at + 4) + 1;
    wr32(ram, at, 0);
    wr32(ram, at + 4, next);
    if (next >= rd32(ram, at + 8))
        wr32(ram, kOver, 1);
    else if (counted)
        ram[fighter + 0x273] = u8(ram[fighter + 0x273] + ram[list + 4 * next + 3]);
    return entry;
}

// A film's fights take their seeds in turn from a ring of 31.
void replay_ring_next(std::span<u8> ram, StepCall call) {
    const s32 n = s32(rd32(ram, 0x3577B8));
    const u32 k = u32(n % 31);
    Out{ram, call}(0x20E0E0, {rd32(ram, 0x357F8C + 4 * k)});
    wr32(ram, 0x3577B8, u32(n) + 1);
    wr32(ram, 0x3569D8, rd32(ram, 0x358008 + 4 * k));
}

void replay_go(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x19AAE8, {1});
    out(0x1DD7F8, {out.word(0x2A8BF8), 0});
    out(0x1BB6C0, {0});
    ram[0x2A8BFC] = 0;
    ram[0x2A8C06] = 1;
}

} // namespace t4r::fight
