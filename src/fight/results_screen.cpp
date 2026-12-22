// The results pages (J8.5), ported from docs/specs/results_screen.md.

#include "fight/results_screen.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kGame = 0x2A8BF8, kPressed = 0x356028, kRepeat = 0x356030;
constexpr u32 kPack = 0x1E3410C; // the pages' layout file
constexpr u32 kFights = 0x1E33D40, kFightStride = 0x68;
constexpr u32 kFresh = 0x357604, kFill = 0x357608, kFrames = 0x35760C, kBlink = 0x357610, kPlace = 0x357618, kBlinks = 0x357BFC;
constexpr u32 kCode = 0x1E340EB, kCodeWho = 0x1E340FC;
constexpr u32 kTeam = 0x1D83E58, kTime = 0x1D84018, kWins = 0x1D84038;
constexpr u32 kCodeLine = 0x1CE5C30; // +0 the code shows, +4 there is one, +8 pad, +0xC blink, +0x10 letters

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 node(u32 id, u32 pack) const { return (*this)(0x2358F8, {pack, id}); }
    u32 node(u32 id) const { return node(id, rd32(ram, kPack)); }
    void show(u32 id, u32 on) const { wr16(ram, node(id) + 0x52, u16(on)); }
    void look(u32 id, u32 like, u32 pack) const { // one node takes another's picture
        const u32 to = node(id, pack), from = node(like, pack);
        (*this)(0x236848, {to, from});
    }
    void look(u32 id, u32 like) const { look(id, like, rd32(ram, kPack)); }
    void place(u32 id, u32 x) const { wr32(ram, node(id) + 0x40, x); }
};

s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
void add(std::span<u8> ram, u32 a, s32 v) { wr32(ram, a, rd32(ram, a) + u32(v)); }

} // namespace

s32 bits_read(std::span<u8> ram, u32 from, s32 at, s32 count, u32 error) {
    wr32(ram, error, count == 0);
    s32 value = 0;
    for (s32 k = at; k < at + count; k++)
        value = value << 1 | (ram[from + u32(k / 8)] >> (7 - k % 8) & 1);
    return value;
}

void bits_write(std::span<u8> ram, u32 to, s32 value, s32 at, s32 count) {
    u32 v = u32(value) << (u32(-count) & 31);
    for (s32 k = at; k < at + count; k++, v <<= 1) {
        const u32 p = to + u32(k / 8), bit = u32(7 - k % 8) & 31;
        wr8(ram, p, u8((ram[p] & ~(1u << bit)) | (v >> 31) << bit));
    }
}

u32 code_noise(std::span<u8> ram, StepCall call, u32 bits) {
    const F v = ee::int_to_f(s32(Out{ram, call}(0x2A2538))) / F::raw(0x4F000000);
    return u32(ee::to_int(v * ee::int_to_f(s32(1u << (bits & 31)) - 1)) + 1);
}

void code_pack(std::span<u8> ram, StepCall call, u32 to, u32 who, u32 value, bool wins) {
    const Out out{ram, call};
    const auto field = [&](u32 v, u32 at, u32 count) { out(0x1FF2E0, {to, v, at, count}); };
    const auto noise = [&] {
        const u32 v = out(0x20BC48, {5});
        field(v, 0, 5);
        field(v, 0x23, 5);
    };
    const u32 zero = out(0x20BC40), id = out(0x20BB50, {who});
    field(wins, 5, 2);
    field(wins, 0x17, 2);
    field(id, 7, 5);
    field(zero, 0xC, 1);
    if (wins)
        noise();
    field(value >> 15 & 31, 0xD, 5);
    field(value >> 10 & 31, 0x12, 5);
    field(value >> 5 & 31, 0x19, 5);
    field(value & 31, 0x1E, 5);
    field(value >> 15 & 31, 0x28, 5);
    field(value & 7, 0x2D, 3);
    if (!wins)
        noise();
}

void code_scramble(std::span<u8> ram, StepCall call, u32 to, s32 count, u32 from, s32 head, s32 step, u32 sp) {
    const Out out{ram, call};
    const s32 end = count + head;
    s32 tail = 5 - end % 5;
    if (tail == 5)
        tail = 0;
    wr32(ram, sp, 0);
    u32 sum = 0;
    s32 at = head;
    for (s32 k = 0; k < count; k += step, at += step) {
        const u32 v = out(0x1FF218, {from, u32(k), u32(step), sp}) & 0xFF;
        out(0x1FF2E0, {to, v, u32(at), u32(step)});
        sum = (sum + v) & 0xFF;
    }
    sum = -sum & 0xFF;
    out(0x1FF2E0, {to, sum, 0, u32(head)});
    u32 key = sum;
    for (at = head; at < end; at += step) {
        key = (((key * 3 + 5) & 0xFF) + out(0x1FF218, {to, u32(at), u32(step), sp})) & 0xFF;
        out(0x1FF2E0, {to, key, u32(at), u32(step)});
    }
    out(0x1FF2E0, {to, sum & ((1u << (tail & 31)) - 1), u32(at), u32(tail)});
}

