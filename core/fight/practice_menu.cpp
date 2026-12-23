// Practice's page of settings (J8.8), ported from docs/specs/practice.md §1.

#include "fight/practice_menu.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kAsk[2] = {0x356160, 0x356164};         // a question is open: save, leave
constexpr u32 kAskShown[2] = {0x26D4F0, 0x26D500};    // the page's copies of that, and of its answer
constexpr u32 kAnswerShown[2] = {0x26D4E8, 0x26D4F8};
constexpr u32 kUp = 0x1000, kDown = 0x4000, kLeft = 0x8000, kRight = 0x2000, kButtons = 0xF0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const { return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0); }
};

// What each line of a page does. The pages: the recorded moves, the dummy's stance, the computer's.
enum Line { kPage, kAgain, kBack, kMoves, kActs, kLevel, kHits, kLoop, kCounter, kKeys, kSave, kLeave, kNone };
constexpr Line kLines[3][10] = {
    {kPage, kAgain, kBack, kMoves, kHits, kLoop, kCounter, kKeys, kSave, kLeave},
    {kPage, kAgain, kBack, kActs, kCounter, kKeys, kSave, kLeave, kNone, kNone},
    {kPage, kAgain, kBack, kLevel, kHits, kCounter, kKeys, kSave, kLeave, kNone},
};
constexpr s32 kCount[3] = {10, 8, 9};

} // namespace

