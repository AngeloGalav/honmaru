// Practice's work in each frame of the fight (J8.8), ported from docs/specs/practice.md §5.

#include "fight/practice_frame.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kFighters = 0x2A9420, kBusy = 0x2A8BFC, kFrames = 0x35601C;
constexpr u32 kHeld = 0x356020, kEdges = 0x356028, kOwnPads = 0x356040;
// The settings (0x2AEF78) and what follows them.
constexpr u32 kSet = 0x2AEF78, kPageNo = kSet + 0x280, kDummyOff = kSet + 0x284, kHidden = kSet + 0x290, kDark = kSet + 0x294, kRecord = kSet + 0x2A0,
              kHasTake = kSet + 0x2A4, kLoop = kSet + 0x2A8, kTakeOn = kSet + 0x2AC, kRecorder = kSet + 0x2B0, kCountdown = kSet + 0x2B2, kMovesOn = kSet + 0x2B4,
              kPlaying = kSet + 0x2BC, kWait = kSet + 0x2C0, kDone = kSet + 0x2C4, kPace = kSet + 0x2C8, kSince = kSet + 0x2CC;
constexpr u32 kHits = kSet + 0x2DC, kDamage = kSet + 0x2E0, kFirstHit = kSet + 0x2E4, kShowHits = kSet + 0x2E8, kShowTime = kSet + 0x2EC, kShowDamage = kSet + 0x2F0,
              kChain = kSet + 0x2F4, kCounterTime = kSet + 0x300, kWallTime = kSet + 0x304, kLast = kSet + 0x308, kPlainLast = kSet + 0x30C, kScale = kSet + 0x310,
              kPercent = kSet + 0x314, kTotals = kSet + 0x318, kStretch = kSet + 0x320, kMove = kSet + 0x628, kAirTime = kSet + 0x62C, kGrace = kSet + 0x630;
constexpr u32 kSaving = 0x2AE640;
constexpr u32 kAsked = 0x3577A8, kLoaded = 0x3577B0, kTakes = 0x3577BC, kEntries = 0x3577C0;
constexpr u32 kFile = 0x1AAB780, kFileMove = 0x1C50, kFileSize = 0x54F0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    s32 word(u32 at) const { return s32(rd32(ram, at)); }
    s32 half(u32 at) const { return s16(rd16(ram, at)); }
    void set(u32 at, u32 v) const { wr32(ram, at, v); }
    u32 flags(u32 f) const { return rd32(ram, rd32(ram, f + 0xC0) + 0x28); } // its move's
    void feed(u32 what, u32 by) const { (*this)(0x19BE08, {what, by}); }     // who presses the dummy's buttons
    void stop() const {
        feed(0, 0);
        (*this)(0x1AA0D0, {0});
        (*this)(0x1AA0F0, {0});
    }
};

s32 size_of(s32 v) { return v < 0 ? -v : v; }

} // namespace

void practice_start(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x19AD60);
    out.set(kSet + 0x2D0, rd32(ram, kSet + 0x2D4));
    for (u32 at : {kPageNo, kDummyOff, kSet + 0x288, kSet + 0x28C, kHasTake, kLoop, kTakeOn, kMovesOn, kSet + 0x2B8, kPlaying, kHits, kDamage, kFirstHit, kShowHits,
                   kShowTime, kShowDamage, kChain, kSet + 0x2F8, kSet + 0x2FC, kCounterTime, kWallTime, kLast, kPlainLast, kScale, kPercent, kTotals, kTotals + 4, kStretch,
                   kSet + 0x324})
        out.set(at, 0);
    wr16(ram, kRecorder, 0);
    wr16(ram, kCountdown, 0);
    out.set(kPace, 1);
    out(0x1AA0F0, {0});
    for (u32 k = 0; k < 0xC0; k++)
        out.set(kSet + 0x328 + 4 * k, 0);
    out.set(kGrace, 0);
    out.set(kAirTime, ~0u);
    const u32 one = rd32(ram, kFighters), two = rd32(ram, kFighters + 4);
    out(0x1AA370, {one});
    out(0x1AA370, {two});
    wr16(ram, kSet + 0x63C, rd16(ram, one + 0x40));
    wr16(ram, kSet + 0x63E, rd16(ram, two + 0x40));
    wr16(ram, kSet + 0x640, rd16(ram, one + 0x42));
    wr16(ram, kSet + 0x642, rd16(ram, two + 0x42));
    for (u32 at : {0x634u, 0x638u, 0x644u, 0x648u, 0x64Cu, 0x650u, 0x1C8u, 0x1CCu, 0x1D0u, 0x1D4u})
        out.set(kSet + at, 0);
}