void code_letters(std::span<u8> ram, StepCall call, u32 to, s32 count, u32 from, u32 sp) {
    for (s32 at = 0; at < count; at += 5)
        wr8(ram, to++, ram[0x310A90 + Out{ram, call}(0x1FF218, {from, u32(at), 5, sp})]);
    wr8(ram, to, 0);
}

void code_line_start(std::span<u8> ram, StepCall call, u32 pad, u32 code) {
    wr32(ram, kCodeLine, 0);
    wr32(ram, kCodeLine + 8, pad);
    wr32(ram, kCodeLine + 0xC, 0);
    for (u32 k = 0; k < 29; k++)
        wr8(ram, kCodeLine + 0x10 + k, 0);
    const bool one = code != 0 && ram[code] != 0;
    if (one)
        Out{ram, call}(0x2A2A00, {kCodeLine + 0x10, 0x357388, code});
    wr32(ram, kCodeLine + 4, one);
}

void code_line_print(std::span<u8> ram, StepCall call, u32 code, u32 color, s32 x, u32 y) {
    const Out out{ram, call};
    const s32 letter = s32(out(0x22C2B0, {1, rd32(ram, 0x357394)})), gap = letter / 3;
    const s32 head = s32(out(0x22C2B0, {1, rd32(ram, 0x357398)})), step = letter + gap;
    s32 left = s32(out(0x22B330, {code}));
    s32 at = ((0x280 - (head + left * step - gap)) >> 1) + x;
    out(0x22BAF8, {0x3296B8, 1, color, u32(at), y, rd32(ram, 0x357398)});
    for (at += head; left > 0; left--, at += step, code++)
        out(0x22BAF8, {0x3296C8, 1, color, u32(at), y, u32(s32(s8(ram[code])))});
}

bool code_line(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 pad = 4 * rd32(ram, kCodeLine + 8);
    if (rd32(ram, 0x356020 + pad) == 0x3090 && (rd32(ram, kPressed + pad) & 0x3090) != 0) { // held together
        wr32(ram, kCodeLine + 0xC, 0);
        wr32(ram, kCodeLine, rd32(ram, kCodeLine) ^ 1);
    }
    for (u32 k = 0; k < 9; k++)
        wr8(ram, sp + k, ram[0x3296D8 + k]);
    const auto shown = [&] { return rd32(ram, kCodeLine + 4) != 0 && rd32(ram, kCodeLine) != 0; };
    if (shown())
        out(0x248998, {kCodeLine + 0x10, 4, 0, 0x189});
    else if (word(ram, kCodeLine + 0xC) < 40)
        out(0x22BAF8, {0x3296B8, 6, 7, u32(0xB9 - (s32(out(0x22C2B0, {6, sp})) >> 1)), 0x186, sp});
    const s32 blink = word(ram, kCodeLine + 0xC) + 1;
    wr32(ram, kCodeLine + 0xC, blink < 72 ? u32(blink) : 0);
    return shown();
}

// Two digits of a layout for each part of a time.
void results_time(std::span<u8> ram, StepCall call, s32 fight, s32 round, s32 time, u32 pack, s32 how) {
    const Out out{ram, call};
    const auto digits = [&](const s32 (&part)[3], u32 nodes, u32 pictures) {
        for (u32 k = 0; k < 3; k++) {
            out.look(rd32(ram, nodes + 8 * k), rd32(ram, pictures + 4 * u32(part[k] % 10)), pack);
            out.look(rd32(ram, nodes + 8 * k + 4), rd32(ram, pictures + 4 * u32(part[k] / 10)), pack);
        }
    };
    const s32 mode = word(ram, kGame);
    if (mode == 5) {
        s32 v = std::min(time, 599999);
        if (how == 0 && s32(out(0x26BBE0, {u32(fight)})) <= round)
            v = 0;
        const s32 part[3] = {v % 100, (v - v % 100) / 100 % 60, (v - v % 100) / 6000};
        if (how == 0)
            digits(part, u32(0x310578 + 0x18 * round + 0x48 * fight), 0x3104D8);
        else if (how == 1)
            digits(part, u32(0x310878 + 0x18 * fight), 0x3104D8);
        else if (how == 2)
            digits(part, 0x310938, 0x310500);
    } else if (mode == 6) {
        const s32 v = time / 100, hours = v / 3600;
        const s32 part[3] = {v % 3600 % 60, v % 3600 / 60, hours}, most[3] = {59, 59, 99};
        digits(hours < 100 ? part : most, 0x310A10, 0x310550);
    }
}