void practice_menu(std::span<u8> ram, StepCall call, u32 opened) {
    const Out out{ram, call};
    const u32 shown = out(0x201A88, {0x6B}), set = out(0x1AC2C8);
    const u32 row_at = set + 0x288, answer = set + 0x28C, page_at = set + 0x280;
    s32 row = s32(rd32(ram, row_at));
    if (opened == 1) {
        wr32(ram, answer, 0);
        out(0x26D610, {u32(row) & 0xFF});
        for (u32 k = 0; k < 2; k++)
            wr32(ram, kAsk[k], 0);
        for (u32 k : {1u, 0u}) {
            out(kAskShown[k], {0});
            out(kAnswerShown[k], {0});
        }
    }
    if (shown == 0)
        return;
    const u32 one = rd32(ram, 0x2A9420), two = rd32(ram, 0x2A9424);
    const bool second = ram[one + 0x19D] != 0;
    const u32 self = second ? two : one, dummy = second ? one : two;
    const u32 pressed = rd32(ram, 0x356028 + 4 * second), keys = pressed | rd32(ram, 0x356030 + 4 * second); // and what repeats
    const auto sound = [&](u32 id) { out(0x2248A0, {id, 0, 0x100}); };
    const bool sideways = (keys & (kLeft | kRight)) != 0;
    // One step along a value, left first, that comes round.
    const auto step = [&](u32 at, s32 most, bool heard) {
        s32 v = s32(rd32(ram, at));
        v += (keys & kLeft) != 0 ? -1 : (keys & kRight) != 0 ? 1 : 0;
        if (heard && sideways)
            sound(8);
        v = v < 0 ? v + most : v >= most ? v - most : v;
        wr32(ram, at, u32(v));
        return v;
    };
    const auto close = [&](u32 k, bool answer_too = true) { // a question that isn't on this line
        wr32(ram, kAsk[k], 0);
        out(kAskShown[k], {0});
        if (answer_too)
            out(kAnswerShown[k], {0});
    };
    out(0x22BAF8, {0x356168, 6});

    s32 page = s32(rd32(ram, page_at));
    if (row == 0 && sideways) {
        if (page == 0) {
            wr32(ram, set + 0x2D4, rd32(ram, set + 0x2D0));
            out(0x19B710, {10});
        }
        step(page_at, 3, false);
        sound(0xB);
        out(0x26D5F0, {1});
        wr16(ram, set + 0x2B2, 0);
        wr32(ram, set + 0x2A8, 0);
        wr32(ram, set + 0x2B4, 0);
        out(0x19BE08, {0, 0});
        out(0x1AA0D0, {0});
        out(0x1AA0F0, {0});
        page = s32(rd32(ram, page_at));
        if (page == 0) {
            wr32(ram, set + 0x2D0, rd32(ram, set + 0x2D4));
            out(0x19BAC8, {10});
        } else if (page == 1) {
            wr32(ram, set + 0x2D0, 11);
            out(0x1AC228, {dummy, rd32(ram, set + 0x2D8)});
        } else if (page == 2) {
            wr32(ram, set + 0x2B4, 1);
            wr32(ram, set + 0x2D0, 13);
        }
        page = s32(rd32(ram, page_at));
    }

    const bool known = page >= 0 && page < 3;
    const s32 lines = known ? kCount[page] : 0;
    if (known && opened != 0 && row == lines - 1)
        row = 0;
    // The two questions: left for yes, right for no.
    const auto ask = [&](u32 k) {
        if (rd32(ram, kAsk[k]) == 0) {
            if ((pressed & kButtons) != 0) {
                if (page != 0)
                    wr32(ram, answer, 0);
                wr32(ram, kAsk[k], 1);
                out(kAskShown[k], {1});
                sound(0xB);
            }
            return;
        }
        const auto turn = [&](u32 key, u32 to) {
            if ((pressed & key) != 0 && rd32(ram, answer) == (to ^ 1)) {
                wr32(ram, answer, to);
                out(kAnswerShown[k], {to});
                sound(0xB);
            }
        };
        turn(kRight, 0);
        turn(kLeft, 1);
        if ((pressed & kButtons) == 0)
            return;
        wr32(ram, kAsk[k], 0);
        out(kAskShown[k], {0});
        if (rd32(ram, answer) == 0)
            return sound(0xB);
        sound(8);
        if (k == 0)
            out(0x1DD7F8, {7, 1u << (rd16(ram, self + 0x3E) & 31)});
        else
            out(0x1DDE98);
    };
    const auto flip = [&](u32 at) { wr32(ram, at, rd32(ram, at) ^ 1); };
    switch (known && row >= 0 && row < 10 ? kLines[page][row] : kNone) {
    case kPage: close(1); break;
    case kAgain:
        if ((pressed & kButtons) != 0) {
            sound(8);
            out(0x1A8FF0, {2});
        }
        break;
    case kBack:
        if ((pressed & kButtons) != 0) {
            const u32 who = page == 2 ? dummy : self;
            sound(8);
            out(0x1AA758);
            out(0x24A690, {u32(s32(s16(rd16(ram, who + 0x3C)))), 0});
            out(0x1A9008, {1, rd16(ram, who + 0x3E)});
        }
        break;
    case kMoves: step(set + 0x2D0, 11, true); break;
    case kLevel: step(set + 0x2C8, 3, true); break;
    case kActs:
        step(set + 0x2D8, 5, false);
        if (sideways) {
            out(0x1AC228, {dummy, rd32(ram, set + 0x2D8)});
            sound(8);
        }
        break;
    case kHits:
        if (sideways) {
            sound(8);
            flip(set + 0x29C);
        }
        break;
    case kLoop:
        if (sideways) {
            sound(8);
            wr16(ram, set + 0x2B0, 0);
            flip(set + 0x2A0);
            out(0x19BE08, {0, 1});
        }
        break;
    case kCounter:
        if (step(set + 0x294, 3, true) != 1)
            out(0x1AA9F0);
        break;
    case kKeys:
        close(0);
        if (sideways) {
            sound(8);
            flip(set + 0x298);
        }
        break;
    case kSave:
        close(1);
        ask(0);
        break;
    case kLeave:
        close(0);
        ask(1);
        break;
    case kNone: break;
    }

    if ((keys & kUp) != 0) {
        if (--row < 0)
            row += lines;
    } else if ((keys & kDown) != 0) {
        if (++row >= lines)
            row -= lines;
    }
    out(0x26D610, {u32(row) & 0xFF});
    if ((keys & (kUp | kDown)) != 0) {
        wr32(ram, answer, 0);
        sound(0xB);
    }
    wr32(ram, row_at, u32(row));
}

void practice_dummy_acts(std::span<u8> ram, StepCall call, u32 who, u32 what) {
    constexpr u32 kActs2[5][2] = {{0, 3}, {1, 2}, {1, 5}, {2, 5}, {3, 7}};
    if (what < 5)
        Out{ram, call}(0x1D36B8, {who, kActs2[what][0], kActs2[what][1]});
}

namespace {

constexpr u32 kPads = 0x3577BC, kRecords = 0x3577C0, kMarks = 0x3577C4; // each side's buttons, their records, 0x400 bytes more
constexpr u32 kSetPads = 0xB9A0, kSidePads = 0x5CD0, kSetRecord = 0x70, kSetMarks = 0x400;

// `marks_from`: keeping a set copies the marks of the last one, not of the first (the original's slip; it only ever keeps the last).
void copy_set(std::span<u8> ram, u32 to, u32 from, u32 marks_from) {
    const u32 pads = rd32(ram, kPads), records = rd32(ram, kRecords), marks = rd32(ram, kMarks);
    const auto copy = [&](u32 base, u32 size, u32 set) {
        for (u32 k = 0; k < size; k += 4)
            wr32(ram, base + to * size + k, rd32(ram, base + set * size + k));
    };
    copy(records, kSetRecord, from);
    copy(pads, kSetPads, from);
    copy(marks, kSetMarks, marks_from);
    for (u32 side = 0; side < 2; side++)
        wr32(ram, records + to * kSetRecord + 0x54 + 0x10 * side, pads + to * kSetPads + side * kSidePads);
    wr32(ram, records + to * kSetRecord + 0x6C, marks + to * kSetMarks);
}

} // namespace