namespace {

// The buttons with Select: record, play once, play over and over.
void recorder_step(const Out& out, u32 held, u32 pressed) {
    const auto ram = out.ram;
    if (const u16 left = rd16(ram, kCountdown); left != 0) {
        wr16(ram, kCountdown, u16(left - 1));
        if (left == 0xBF || left == 0xA1 || left == 0x83)
            out(0x2248A0, {0x10A9, 0, 0x100});
        return;
    }
    const auto step = [&] { return rd16(ram, kRecorder); };
    const auto play = [&] {
        wr16(ram, kRecorder, 2);
        out(0x1AA338, {1});
        out.feed(2, 1);
        for (u32 k = 0; k < 16; k += 4)
            out.set(kOwnPads + k, 0);
    };
    const auto end_take = [&] {
        wr16(ram, kRecorder, 0);
        out.set(kHasTake, 1);
        out.feed(0, 1);
    };
    const auto both = [&](u32 keys) { return (held & keys) == keys && (pressed & keys) != 0; };
    if ((pressed & 0x100) != 0 && (held & 0x60) == 0) {
        if (step() == 1)
            end_take();
        else if (step() == 2) {
            wr16(ram, kRecorder, 0);
            out.feed(0, 1);
            out.set(kLoop, 0);
        }
    } else if (both(0x120)) {
        if (step() == 1)
            end_take();
        else if (step() == 0) {
            wr16(ram, kRecorder, 1);
            out.set(kTakeOn, 0);
            out.feed(1, 1);
        }
    } else if (both(0x140)) {
        if (step() == 1)
            end_take();
        else if (step() == 0 && rd32(ram, kHasTake) != 0)
            play();
    } else if (both(0x180)) {
        if (step() == 0 && rd32(ram, kHasTake) != 0) {
            play();
            out.set(kLoop, 1);
        }
    }
    if (rd32(ram, kLoop) != 0 && step() == 0) {
        play();
        out.set(kLoop, 1);
    }
}

// The dummy plays one of the marked moves of its list after the other.
void marked_moves(const Out& out, u32 self, u32 dummy, u32 pressed) {
    const auto ram = out.ram;
    const auto runs = [&] { return out(0x197A48) != 0; };
    const auto give = [&](u32 move) {
        const s32 kind = out.half(move + 0x34);
        const u32 k = kind == 2 || kind == 4 ? 1 : u32(s32(out(0x2A2538)) % out.half(move + 0x2A));
        out(0x1AA440, {dummy, move, k});
    };
    const auto start = [&](u32 move) {
        out.feed(2, 0);
        out.set(kMove, move);
        out(0x1AA0D0, {1});
        out(0x1AA0F0, {1});
    };
    const auto does = [&](u32 id) { return rd32(ram, dummy + 0xC0) == out(0x1A0308, {dummy, id}); };
    const auto none = [&] {
        out.set(kPlaying, 0);
        out.stop();
    };
    if (!runs() && rd32(ram, kPlaying) != 0)
        none();
    if (rd32(ram, kPlaying) != 0) {
        if (rd32(ram, kWait) == 0) {
            if (out(0x1AD3E0) == 0)
                none();
            else {
                const u32 move = out(0x1AD368, {0});
                give(move);
                start(move);
                out.set(kDone, 0);
                out.set(kSince, 0);
            }
        }
        const auto standing = [&] {
            if ((rd32(ram, dummy + 0xC8) & 4) == 0)
                return true;
            for (u32 id = 0x8004; id <= 0x800E; id++)
                if (does(id))
                    return false;
            return true;
        };
        const bool goes_on = ram[self + 0x258] == 0 && standing() &&
                             ((out(0x19AAB8) == 0 && (out(0x19D398, {dummy}) == 0 || !does(0x8001))) || out.word(kSince) < 60 || out.word(kWait) != -1);
        const u32 move = rd32(ram, kMove);
        const auto over = [&] {
            return u16(rd16(ram, move + 0x34) - 3) < 2 && out.word(kSince) >= 60 && out.half(dummy + 0x15C) == out.half(rd32(ram, dummy + 0xC0) + 0x10) && does(0x8001) &&
                   out.word(kWait) < 1;
        };
        if (!goes_on || over()) {
            out.set(kDone, 1);
            out.set(kWait, 0x78);
            out.stop();
        }
        if (runs() && out.word(kWait) >= 0) {
            if (rd32(ram, kDone) != 0 && does(0x8001) && out.half(dummy + 0x82) < 0x2AAA) {
                const s32 pace = out.word(kPace);
                out.set(kWait, pace == 1 ? 60 : pace == 2 ? 120 : 1);
                out.set(kDone, 0);
            }
            out.set(kWait, rd32(ram, kWait) - 1);
        }
        if (runs())
            out.set(kSince, rd32(ram, kSince) + 1);
    }
    if (rd32(ram, kDummyOff) != 0 || rd32(ram, kHidden) != 0 || !runs() || (pressed & 0x100) == 0)
        return;
    out.set(kPlaying, rd32(ram, kPlaying) ^ 1); // Select turns it on and off
    if (out(0x1AD3E0) == 0)
        out.set(kPlaying, 0);
    if (rd32(ram, kPlaying) == 0) {
        out.stop();
        return;
    }
    const u32 move = out(0x1AD368);
    out.set(kDone, 0);
    out.set(kSince, 0);
    out.set(kWait, ~0u);
    give(move);
    out(0x1AA350, {dummy});
    start(move);
}

} // namespace