void results_prompt(std::span<u8> ram, StepCall call, u32 on) {
    const Out out{ram, call};
    const s32 mode = word(ram, kGame);
    if (mode == 5) {
        for (u32 id = 0x7DC; id <= 0x7DE; id++)
            out.show(id, on);
        out(0x26B648, {on});
    } else if (mode == 6) {
        for (u32 id = 0xFBE; id <= 0xFC0; id++)
            out.show(id, on);
        for (u32 id = 0xFC8; id < 0xFCE; id++)
            out.show(id, on);
    }
}

s32 time_of_fight(std::span<u8> ram, StepCall call, u32 fight) {
    s32 sum = 0;
    for (s32 round = 0; round <= ram[kFights + kFightStride * fight + 1]; round++)
        sum += s32(Out{ram, call}(0x26BC00, {fight, u32(round)}));
    return sum;
}

s32 time_of_fights(std::span<u8> ram, StepCall call) {
    s32 sum = 0;
    for (u32 fight = 0; fight < 8; fight++)
        sum += s32(Out{ram, call}(0x26BC28, {fight}));
    return sum;
}

void time_results_faces(std::span<u8> ram, StepCall call, u32 pack) {
    const Out out{ram, call};
    // The last round's time is what the others leave of the whole.
    const u32 others = out(0x26BCA8), whole = rd32(ram, kGame + 0x40) * 100 / 60;
    const u32 round = ram[kFights + 0x2D9] - 1u;
    const u32 last = out(0x26BC00, {7, round}) + (whole - others);
    wr32(ram, kFights + 0x2FC + 0x10 * round, last);
    out(0x26B770, {7, round, last, pack, 0});
    for (u32 fight = 0; fight < 8; fight++)
        out(0x26B700, {fight, out(0x26BCF0, {fight}), pack});
}

void time_results_row(std::span<u8> ram, StepCall call, u32 fight, u32 on, s32 frames) {
    const Out out{ram, call};
    const s32 column = frames / 8; // a row opens a column each 8 frames
    const u32 c = u32(column);
    out.show(rd32(ram, 0x310950 + 4 * fight), on);
    if (out(0x26BBC0, {fight}) != 0)
        for (u32 k = 0; k < 2; k++) { // a lost first round: in its own colour
            for (u32 n = 0; n < 3; n++)
                out(0x2368E8, {out.node(rd32(ram, 0x310578 + 0x48 * fight + 8 * n + 4 * k)), 0x32CED0});
            out(0x2368E8, {out.node(rd32(ram, 0x3107B8 + 0x18 * fight + 4 * k)), 0x32CED0});
        }
    const auto opened = [&] { return column < s32(out(0x26BBE0, {fight})); };
    for (u32 n = 0; n < 3; n++)
        for (u32 k = 0; k < 2; k++) {
            if (opened())
                out.show(rd32(ram, 0x310578 + 0x48 * fight + 0x18 * c + 8 * n + 4 * k), on);
            else if (column == 3)
                out.show(rd32(ram, 0x310878 + 0x18 * fight + 8 * n + 4 * k), on);
        }
    if (opened()) {
        for (u32 k = 0; k < 2; k++)
            out.show(rd32(ram, 0x3107B8 + 0x18 * fight + 8 * c + 4 * k), on);
        out.show(rd32(ram, 0x310970 + 12 * fight + 4 * c), on);
    }
    if (column == 3)
        for (u32 k = 0; k < 2; k++)
            out.show(rd32(ram, 0x3109D0 + 8 * fight + 4 * k), on);
    out(0x26AE10, {fight, c});
}