void moves_keep(std::span<u8> ram, u32 to) { copy_set(ram, to > 9 ? 9 : to, 0, 9); }
void moves_bring(std::span<u8> ram, u32 from) { copy_set(ram, 0, from > 9 ? 9 : from, from > 9 ? 9 : from); }

void practice_moves_point(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 side = 0; side < 2; side++)
        for (u32 k = 0; k < 3; k++) {
            const u32 who = rd32(ram, 0x2A9420 + 4 * side), to = 0x2AF0C8 + 0x3C * side + 0x14 * k, move = 3 * rd16(ram, who + 0x3E) + k + 1;
            wr16(ram, to + 0xE, u16(out(0x19AB20, {who, move})));
            wr32(ram, to + 0x10, out(0x19AAF8, {who, move}));
        }
}

void practice_lines_clear(std::span<u8> ram, StepCall call) {
    for (u32 side = 0; side < 2; side++)
        for (u32 k = 0; k < 3; k++) {
            const u32 line = 0x2AEF78 + 0xA8 * side + 0x38 * k, name = 0x2AF150 + 0x48 * side + 0x18 * k;
            wr16(ram, line + 0x28, 0xFFFF);
            Out{ram, call}(0x22B1C0, {name, 0x30A3E8});
            for (u32 j = 0; j < 7; j++)
                wr32(ram, line + 0xC + 4 * j, name);
        }
}

u32 practice_moves_marked(ByteSpan ram) {
    u32 n = 0;
    for (u32 k = 0; k < 0xC0; k++)
        n += rd32(ram, 0x2AF2A0 + 4 * k) != 0;
    return n;
}

u32 practice_move_any(std::span<u8> ram, StepCall call, u32 sp) {
    u32 n = 0;
    for (u32 k = 0; k < 0xC0; k++)
        if (const u32 move = rd32(ram, 0x2AF2A0 + 4 * k); move != 0)
            wr32(ram, sp + 4 * n++, move);
    return n == 0 ? 0 : rd32(ram, sp + 4 * u32(s32(Out{ram, call}(0x2A2538)) % s32(n)));
}

bool practice_card_ask(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kDone = 0x2AF5BC, kOpen = 0x2AF5C0, kRuns = 0x2A8BFC;
    const auto player = [&] {
        const u32 one = rd32(ram, 0x2A9420);
        return ram[one + 0x19D] != 0 ? rd32(ram, 0x2A9424) : one;
    };
    if (out(0x1E2248) == 0 && rd32(ram, kDone) == 0) {
        if (rd16(ram, player() + 0x42) != 0x12) {
            wr32(ram, kOpen, 1);
            out(0x1A9050, {2});
            ram[kRuns] = 0;
        }
        wr32(ram, kDone, 1);
        out(0x26FDA0);
    }
    if (rd32(ram, kOpen) == 0)
        return false;
    if (out(0x26FDC0, {0}) != 0 && (rd32(ram, 0x356028 + 4 * rd16(ram, player() + 0x3E)) & 0x800) != 0) {
        out(0x2248A0, {8, 0, 0x100});
        wr32(ram, kOpen, 0);
        out(0x1E2258);
        ram[kRuns] = 1;
        out(0x1A8FF0, {1});
    }
    return true;
}

bool practice_fade_in(std::span<u8> ram, StepCall call) {
    if (rd32(ram, 0x3577F0) != 3 || s32(rd32(ram, 0x3577F4)) >= 1)
        return false;
    Out{ram, call}(0x250CD8, {8, 0, 0, 0});
    wr32(ram, 0x3577F0, 0);
    return true;
}