void practice_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 one = rd32(ram, kFighters), two = rd32(ram, kFighters + 4);
    const bool second = ram[one + 0x19D] != 0;
    const u32 self = second ? two : one, dummy = second ? one : two, held = rd32(ram, kHeld + 4 * second), pressed = rd32(ram, kEdges + 4 * second);
    const auto runs = [&] { return out(0x197A48) != 0; };
    if (out(0x1AD7E0, {self, dummy}) != 0) {
        out(0x18CAF8, {1});
        return;
    }
    if (!runs() && (out(0x1A90B0) != 0 || rd32(ram, kSet + 0x650) != 0) && out(0x1AC2D8) != 2 && out.half(self + 0x42) != 0x12) {
        out(0x24BA98);
        if (out(0x19D068) == 0) {
            out(0x1AD778);
            return;
        }
        if (rd32(ram, 0x356018) == rd32(ram, kSet + 0x64C) + 3) {
            out(0x1A90C0, {0});
            out(0x1A90D0, {0});
            out(0x1AC570, {0});
            out(0x1A9050, {1});
            ram[kBusy] = 1;
        }
    }
    ram[dummy + 0x1A1] = out(0x1AC3F8) != 0;
    out(0x22BAF8, {0x3560C0, 6});
    if (runs()) {
        out(0x1AC928, {self, dummy});
        out(0x1ACFF0, {dummy, self});
        out(0x24D630, {self, kSet});
    }
    // Nobody stays without life; a fighter that isn't being hit gets it all back.
    const auto heal = [&](u32 who, u32 other, u32 count) {
        const bool keeps = rd32(ram, count) != 0 || out(0x1AD8F0, {who, other}) != 0;
        if (!keeps || out.word(who + 0x6BC) < 1)
            out.set(who + 0x6BC, rd32(ram, who + 0x6C0));
    };
    heal(self, dummy, kChain);
    heal(dummy, self, kHits);
    for (u32 k = 0; k < 6; k++)
        if (ram[dummy + 0x280 + k] != 0 && (out.flags(dummy) & 0x20) != 0)
            out.set(kAirTime, 10);
    if (const s32 v = out.word(kAirTime); v >= 0)
        out.set(kAirTime, u32(v - 1));
    if (const s32 v = out.word(kGrace); v > 0)
        out.set(kGrace, u32(v - 1));
    if (runs() && rd32(ram, kRecord) != 0 && out(0x1AD460) == 0 && out(0x1AD440) == 0 && rd32(ram, kFrames) >= 2 && rd32(ram, kPageNo) == 0)
        recorder_step(out, held, pressed);
    else if (!runs() && rd32(ram, kRecord) != 0) {
        if (const u16 step = rd16(ram, kRecorder); step == 1 || step == 2) {
            wr16(ram, kRecorder, 0);
            out.set(step == 1 ? kHasTake : kLoop, step == 1);
            out.feed(0, 1);
        }
    }
    if (rd32(ram, kMovesOn) != 0)
        marked_moves(out, self, dummy, pressed);
    out(0x197A68, {runs() && out.word(kDark) < 2});
    out(0x1ABBD8, {self, dummy});
}

void practice_hits(std::span<u8> ram, StepCall call, u32 self, u32 dummy) {
    const Out out{ram, call};
    const s32 hurt = out.half(dummy + 0x29A), plain = out.half(dummy + 0x298);
    const u32 none = 0, hundred = 0x42C80000;
    const auto num = [](s32 v) { return F::raw(ee::from_int(v)); };
    if (hurt != 0) {
        out.set(kLast, u32(size_of(hurt)));
        out.set(kPlainLast, u32(size_of(plain)));
        const F scale = F::raw(rd32(ram, kScale));
        out.set(kPercent, scale == F::raw(none) ? (num(size_of(hurt)) * F::raw(hundred) / num(size_of(plain))).bits : (scale * F::raw(hundred)).bits);
    }
    out.set(kScale, 0);
    for (u32 f : {self, dummy}) {
        const u32 at = kTotals + 4 * rd16(ram, f + 0x3E);
        const s32 sum = out.word(at) + out.half(f + 0x29A);
        out.set(at, u32(sum < 0 ? 0 : sum > 99999 ? 99999 : sum));
    }
    if (ram[self + 0x25F] != 0)
        out.set(kFirstHit, out.half(self + 0x14C) > 0);
    const auto does = [&](std::initializer_list<u32> ids) {
        for (u32 id : ids)
            if (rd32(ram, dummy + 0xC0) == out(0x1A0250, {dummy, id}))
                return true;
        return false;
    };
    // Has the string of hits come to an end?
    const bool throws = (out.flags(self) & 0x100000) != 0;
    const bool at_end = out.half(self + 0x15C) == out.half(rd32(ram, self + 0xC0) + 0x10);
    const bool down = (out.flags(dummy) & 0x20000) != 0;
    bool ended;
    if (at_end && !throws)
        ended = !down || does({0x8001, 0x8002, 0x8004, 0x8009});
    else if (ram[self + 0x178] == 3 && ram[self + 0x25F] != 0)
        ended = !down || (throws ? does({0x8007, 0x800A}) : does({0x8001, 0x8002, 0x8004, 0x8009}));
    else if (ram[dummy + 0x279] != 0 && !throws)
        ended = !down || does({0x8001, 0x8002, 0x8004, 0x8009});
    else
        ended = throws ? does({0x8007, 0x800A}) : does({0x8001, 0x8002, 0x8004, 0x8009});
    if (ended)
        out.set(kStretch, 0);
    if (ram[self + 0x258] != 0)
        out.set(kStretch, 1);
    const bool lifted = (ram[dummy + 0x257] != 0 || ram[dummy + 0x177] != 0) && ram[dummy + 0x279] == 0;
    const s32 won = out.half(self + 0x14C), lost = out.half(dummy + 0x14C);
    const auto count = [&] { out.set(kHits, rd32(ram, kHits) + 1); };
    const auto show = [&] {
        out.set(kShowTime, 0xB4);
        out.set(kShowHits, u32(std::min(out.word(kHits), 99)));
        out.set(kShowDamage, u32(std::min(out.word(kDamage), 999)));
    };
    if (rd32(ram, kStretch) == 0 && !lifted) {
        if (won == 1 && lost == -1 && hurt != 0) {
            count();
            out.set(kDamage, u32(out.word(kDamage) + size_of(hurt)));
            show();
        } else {
            out.set(kDamage, 0);
            out.set(kHits, 0);
        }
    } else if ((hurt != 0 || ram[dummy + 0x27A] != 0) && ram[dummy + 0x256] == 0) {
        if (lost >= 0)
            count();
        else if (rd32(ram, kFirstHit) != 0) {
            out.set(kFirstHit, 0);
            count();
        } else if ((out.flags(dummy) & 0x1000000) != 0)
            count();
        out.set(kDamage, u32(out.word(kDamage) + size_of(hurt)));
        if (out.word(kHits) >= 2 || ((won != 0 || lost != 0) && ((out.flags(self) | out.flags(dummy)) & 0x2000000) == 0))
            show();
        else
            out.set(kShowTime, 0);
    } else if (won == 1 && lost == -1 && hurt == 0 && out.half(dummy + 0x9C) == 1) {
        out.set(kShowDamage, 0);
        out.set(kShowHits, 0);
        out.set(kShowTime, 0);
    }
    out.set(kHits, u32(std::min(out.word(kHits), 99)));
    out.set(kDamage, u32(std::min(out.word(kDamage), 999)));
    if (ram[dummy + 0x25A] != 0 && hurt != 0)
        out.set(kCounterTime, 0x78);
    if (rd16(ram, dummy + 0x32E) != 0 && hurt != 0 && (out.flags(self) & 0x200000) == 0) {
        out.set(kWallTime, 0x78);
        wr16(ram, dummy + 0x32E, 0);
        const s32 less = s32(rd32(ram, kPlainLast) << 1) / 3;
        out.set(kPlainLast, u32(less));
        out.set(kPercent, F::raw(rd32(ram, kPercent)) == F::raw(hundred) ? 0x43160000 : (num(out.word(kLast)) * F::raw(hundred) / num(less)).bits);
    }
    for (u32 at : {kCounterTime, kWallTime})
        if (rd32(ram, at) != 0)
            out.set(at, rd32(ram, at) - 1);
    if (const s32 v = out.word(kShowTime); v > 0)
        out.set(kShowTime, u32(v - 1));
}