// The open column's digits run at random for 30 frames, then stay.
void time_results_roll(std::span<u8> ram, StepCall call, s32 fight, s32 column) {
    const Out out{ram, call};
    constexpr u32 kStarted = 0x3575E0, kTotalRolls = 0x3575E4, kRolled = 0x3575E8, kFight = 0x3575EC, kColumn = 0x3575F0, kRunning = 0x3575F4,
                  kRowDone = 0x357C08, kTotalDone = 0x357C0C, kStay = 0x1E34158;
    const auto show = [&](s32 f, s32 c, s32 time, u32 how) { out(0x26B770, {u32(f), u32(c), u32(time), rd32(ram, kPack), how}); };
    const auto positive = [](u32 v) { // as the compiler turns an unsigned word into a float
        if (s32(v) >= 0)
            return ee::int_to_f(s32(v));
        const F half = ee::int_to_f(s32((v & 1) | v >> 1));
        return half + half;
    };
    if (rd32(ram, kStarted) == 0) {
        wr32(ram, kRolled, 0);
        for (u32 k = 0; k < 4; k++)
            wr32(ram, kStay + 4 * k, 0);
        wr32(ram, kTotalRolls, 0);
        wr32(ram, kStarted, 1);
        wr32(ram, kRunning, 0);
    }
    if (rd32(ram, kStay + 4 * u32(column)) != 0) {
        wr32(ram, kRolled, 0);
        wr32(ram, kColumn, ~0u);
        wr32(ram, kFight, ~0u);
    } else {
        const s32 f = word(ram, kFight), c = word(ram, kColumn);
        if ((fight != f || column != c) && f >= 0 && c >= 0 && c < 3) { // the one before stays
            const s32 time = ee::to_int(positive(out(0x26BC00, {u32(f), u32(c)})));
            wr32(ram, kStay + 4 * rd32(ram, kColumn), 1);
            show(word(ram, kFight), word(ram, kColumn), time, 0);
        }
        if (column <= 3 && rd32(ram, kRolled) < 30) {
            const u32 time = column < 3 ? out(0x26BC00, {u32(fight), u32(column)}) : out(0x26BC28, {u32(fight)});
            const F part = F::raw(out(0x1D4520));
            show(fight, column, ee::to_int(positive(time) * part), column == 3);
            add(ram, kRolled, 1);
        }
        wr32(ram, kFight, u32(fight));
        wr32(ram, kColumn, u32(column));
    }
    if (rd32(ram, kRowDone) == 1 && column == 3) {
        show(fight, 3, s32(out(0x26BC28, {u32(fight)})), 1);
        wr32(ram, kRowDone, 0);
        wr32(ram, kStay + 12, 1);
    }
    if (rd32(ram, kTotalRolls) == 1) { // the total counts up
        show(0, 0, word(ram, kRunning), 2);
        const u32 all = out(0x26BCA8);
        wr32(ram, kRunning, rd32(ram, kRunning) + all / 60);
    } else if (rd32(ram, kTotalDone) == 1) {
        show(0, 0, s32(out(0x26BCA8)), 2);
        wr32(ram, kRunning, 0);
        wr32(ram, kTotalDone, 0);
    }
}

void time_results_total(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    if (rd32(ram, kTime + 0x14) == 0) {
        out(0x26B648, {0});
        return;
    }
    out(0x26B648, {1});
    out(0x266A98, {rd32(ram, kTime + 0x10), 0x106, 0x12C});
    out(0x266A90, {0x106, 0x15E, 7, rd32(ram, game + 0x48)});
}

// Whether there is no such row.
bool time_results_length(std::span<u8> ram, u32 to, s32 row) {
    if (row >= 8)
        return true;
    wr32(ram, to, 0);
    wr16(ram, to + 4, 0);
    wr16(ram, to + 6, 0);
    return false;
}

void time_results_rows(std::span<u8> ram, StepCall call, u32 game, s32 rows, s32 part, u32 sp) {
    const Out out{ram, call};
    const auto line = [&](s32 row, bool whole) {
        const u32 y = u32(row * 0x18 + 0x40), at = game + 0x94 + 4 * u32(row);
        out(0x266AA0, {sp, u32(row)});
        const s32 length = word(ram, sp);
        const u32 how = u32(ram[at]) << 2 | ram[at + 1];
        if (whole && row == rows - 1)
            out(0x26B138, {u32(row), 1, rd32(ram, kTime + 4)});
        out(0x266A98, {u32(whole ? length : length * part / 30), 0x12C, y});
        out(0x266A90, {0x1C2, y, 7, how});
    };
    for (s32 row = 0; row < rows; row++)
        line(row, true);
    if (rd32(ram, kTime + 0xC) != 0)
        line(std::max(rows, 0), false);
}