void command_from(std::span<u8> ram, StepCall call, u32 who, u32 state, s32 k) {
    const Out out{ram, call};
    u32 from;
    if (rd16(ram, state + 0x32) == 9) { // one that was recorded
        from = out(0x1AD538, {who, out(0x1AD528)});
    } else { // one of the character's list
        const u32 moves = rd32(ram, who + 0x54);
        from = rd32(ram, moves + 0x144) + 0x14 * rd16(ram, rd32(ram, moves + 0x13C) + 2 * u32(s16(rd16(ram, state + 0x28)) + k));
    }
    wr32(ram, 0x2AE600, rd16(ram, from + 0xE));
    wr32(ram, 0x2AE604, rd32(ram, from + 0x10));
    const u32 time[1] = {ee::from_int(rd16(ram, from + 2))};
    call(ram, 0x1AA120, nullptr, 0, time, 1);
    out(0x1AA140, {rd16(ram, from + 4)});
    out(0x1AA160, {rd16(ram, from)});
    out(0x1AA2D8, {rd16(ram, from + 6)});
    out(0x1AA2F8, {rd16(ram, from + 8)});
    out(0x1AA338, {rd16(ram, from + 10)});
    out(0x1AA328, {rd16(ram, from + 12)});
    out(0x19AD10, {who, 0x2AE5F8});
}

bool command_rest_empty(ByteSpan ram, u32 who) {
    const u32 command = rd32(ram, who + 0xD80);
    for (u32 k = rd32(ram, command + 4); k < rd32(ram, command + 8); k++)
        if (rd16(ram, rd32(ram, command + 0xC) + 4 * k) != 0)
            return false;
    return true;
}

// Hits in a row (0x2AF26C, at most 99). `by` hits, `on` is hit.
void practice_chain_count(std::span<u8> ram, StepCall call, u32 by, u32 on) {
    const Out out{ram, call};
    constexpr u32 kCountAt = 0x2AF26C, kFirst = 0x2AF270, kGoes = 0x2AF274;
    const auto half = [&](u32 a) { return s32(s16(rd16(ram, a))); };
    if (ram[by + 0x25F] != 0)
        wr32(ram, kFirst, half(by + 0x14C) > 0);
    const u32 move = rd32(ram, by + 0xC0), hit = rd32(ram, on + 0xC0);
    const bool air = (rd32(ram, move + 0x28) & 0x100000) != 0;
    const auto in = [&](std::initializer_list<u32> moves) {
        for (u32 m : moves)
            if (out(0x1A0250, {on, m}) == hit)
                return true;
        return false;
    };
    // Is `on` out of the chain?
    bool check_hit; // else by its move alone
    if (rd16(ram, by + 0x15C) == rd16(ram, move + 0x10) && !air)
        check_hit = true;
    else if (ram[by + 0x178] == 3 && ram[by + 0x25F] != 0)
        check_hit = true;
    else
        check_hit = ram[on + 0x279] != 0 && !air;
    bool over;
    if (check_hit && (rd32(ram, hit + 0x28) & 0x20000) == 0)
        over = true;
    else if (air)
        over = in({0x8007, 0x800A});
    else
        over = in({0x8001, 0x8002, 0x8004, 0x8009});
    if (over)
        wr32(ram, kGoes, 0);
    if (ram[by + 0x258] != 0)
        wr32(ram, kGoes, 1);
    const bool held = (ram[on + 0x257] != 0 || ram[on + 0x177] != 0) && ram[on + 0x279] == 0;
    s32 count = s32(rd32(ram, kCountAt));
    if (rd32(ram, kGoes) == 0 && !held) {
        const bool last = half(by + 0x14C) == 1 && half(on + 0x14C) == -1 && half(on + 0x29A) != 0;
        count = last ? count + 1 : 0;
    } else if ((half(on + 0x29A) != 0 || ram[on + 0x27A] != 0) && ram[on + 0x256] == 0) {
        if (half(on + 0x14C) >= 0) {
            count++;
        } else if (rd32(ram, kFirst) != 0) {
            wr32(ram, kFirst, 0);
            count++;
        } else if ((rd32(ram, hit + 0x28) & 0x1000000) != 0) {
            count++;
        }
    }
    wr32(ram, kCountAt, u32(count > 99 ? 99 : count));
}

void fighter_moves_use(std::span<u8> ram, u32 who, u32 moves) {
    constexpr u16 kTo[8] = {0xEBC, 0xEC0, 0xEAC, 0xEB0, 0xED4, 0xED8, 0xEE4, 0xEE8};
    for (u32 k : {0x54u, 0x58u, 0xB8u})
        wr32(ram, who + k, moves);
    for (u32 k = 0; k < 8; k++)
        wr32(ram, who + kTo[k], rd32(ram, moves + 0x17C + 4 * k));
}

void practice_page_row(std::span<u8> ram, u8 row) {
    constexpr u32 kPage = 0x2E0F60; // the page's drawing: +0xD it changed, +0xE the line, +0xF the one before
    const u8 was = ram[kPage + 0xE];
    ram[kPage + 0xD] = was != row;
    ram[kPage + 0xE] = row;
    ram[kPage + 0xF] = was;
}

} // namespace t4r::fight