void practice_chosen_move(std::span<u8> ram, StepCall call, u32 self, u32 dummy, u32 sp) {
    const Out out{ram, call};
    const auto runs = [&] { return out(0x197A48) != 0; };
    out(0x1A9F40);
    if (out(0x1AD440) != 0)
        out(0x1A9F80);
    if (out(0x1AA008) != 0) { // black: the move picked in the list begins
        out(0x1A8FF0, {1});
        if (out(0x1AD4D0) == 0) {
            out(0x1AA440, {self, out(0x1AD440), 0});
            out(0x19A2E0, {dummy, out(0x205DF8)});
            out(0x1AA350, {self});
            out(0x1AC8F8);
            out(0x198DD0, {0xF});
            out(0x1AEC00, {dummy});
            out(0x1AA0D0, {1});
            out(0x1AD450, {out(0x1AD440)});
            out(0x1AD430, {0});
        } else { // or one is to be recorded
            out(0x1AA120, {}, {0x44E10000});
            for (u32 addr : {0x1AA140u, 0x1AA160u, 0x1AA2D8u, 0x1AA2F8u})
                out(addr, {0});
            out(0x1AA338, {1});
            out(0x1AA328, {0});
            out(0x19A2E0, {dummy, out(0x205DF8)});
            out(0x1AA350, {self});
            out(0x1AC8F8);
            out(0x198DD0, {0x21});
            out(0x1AEC00, {dummy});
            out(0x1AD450, {out(0x1AD440)});
            out(0x1AD430, {0});
            out(0x1AD4C0, {0});
            out(0x1AD4A0, {1});
            out.set(kSaving, 0);
        }
        ram[kBusy] = 0;
    }
    if (runs() && out(0x1AD460) != 0) { // its name and buttons, with the moves it is made of
        const u32 one = rd32(ram, kFighters), who = ram[one + 0x19D] != 0 ? rd32(ram, kFighters + 4) : one, file = rd32(ram, who + 0x54);
        const u32 chain = rd32(ram, file + 0x13C), move = out(0x1AD460), moves = rd32(ram, file + 0x154);
        u32 n = 0;
        if (out.half(move + 0x2C) != -1 && out(0x1AD4B0) == 0 && out.half(move + 0x32) != 9)
            for (s32 k = out.half(move + 0x2C); rd16(ram, chain + u32(2 * k)) != 0; k++)
                out.set(sp + 4 * n++, moves + 0x38 * rd16(ram, chain + u32(2 * k)));
        out.set(sp + 4 * n, move);
        if (out(0x1AD4B0) == 0)
            out(0x24A750, {who, sp, n + 1, 1});
        if (out(0x1AD4B0) == 0 && (rd32(ram, kEdges + 4 * rd16(ram, who + 0x3E)) & 0x800) != 0)
            out(0x1A9FC0);
    }
    const u32 side = rd16(ram, self + 0x3E);
    if (runs() && out(0x1AD4B0) != 0) { // recording
        const bool ready = (rd32(ram, dummy + 0xC8) & 4) != 0 && out.half(dummy + 0x15C) == out.half(rd32(ram, dummy + 0xC0) + 0x10);
        if (ready)
            out(0x1AD4F0, {1});
        else
            out(0x1AD4E0, {0});
        const bool late = rd32(ram, kFrames) > 0x707;
        if ((rd32(ram, kEdges + 4 * side) & 0x100) != 0 || (late && rd32(ram, kSaving) == 0)) {
            if (late)
                out(0x2248A0, {0x10D1, 0, 0x100});
            out(0x19C580, {self});
            out.set(kSaving, 1);
            out(0x1A9050, {2});
        }
    } else if (!runs() && out(0x1AD4B0) != 0) {
        if (rd32(ram, kSaving) != 0 && out(0x231730) == 0) {
            if (out(0x231740) == 1) {
                out(0x19B710, {3 * side + out(0x1AD528) + 1});
                wr16(ram, out(0x1AD470, {self, out(0x1AD528)}) + 0x28, 1);
                out(0x1AD6E0, {self, out(0x1AD528)});
            }
            out(0x1AD570);
            ram[kBusy] = 1;
            out(0x1A9FC0);
        }
        if (out(0x1AA060) != 0) {
            for (u32 k = 0; k < 8; k += 4) {
                const u32 f = rd32(ram, kFighters + k);
                out(0x19A2E0, {f, out(0x1AA398, {f})});
            }
            out(0x1AD450, {0});
            out(0x1A8F30);
            out(0x1A9020, {side});
            out(0x198DD0, {0x19});
            out(0x1A9050, {1});
            out(0x1AD4A0, {0});
        }
    }
}