void time_results_step(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kStep = kTime, kLeft = kTime + 4, kRows = kTime + 8, kPart = kTime + 0xC, kTotal = kTime + 0x18;
    const u32 pressed = rd32(ram, kPressed + 4 * ram[kGame + 0x29]);
    switch (rd32(ram, kStep)) {
    case 0:
        wr32(ram, kLeft, 30);
        out(0x26BBB0, {0});
        out(0x250CD8, {rd32(ram, kLeft), 0, 0, 0});
        wr32(ram, kStep, 1);
        [[fallthrough]];
    case 1:
        add(ram, kLeft, -1);
        if (rd32(ram, kLeft) != 0)
            break;
        wr32(ram, kStep, 2);
        [[fallthrough]];
    case 2: // between two rows
        add(ram, kPart, 1);
        if (word(ram, kPart) < 31)
            break;
        out(0x26ACD8, {0});
        out(0x26ADE8, {0});
        wr32(ram, kStep, 3);
        wr32(ram, kPart, 0);
        add(ram, kRows, 1);
        wr32(ram, kLeft, 0);
        break;
    case 3: // a row opens
        add(ram, kLeft, 1);
        if (word(ram, kLeft) < 31)
            break;
        out(0x26ADF8, {1});
        wr32(ram, kStep, word(ram, kRows) < 8 ? 2 : 4);
        break;
    case 4:
        wr32(ram, kTime + 0x14, 1);
        wr32(ram, kTotal, 60);
        wr32(ram, kStep, 5);
        [[fallthrough]];
    case 5: // the total rolls
        add(ram, kTotal, -1);
        if (word(ram, kTotal) > 0) {
            out(0x26AE08, {1});
            break;
        }
        out(0x26AE08, {0});
        out(0x26AE00, {1});
        out(0x26ACD8, {1});
        wr32(ram, kTotal, 0);
        wr32(ram, kStep, 6);
        break;
    case 6:
        if (pressed & 0x800)
            wr32(ram, kStep, 7);
        break;
    case 7:
        wr32(ram, kLeft, 30);
        out(0x250C78, {30, 0, 0, 0});
        out(0x222F80, {~0u, rd32(ram, kLeft), 0});
        wr32(ram, kStep, 8);
        [[fallthrough]];
    case 8:
        add(ram, kLeft, -1);
        if (rd32(ram, kLeft) == 0)
            wr32(ram, kStep, 9);
        break;
    default: break;
    }
    out(0x266C38, {kGame});
    out(0x266AC8, {kGame, rd32(ram, kRows), rd32(ram, kPart)});
}

void survival_results_beaten(std::span<u8> ram, StepCall call, u32 game, s32 many) {
    for (s32 k = 0; k < many; k++) {
        const u32 who = ram[kWins + 0xC + u32(k)];
        const u32 times = k < many - 1 ? rd32(ram, game + 0x68 + 4 * who) : rd32(ram, kWins + 0x34);
        Out{ram, call}(0x2670A0, {times, 4 * who, 10, u32(k % 4 * 0x80 + 0x40), u32(k / 4 * 0x40 + 0x50)});
    }
}

void survival_results_step(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kStep = kWins, kLeft = kWins + 4, kMany = kWins + 8, kWho = kWins + 0xC, kAt = kWins + 0x24, kPause = kWins + 0x2C,
                  kSum = kWins + 0x30, kTimes = kWins + 0x34;
    const u32 pressed = rd32(ram, kPressed + 4 * ram[kGame + 0x29]);
    const auto to = [&](u32 step, u32 left) {
        wr32(ram, kLeft, left);
        wr32(ram, kStep, step);
    };
    switch (rd32(ram, kStep)) {
    case 0:
        to(1, 10);
        out(0x250CD8, {0xB, 0, 0, 0});
        [[fallthrough]];
    case 1:
        add(ram, kLeft, -1);
        if (word(ram, kLeft) <= 0)
            to(2, 0);
        break;
    case 2: // the next beaten character
        add(ram, kSum, 1);
        wr32(ram, kTimes, 1);
        to(3, 4);
        [[fallthrough]];
    case 3: { // counts how many times
        add(ram, kLeft, -1);
        if (word(ram, kLeft) > 0)
            break;
        const s32 at = word(ram, kAt);
        if (rd32(ram, kTimes) < rd32(ram, kGame + 0x68 + 4 * ram[kWho + u32(at)])) {
            add(ram, kSum, 1);
            add(ram, kTimes, 1);
            wr32(ram, kLeft, 4);
            break;
        }
        const s32 many = word(ram, kMany);
        wr32(ram, kAt, u32(std::min(at + 1, many)));
        to(at + 1 < many ? 2 : 4, 0);
        break;
    }
    case 4: to(5, 4); break;
    case 5:
        wr32(ram, kWins + 0x28, 2);
        wr32(ram, kPause, 30);
        wr32(ram, kStep, 6);
        [[fallthrough]];
    case 6:
        add(ram, kPause, -1);
        if (rd32(ram, kPause) == 0)
            wr32(ram, kStep, 7);
        break;
    case 7:
        if (pressed & 0x800) {
            to(8, 10);
            out(0x250C78, {0xD, 0, 0, 0});
            out(0x222F80, {~0u, 10, 0});
        }
        break;
    case 8:
        add(ram, kLeft, -1);
        if (word(ram, kLeft) <= 0)
            wr32(ram, kStep, 9);
        break;
    default: break;
    }
    out(0x2670D0, {kGame, rd32(ram, kAt)});
}

void survival_wins_shape(std::span<u8> ram, StepCall call, s32 wins, u32 pack) {
    const Out out{ram, call};
    const u32 n[4] = {out.node(0x7F8, pack), out.node(0x7F9, pack), out.node(0x7FA, pack), out.node(0x7FB, pack)};
    const bool one = wins == 1; // WIN: the letters move up a place
    if (one) {
        for (u32 k = 1; k < 4; k++)
            out(0x236848, {n[k], n[k - 1]});
    } else {
        for (u32 k = 0; k < 4; k++)
            out(0x236848, {n[k], n[k]});
    }
    wr16(ram, n[0] + 0x52, !one);
    for (u32 k = 1; k < 4; k++)
        wr16(ram, n[k] + 0x52, 1);
}

// The new record's place, and its ST, ND, RD or TH: each is two nodes, a figure and its shadow.
void survival_place(std::span<u8> ram, StepCall call, u32 place) {
    const Out out{ram, call};
    const s32 tens = s32(place) / 10, ones = s32(place) % 10;
    if (out(0x201A88, {0x6C}) == 0)
        return;
    const auto both = [&](u32 id, u32 shadow, u32 like) {
        out.look(id, like);
        out.look(shadow, like);
    };
    const auto digit = [&](s32 v) { return rd32(ram, 0x310550 + 4 * u32(v)); };
    if (tens != 0) {
        out.show(0x7DA, 1);
        out.show(0xFB4, 1);
        both(0x7DB, 0xFB5, digit(ones));
        both(0x7DA, 0xFB4, digit(tens));
        both(0x7DC, 0xFB7, 0xA3B);
        both(0x7DD, 0xFB8, 0xA2F);
    } else {
        out.show(0x7DA, 0);
        out.show(0xFB4, 0);
        out.show(0x7DB, 1);
        out.show(0xFB5, 1);
        struct Look {
            u32 digit, first, second;
        };
        const Look l = ones == 1   ? Look{0x42F, 0xA3A, 0xA3B}
                       : ones == 2 ? Look{0x430, 0xA35, 0xA2B}
                       : ones == 3 ? Look{0x431, 0xA39, 0xA2B}
                                   : Look{digit(ones), 0xA3B, 0xA2F};
        both(0x7DB, 0xFB5, l.digit);
        both(0x7DC, 0xFB7, l.first);
        both(0x7DD, 0xFB8, l.second);
    }
    if (place == 1) { // a mark of its own instead
        for (u32 id : {0xFB4u, 0xFB5u, 0xFB7u, 0xFB8u})
            out.show(id, 0);
        out.place(0xFAA, 0xC31C0000);
        out.place(0xFAB, 0x42C80000);
        return;
    }
    const bool narrow = place < 10;
    out.place(0xFB4, narrow ? 0xC2BC0000 : 0xC2AC0000);
    out.place(0xFB5, narrow ? 0xC28E0000 : 0xC27C0000);
    out.place(0xFB7, narrow ? 0xC2340000 : 0xC2140000);
    out.place(0xFB8, narrow ? 0xC1B80000 : 0xC1700000);
    out.place(0xFAA, 0xC34C0000);
    out.place(0xFAB, 0x43140000);
}

void team_results_winner(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kWinner = 0x357578, kLoser = 0x357580, kDraw = 0x357588;
    if (word(ram, kTeam) < 4)
        return;
    const auto print = [&](u32 text, u32 format, u32 color, s32 x, u32 y) {
        const s32 width = s32(out(0x22C2B0, {2, text}));
        out(0x22BAF8, {format, 2, color, u32(x - width / 2), y});
    };
    const s32 one = word(ram, kTeam + 0x24), two = word(ram, kTeam + 0x28); // who is left of each team
    if (one == two) {
        print(kDraw, 0x32CA50, 0xD, 0x140, 0x136);
    } else {
        const bool first = two < one;
        print(first ? kWinner : kLoser, first ? 0x32CA30 : 0x32CA40, 0x11, 0x80, 0x15A);
        print(first ? kLoser : kWinner, first ? 0x32CA40 : 0x32CA30, 6, 0x200, 0x15A);
    }
}