u32 recorder_goes(std::span<u8> ram, u32 keys) {
    if ((keys & 0x100) != 0)
        return 0;
    if (rd16(ram, kRecorder) != 1)
        return 1;
    if ((keys & 0xF0) == 0 && rd32(ram, kTakeOn) == 0) // a take begins when the buttons that started it are up
        wr32(ram, kTakeOn, 1);
    return rd32(ram, kTakeOn);
}

void dummy_buttons(std::span<u8> ram, StepCall call, u32 who, u32 what, u32 held, u32 pressed) {
    const Out out{ram, call};
    constexpr u32 kUp = 0x1000, kDown = 0x4000, kBack = 0x8000, kOn = 0x2000, kDownBack = 0xC000;
    const u32 other = rd32(ram, who + 0x60), state = rd32(ram, who + 0xC8);
    const bool low = (state & 4) != 0;
    const auto hold = [&](u32 v) { wr16(ram, held, u16(v)); };
    const auto press = [&](u32 edge, u32 v) {
        wr16(ram, pressed, u16(edge));
        hold(v);
    };
    const auto far = [&](u32 than) { return F::raw(than) < F::raw(rd32(ram, who + 0x20C)); };
    constexpr u32 k1800 = 0x44E10000, k2000 = 0x44FA0000, k4000 = 0x457A0000;
    // The way +0x196 asks for: 0 none, else the buttons; 4 asks for nothing at all.
    const u32 way = ram[who + 0x196], asked = way == 1 ? kBack : way == 2 ? kUp : way == 3 ? kDownBack : 0;
    const bool late = out.half(who + 0x82) >= 0x2AAA;
    const u32 blow = rd32(ram, other + 0xC0);
    const s32 at = out.half(other + 0x94), first = ram[blow + 0x30], last = ram[blow + 0x31];
    // The other's blow is about to land, or lands.
    const auto lands = [&](bool sooner) {
        if (at < first - 1) {
            const u16 id = rd16(ram, blow + 0x14);
            if (!sooner || (id != 0x250B && id != 0x2565 && id != 0x61CC) || at < first - 2)
                return false;
        }
        return at <= last;
    };
    const u16 height = rd16(ram, other + 0x154);
    const auto now = [&] { return out(0x1AA2E8) == rd32(ram, kFrames) - out(0x1AA348); };
    switch (what) {
    default:
        wr16(ram, pressed, 0);
        hold(0);
        return;
    case 2: case 10: // guards standing
        if (way == 4)
            return;
        hold(asked ? asked : low ? kUp : what == 10 && far(k2000) ? kOn : (state & 8) != 0 ? kDown : (state & 0x101) == 0x101 ? kDown : kDownBack);
        return;
    case 3: case 11: // guards low
        if (way == 4)
            return;
        hold(asked ? asked : low ? kUp : what == 11 && far(k2000) ? kOn : kDownBack);
        return;
    case 4: case 8: case 12: case 13: // stands
        if (way == 4)
            return;
        if (asked)
            hold(asked);
        else if (low && out.half(who + 0x15C) == out.half(rd32(ram, who + 0xC0) + 0x10))
            hold(kUp);
        else if ((what == 12 && far(k2000)) || (what == 13 && far(k4000)))
            hold(kOn);
        else if (what == 8 && !low && late)
            hold(kBack);
        return;
    case 5: case 14: // guards the high blows
        if (asked)
            hold(asked);
        else if (way != 4 && low)
            hold(kUp);
        if (first == 0) {
            if (what == 14 && far(k2000))
                hold(kOn);
        } else if (lands(true) && (height & 0x10) != 0)
            hold(kBack);
        return;
    case 6: case 9: case 15: // guards everything
        if (asked)
            hold(asked);
        else if (way != 4 && low)
            hold(kUp);
        if (first == 0) {
            if (what == 15 && far(k2000))
                hold(kOn);
            else if (what == 9 && !low && late)
                hold(kBack);
        } else if (lands(true)) {
            if ((height & 0x10) != 0)
                hold(kBack);
            else if ((height & 8) != 0)
                hold(kDownBack);
        }
        return;
    case 7: case 16:
        if (low)
            hold(kUp);
        if (first == 0) {
            if (what == 16 && far(k2000))
                hold(kOn);
        } else if (lands(false) && (height & 0x10) != 0)
            hold(kDownBack);
        return;
    case 17: // comes near and throws
        if (low)
            hold(kUp);
        else if (far(k1800))
            hold(kOn);
        else if ((rd32(ram, other + 0xC8) & 0x40) != 0) {
            if ((out(0x2A2538) & 1) != 0)
                press(0x10, 0x30);
            else
                press(0x80, 0xC0);
        }
        return;
    case 18: case 19: case 20: case 21: { // gets up
        if (way == 4)
            return;
        const bool lies = ram[who + 0x261] != 0 || (state & 0x400) != 0;
        const bool lands_soft = what < 20 && (out.flags(who) & 0x400000) != 0 && ram[who + 0x279] == 0;
        if (asked)
            hold(asked);
        else if (lies || lands_soft) {
            if (what == 18)
                press(0x80, 0x90);
            else if (what == 19)
                press(0x40, 0x60);
            else
                hold(what == 20 ? kOn : kBack);
        } else if (low)
            hold(kUp);
        return;
    }
    case 22: case 23: case 24: case 25: case 26: { // two buttons at the move's frame
        constexpr u16 kKeys[5][2] = {{0x80, 0x90}, {0x80, 0xC0}, {0x10, 0x30}, {0x80, 0xA0}, {0x10, 0x50}};
        if (now())
            press(kKeys[what - 22][0], kKeys[what - 22][1]);
        return;
    }
    case 27: { // the computer that hits back
        const bool scripted = out(0x1B3F80, {who}) != 0;
        if (low) {
            hold(kUp);
            return;
        }
        const u32 one = rd32(ram, kFighters);
        const auto open = [&] { return out.half(one + 0x14C) == 0 && (out.flags(one) & 0x20) == 0; };
        const auto any = [&] {
            const u32 edge = out(0x2A2538) & 0xF0;
            wr16(ram, pressed, u16(edge));
            hold(out(0x2A2538) & 0xF0);
        };
        const F gap = F::raw(rd32(ram, who + 0x20C));
        bool close = gap < F::raw(rd32(ram, 0x354BB4));
        if (close && rd32(ram, who + 0x68) == who) {
            if ((out(0x2A2538) & 3) == 0 && open()) {
                any();
                return;
            }
            close = gap < F::raw(rd32(ram, 0x354BB8));
        }
        if (close && scripted && (out(0x2A2538) & 0x1F) == 0 && open()) {
            any();
            return;
        }
        if (F::raw(rd32(ram, 0x354BBC)) < gap && (out(0x2A2538) & 0xF) == 0 && open())
            hold(kOn);
        return;
    }
    }
}