void team_results_step(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kStep = kTeam, kLeft = kTeam + 4, kMove = kTeam + 8, kFight = kTeam + 0xC, kTop = kTeam + 0x2C, kScroll = kTeam + 0x30,
                  kPad = kTeam + 0x34;
    const s32 fights = ram[kGame + 0x68];
    u32 pressed = 0, repeat = 0;
    for (u32 p = 0; p < 2; p++)
        if (ram[rd32(ram, 0x2A9420 + 4 * p) + 0x19D] == 0) {
            pressed |= rd32(ram, kPressed + 4 * p);
            repeat |= rd32(ram, kRepeat + 4 * p);
        }
    const auto to = [&](u32 step, u32 left) {
        wr32(ram, kLeft, left);
        wr32(ram, kStep, step);
    };
    const auto click = [&](u32 sound) { out(0x2248A0, {sound, 0, 0x100}); };
    switch (rd32(ram, kStep)) {
    case 0:
        to(1, 10);
        out(0x250CD8, {0xB, 0, 0, 0});
        break;
    case 1:
        add(ram, kLeft, -1);
        if (word(ram, kLeft) <= 0)
            to(2, 0);
        break;
    case 2:
        add(ram, kMove, 1);
        add(ram, kLeft, 1);
        if (word(ram, kLeft) >= 28)
            to(3, 0);
        break;
    case 3: {
        add(ram, kMove, 1);
        add(ram, kLeft, 1);
        if (word(ram, kLeft) < 20)
            break;
        // The fight's result: who won, and who is out.
        const u32 how = rd16(ram, kGame + 0x48 + 2 * rd32(ram, kFight));
        if (how == 1)
            add(ram, kTeam + 0x1C, 1);
        if (how == 2)
            add(ram, kTeam + 0x20, 1);
        if (how == 3)
            add(ram, kTeam + 0x10, 1);
        if (how == 1 || how == 3) {
            add(ram, kTeam + 0x18, 1);
            add(ram, kTeam + 0x28, -1);
        }
        if (how == 2 || how == 3) {
            add(ram, kTeam + 0x14, 1);
            add(ram, kTeam + 0x24, -1);
        }
        click(9);
        add(ram, kFight, 1);
        wr32(ram, kMove, 0);
        to(word(ram, kFight) < fights ? 2 : 4, 0);
        break;
    }
    case 4: {
        if (fights < 3 && word(ram, kPad) < (3 - fights) * 24)
            add(ram, kPad, 1);
        const auto last = [&] { return word(ram, kFight) + word(ram, kTop); };
        if ((repeat & 0x1000) && last() >= 4) {
            add(ram, kTop, -1);
            add(ram, kScroll, 0x48);
            click(8);
        }
        if ((repeat & 0x4000) && last() < fights) {
            add(ram, kTop, 1);
            add(ram, kScroll, -0x48);
            click(8);
        }
        if (const s32 v = word(ram, kScroll); v != 0) // a third of the way each frame
            wr32(ram, kScroll, u32(v - (v > 0 ? (v + 3) / 3 : -(-v + 3) / 3)));
        if (pressed & 0x800) {
            to(5, 10);
            out(0x250C78, {0xD, 0, 0, 0});
            out(0x222F80, {~0u, 10, 0});
        } else if (pressed & 0x100) { // again
            out(0x265660);
            wr32(ram, kStep, 2);
        }
        break;
    }
    case 5:
        add(ram, kLeft, -1);
        if (word(ram, kLeft) <= 0)
            wr32(ram, kStep, 6);
        break;
    default: break;
    }
    out(0x2656B8);
}

namespace {

void time_results(std::span<u8> ram, const Out& out, u32 sp) {
    out(0x26BFA0, {rd32(ram, kPack)});
    out(0x26BBB0, {1});
    out(0x266D38);
    const u32 mine = 0x36EE18, pad = ram[kGame + 0x29];
    if (rd32(ram, kFill) == 1) {
        if (rd32(ram, mine) != 0) {
            const u32 who = ram[0x1E3402D];
            wr32(ram, kCodeWho, who);
            wr32(ram, kCodeWho, out(0x1E2FA0, {who}));
            const u32 time = out(0x26BCA8);
            out(0x20BD18, {sp, rd32(ram, kCodeWho), time});
            out(0x20BCD0, {sp, kCode});
            out(0x248AB8, {pad, kCode});
        } else {
            out(0x248AB8, {pad, 0});
        }
        out(0x26BBB0, {0});
        wr32(ram, kFill, 0);
    }
    if (rd32(ram, 0x357C04) == 1)
        out(0x26ACE0, {out(0x248B48) == 0});
    if (out(0x266A78) == 0)
        return;
    out(0x26AE00, {0});
    out(0x26ACD8, {0});
    wr8(ram, 0x1E34111, 0);
    wr32(ram, kFill, 1);
    wr32(ram, kFresh, 1);
    for (u32 k = 0; k < 8; k++) {
        const u32 fight = kFights + kFightStride * k;
        wr8(ram, fight, 0);
        wr8(ram, fight + 1, 0);
        wr32(ram, fight + 0xC, 0);
        for (u32 at = 0x18; at < 0x68; at += 4)
            wr32(ram, fight + at, 0);
    }
    out(0x26ADE8, {1});
    out(0x1FDAC8);
}

void survival_results(std::span<u8> ram, const Out& out, u32 sp) {
    const u32 mine = 0x36EE18, pad = ram[kGame + 0x29];
    out(0x26BBB0, {1});
    if (rd32(ram, kFill) == 1) {
        const u32 wins = rd32(ram, kGame + 0x50);
        wr32(ram, kPlace, 0);
        wr32(ram, kFrames, 0);
        out(0x26C078, {wins, rd32(ram, kPack)});
        const bool record = rd32(ram, mine) != 0;
        if (!record) {
            out(0x248AB8, {pad, 0});
            for (u32 id : {0x7DCu, 0x7DDu, 0x7DBu, 0x7DAu, 0xFB7u, 0xFB8u, 0xFB5u, 0xFB4u, 0x7EEu})
                out.show(id, 0);
        } else {
            wr32(ram, kCodeWho, out(0x1E5070, {pad}));
            wr32(ram, kCodeWho, out(0x1E2FA0, {rd32(ram, kCodeWho)}));
            out(0x20BE98, {sp, rd32(ram, kCodeWho), wins});
            out(0x20BCD0, {sp, kCode});
            out(0x248AB8, {pad, kCode});
            wr32(ram, kPlace, rd32(ram, mine + 8) + 1);
            out(0x26CB48, {rd32(ram, kPlace)});
            out.show(0x7EE, rd32(ram, kPlace) == 1);
        }
        out.show(0xFAA, record);
        out.show(0xFAB, record);
        out.show(0xFAC, !record);
        out(0x26BBB0, {0});
        wr32(ram, kFill, 0);
    }
    // The first place's mark blinks before it stays.
    const auto frames = [&] { return word(ram, kFrames); };
    const auto blinks = [&] { return word(ram, kBlinks); };
    const s32 blink = word(ram, kBlink);
    out.show(0x7EE, rd32(ram, kPlace) == 1 && (frames() >= blinks() || frames() % blink < blink / 2));
    out(0x26B770, {~0u, ~0u, rd32(ram, 0x3575D8) * 100 / 60, rd32(ram, kPack), ~0u});
    if (rd32(ram, kPlace) != 1 || frames() >= blinks() + 60)
        out(0x26ACE0, {out(0x248B48) == 0});
    if (frames() >= 2 * (blinks() + 60))
        wr32(ram, kFrames, u32(blinks() + 60));
    out(0x2671A8);
    if (out(0x266F38) != 0) {
        wr32(ram, 0x3575D8, 0);
        wr32(ram, kFill, 1);
        wr32(ram, kFresh, 1);
        out(0x1FDAC8);
    }
    add(ram, kFrames, 1);
}

} // namespace

void results_frame(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    out(0x1E9F20);
    if (rd32(ram, 0x357614) == 0) {
        wr32(ram, 0x357614, 1);
        wr32(ram, kBlinks, rd32(ram, kBlink) << 2);
    }
    if (out(0x201A88, {0x6C}) == 0)
        return;
    if (rd32(ram, kFresh) == 1) {
        out(0x222EF0, {0x2A});
        out(0x1FBE70);
        wr32(ram, 0x1E340F8, 0x708);
        wr32(ram, kFill, 1);
        wr32(ram, kFresh, 0);
    }
    switch (rd32(ram, kGame)) {
    case 4:
        out(0x265820);
        if (out(0x265648) != 0) {
            wr32(ram, kFill, 1);
            wr32(ram, kFresh, 1);
            out(0x1FDAC8);
        }
        break;
    case 5: time_results(ram, out, sp); break;
    case 6: survival_results(ram, out, sp); break;
    default: break;
    }
}

} // namespace t4r::fight