u32 practice_moves_load(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (rd32(ram, kLoaded) != 0 && rd32(ram, kLoaded + 4) != 0)
        return 1;
    for (u32 side = 0; side < 2; side++) {
        const u32 f = rd32(ram, kFighters + 4 * side), asked = kAsked + 4 * side, done = kLoaded + 4 * side;
        const auto line = [&](u32 k) { return out(0x1AD470, {f, k}); };
        if (rd32(ram, done) != 0)
            continue;
        if (rd32(ram, asked) == 0) {
            if (side == 0) {
                out(0x1AC7E8);
                out(0x1AC570, {1});
                out(0x1A90C0, {0});
                out(0x1A9050, {2});
                ram[kBusy] = 0;
                out(0x1AD778);
            }
            const u32 by = ram[f + 0x19D];
            if (by != 1 && (by != 0 || out.half(f + 0x42) != 0x12)) {
                out(0x232018, {kFile, kFileSize, out(0x1AC0C0, {f}), 0, rd16(ram, f + 0x3E)});
                out.set(asked, 1);
                continue;
            }
            out.set(asked, 1);
            out.set(done, 1);
        } else if (out(0x231730) == 0) {
            out.set(done, 1);
            const bool good = out(0x231740) == 1;
            for (u32 k = 0; k < 3; k++) {
                u16 on = 0xFFFF;
                if (good) {
                    const u32 from = kFile + kFileMove * k, set = 3 * side + k + 1, length = rd16(ram, from + 0x26);
                    out(0x1AD670, {f, k, from});
                    out.set(rd32(ram, kEntries) + 0x70 * set + 0x10 * side + 0x50, length);
                    for (u32 i = 0; i < length; i++)
                        out.set(rd32(ram, kTakes) + 0xB9A0 * set + 0x5CD0 * side + 4 * i, rd32(ram, from + 0x2C + 4 * i));
                    if (length != 0)
                        on = 1;
                }
                wr16(ram, line(k) + 0x28, on);
            }
        }
    }
    return rd32(ram, kLoaded) != 0 && rd32(ram, kLoaded + 4) != 0;
}

void practice_moves_save(std::span<u8> ram, StepCall call, u32 who, u32 sp) {
    const Out out{ram, call};
    const u32 file = out(0x205F80), side = rd16(ram, who + 0x3E) & 1, text = sp, clock = sp + 0x40;
    for (u32 k = 0; k < 3; k++) {
        u16 numbers[6];
        numbers[0] = u16(out(0x1AA150));
        numbers[1] = u16(ee::to_int(out(0x1AA110)));
        numbers[2] = u16(out(0x1AA130));
        numbers[3] = u16(out(0x1AA170));
        numbers[4] = u16(out(0x1AA2E8));
        numbers[5] = u16(out(0x1AA308));
        out(0x19AC20);
        for (u32 i = 0; i < 24; i += 4)
            out.set(text + i, 0);
        const bool taken = k == out(0x1AD528);
        const u32 entry = rd32(ram, kEntries) + (taken ? 0 : 0x70 * (3 * side + k + 1)) + 0x10 * side + 0x50;
        u32 length = rd16(ram, entry), buttons = rd32(ram, entry + 4);
        if (taken) { // the one just recorded is named after the day and the hour
            const u32 disc = out(0x222940);
            for (u32 i = 0; i < 8; i += 4)
                out.set(clock + i, rd32(ram, disc + i));
            if (ram[clock] == 0) {
                out(0x296380, {clock});
                out(0x2A2A00, {text, 0x309F40, ram[clock + 6], ram[clock + 5], ram[clock + 7], ram[clock + 3], ram[clock + 2]});
            } else
                out(0x2A2A00, {text, 0x309F60});
            out(0x1AD6C0, {who, text});
            length = rd16(ram, entry), buttons = rd32(ram, entry + 4);
        } else {
            out(0x22B1C0, {text, rd32(ram, out(0x1AD470, {who, k}) + 0xC)});
            if (out.half(out(0x1AD470, {who, k}) + 0x28) == -1) {
                length = buttons = 0;
                out.set(entry, 0);
            }
        }
        const u32 to = file + kFileMove * k;
        for (u32 i = 0; i < 24; i += 4)
            out.set(to + i, rd32(ram, text + i));
        for (u32 i = 0; i < 6; i++)
            wr16(ram, to + 0x18 + 2 * i, numbers[i]);
        wr16(ram, to + 0x24, 0);
        wr16(ram, to + 0x26, u16(length));
        out.set(to + 0x28, buttons);
        for (s32 i = 0; i < out.word(entry); i++)
            out.set(to + 0x2C + 4 * u32(i), rd32(ram, rd32(ram, entry + 4) + 4 * u32(i)));
    }
    const u32 name = out(0x1AC0C0, {who}), one = rd32(ram, kFighters), player = ram[one + 0x19D] != 0 ? rd32(ram, kFighters + 4) : one;
    out(0x231FA8, {file, kFileSize, name, 0, rd16(ram, player + 0x3E)});
}

void card_work_names(std::span<u8> ram, StepCall call, u32 work, u32 data, u32 size, u32 name, u32 number, u32 port) {
    const Out out{ram, call};
    out.set(work + 0xE0, data);
    out.set(work + 0xE4, size);
    out.set(work + 0x180, 1u << (port & 31));
    out.set(work + 0x18, 2);
    out(0x2A2A00, {work + 0x5C, 0x31F4A0, 0x31F480, 0x357250, name}); // the folder, and the same name inside
    out(0x2A2A00, {work + 0x1C, 0x357228, work + 0x5C});
    out.set(work + 0xDC, out(0x231858, {work + 0x9C, name, number}));
}

u32 card_name(std::span<u8> ram, StepCall call, u32 to, u32 name) {
    const Out out{ram, call};
    const u32 title = out(0x222650, {out(0x1E2FF8, {out(0x1E3080, {name})})}), entry = 0x31F438 + 12 * out(0x197C80);
    out(0x2A2A00, {to, 0x357240, rd32(ram, entry + 4), rd32(ram, entry + 8), title});
    return u32(s32(s8(ram[entry])));
}

u32 card_moves_start(std::span<u8> ram, StepCall call, const u32* a, u32 kind, u32 wait) {
    const Out out{ram, call};
    constexpr u32 kWork = 0x1CD58C0;
    if (ram[kWork] != 0)
        return 0;
    out(0x2319F8, {kWork, a[0], a[1], a[2], a[3], a[4]});
    out(0x231AB0, {kWork, kind, wait});
    return 1;
}

void practice_lines_open(std::span<u8> ram, StepCall call, u32 list) {
    const Out out{ram, call};
    constexpr u32 kGroups = 0x1CE60D0, kGroup = 0x3C, kOne = 0x1CE6200, kMarks = 0x1CE6240, kDigits = 0x1CE62A8, kHitDigits = 0x1CE62D0, kPlaces = 0x1CE6300;
    out.set(0x357AEC, list);
    if (list == 0)
        return;
    out.set(kOne + 0x28, 0);
    out.set(kMarks + 0x28, 0);
    for (u32 k = 0; k < 5; k++)
        out.set(kGroups + kGroup * k + 0x28, 0);
    const auto add = [&](u32 to, u32 o, u32 most) {
        if (const u32 n = rd32(ram, to + 0x28); n < most) {
            out.set(to + 0x30 + 4 * n, o);
            out.set(to + 0x28, n + 1);
        }
    };
    const s32 all = out.word(list + 0x28);
    out.set(list + 0x28, 0);
    for (s32 k = 0; k < all; k++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * u32(k));
        const s32 id = out.word(o + 0x54);
        const s32 ten = id - 0xF0;
        if (ten >= 0 && ten < 50 && ten % 10 < 3) { // five threes, drawn larger
            out.set(o + 0x58, 2);
            add(kGroups + kGroup * u32(ten / 10), o, 3);
        } else if (id >= 0x122 && id < 0x136) {
            out(0x236CD8, {o});
            out.set((id < 0x12C ? kDigits - 4 * 0x122 : kHitDigits - 4 * 0x12C) + 4 * u32(id), o);
        } else if (id == 1000) {
            out.set(o + 0x48, rd32(ram, 0x355AA4));
            add(kOne, o, 1);
        } else {
            const bool mark = id == 0xD2 || (id >= 0xDC && id < 0xE2) || (id >= 0xE6 && id < 0xEB) || id == 0x136;
            out(0x236CD8, {o});
            wr16(ram, o + 0x52, 0);
            add(mark ? kMarks : list, o, mark ? 13 : ~0u);
        }
    }
    for (u32 k = 0; k < 5; k++)
        for (s32 i = 0, n = out.word(kGroups + kGroup * k + 0x28); i < n; i++) {
            const u32 o = rd32(ram, kGroups + kGroup * k + 0x30 + 4 * u32(i));
            u32 part = o + 0x60;
            for (s32 g = out.word(o + 0xC); g > 0; g--) {
                const u32 prims = rd32(ram, part + 8);
                const s32 count = out.word(part);
                for (s32 p = 0; p < count; p++)
                    out(0x1D4D78, {prims + 0x40 * u32(p) + 0x10, prims + 0x40 * u32(p) + 0x10, 0x329E50});
                part = prims;
                for (s32 p = 0; p < count; p++)
                    part += 16 * rd32(ram, part + 4) + 0x30;
            }
        }
    for (u32 k = 0; k < 2; k++) {
        const u32 o = out(0x2358F8, {kMarks, k ? 0xE6u : 0xDCu});
        for (u32 i = 0; i < 16; i += 4)
            out.set(kPlaces + 16 * k + i, rd32(ram, o + 0x40 + i));
    }
}

void figure_copy(std::span<u8> ram, StepCall call, u32 to, u32 from) {
    const Out out{ram, call};
    const auto same = [&](u32 k) { out.set(to + k, rd32(ram, from + k)); };
    for (u32 k : {0x17Cu, 0x180u, 0x184u, 0x1D4u})
        out.set(to + k, 0);
    out.set(to + 0x174, rd32(ram, from + 0x170));
    same(0x188);
    const u32 joints = rd32(ram, to + 0x18C), source = rd32(ram, from + 0x18C);
    for (u32 k = 0; k < rd32(ram, to + 0x178); k++)
        for (u32 part : {0u, 0x40u})
            out(0x1D5990, {joints + 0x90 * k + part, source + 0x90 * k + part});
    out.set(joints + 0x80, rd32(ram, from + 0x188));
    for (u32 k : {0x1A8u, 0x1ACu, 0x1D8u, 0x1DCu, 0x1E0u})
        same(k);
    for (u32 k = 0; k < 0x170; k += 4)
        same(k);
}

void figure_swap(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kIn = 0x2C7A20, kNext = kIn + 4, kWho = kIn + 8, kKeep = kIn + 0xC, kKeepTime = kIn + 0x10, kSpare = kIn + 0x14;
    const auto pose = [&] {
        for (u32 k = 0; k < 8; k += 4)
            for (u32 addr : {0x182430u, 0x1833D0u, 0x182B08u, 0x1A7228u})
                out(addr, {rd32(ram, kFighters + k)});
    };
    const auto fighter = [&] { return rd32(ram, kFighters + 4 * rd32(ram, kWho)); };
    const auto real = [&](u32 f) { return rd32(ram, rd32(ram, f + 0xF08) + 0x170) != 99; };
    if (out.word(kWho) != -1 && rd32(ram, kIn) == 0)
        if (const u32 f = fighter(); real(f)) {
            out.set(kKeepTime, rd32(ram, f + 0xDB0));
            out.set(kKeep, rd32(ram, f + 0xF08));
            const u32 spare = rd32(ram, kSpare);
            out(0x20D6A0, {spare, rd32(ram, f + 0xF08)});
            out.set(f + 0xF08, spare);
            out.set(f + 0xDB0, (F::raw(rd32(ram, spare + 0x1E4)) * F::raw(rd32(ram, 0x355458))).bits);
            out.set(kIn, 1);
            out(0x233328);
            out(0x20DD78);
            pose();
            out(0x18CAF8, {1});
            const u32 side = rd16(ram, f + 0x3C);
            for (u32 addr : {0x248058u, 0x248078u, 0x246EB8u})
                out(addr, {side, 0});
        }
    if (const u32 next = rd32(ram, kNext); next != ~0u) {
        out.set(kWho, next);
        out(0x20DD78);
        out.set(kNext, ~0u);
        return;
    }
    if (out.word(kWho) != -1) {
        if (rd32(ram, kIn) != 0)
            if (const u32 f = fighter(); !real(f)) {
                out.set(f + 0xF08, rd32(ram, kKeep));
                out.set(f + 0xDB0, rd32(ram, kKeepTime));
                out.set(kWho, ~0u);
                out.set(kIn, 0);
                out(0x20DDB0);
                pose();
                out(0x18CAF8, {1});
                out(0x233328);
                out(0x20D3F8);
            }
        out.set(kIn, 0);
    }
    out(0x20DDB0);
    out.set(kNext, ~0u);
}

} // namespace t4r::fight
