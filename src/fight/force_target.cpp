// Tekken Force's targets (J8.5), ported from docs/specs/tekken_force.md §2.

#include "fight/force_target.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kFighters = 0x2A9420, kEnemy = 0xF20;
constexpr u32 kNearest = 0x3577F8, kPicked = 0x3577FC, kBehind = 0x357800; // the last: a target a wall hides
constexpr u32 kOne = 0x3F800000, kTwoThousand = 0x44FA0000, kThousand = 0x447A0000;
constexpr u32 kFloorBit = 0x80000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    s32 count() const { return s32((*this)(0x1B9DF8)); }
    u32 enemy(u32 k) const { return (*this)(0x1B9E08, {k}); }
    bool marker(u32 who) const { return (*this)(0x25C0F0, {who}) != 0; } // the stand-in that marks a place
};

F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F lit(u32 bits) { return F::raw(bits); }
u32 target(ByteSpan ram, u32 self) { return rd32(ram, self + 0x68); }
u32 rival(ByteSpan ram, u32 self) { return rd32(ram, kFighters + 4 * ((rd16(ram, self + 0x3E) + 1u) & 1)); }
void copy16(std::span<u8> ram, u32 to, u32 from) {
    for (u32 b = 0; b < 16; b += 4)
        wr32(ram, to + b, rd32(ram, from + b));
}
F far(F x, F z) { return ee::sqrt(x * x + z * z); }
F apart(ByteSpan ram, u32 a, u32 b) { // on the floor
    return far(real(ram, a) - real(ram, b), real(ram, a + 8) - real(ram, b + 8));
}

bool alive(ByteSpan ram, u32 who) { return ram[who + 0x19B] != 0 && s32(rd32(ram, who + 0x6BC)) > 0; }
bool around(ByteSpan ram, u32 who) { return rd32(ram, who + 0x4C) == 6 || rd32(ram, who + 0x4C) == 0; }
bool fallen(ByteSpan ram, u32 who) { return ram[who + 0x19B] != 0 && rd16(ram, who + 0x27E) < 60; }
// Just out, high above, and close on the floor: not there yet.
bool dropping(ByteSpan ram, u32 who, u32 self, u32 within) {
    return rd16(ram, who + 0x2E4) < 60 && lit(kThousand) <= real(ram, who + 0xE04) - real(ram, self + 0xE04) &&
           real(ram, who + 0x20C) < real(ram, within);
}
bool on_floor_move(ByteSpan ram, u32 self) { return (rd32(ram, rd32(ram, self + 0xC0) + 0x28) & kFloorBit) != 0; }

// The way from one to another, 0x10000 a turn, from whole coordinates.
s32 heading(const Out& out, u32 from, u32 to, u32 scale) {
    const F x = ee::int_to_f(ee::to_int(real(out.ram, to + 0xE00) - real(out.ram, from + 0xE00)));
    const F z = ee::int_to_f(ee::to_int(real(out.ram, to + 0xE08) - real(out.ram, from + 0xE08)));
    return s16(ee::to_int(F::raw(out(0x297EA8, {}, {x.bits, z.bits})) * real(out.ram, scale)));
}

// The rival, then the enemies.
template <class Each> void everyone(const Out& out, u32 self, s32 count, u32 enemies, Each&& each) {
    const u32 first = rival(out.ram, self);
    for (s32 k = 0; k < count + 1; k++)
        if (!each(k == 0 ? first : enemies + kEnemy * u32(k - 1)))
            return;
}

} // namespace

u32 vec_apart(ByteSpan ram, u32 a, u32 b, bool height) {
    const F x = real(ram, a) - real(ram, b), z = real(ram, a + 8) - real(ram, b + 8);
    F sum = x * x;
    if (height) {
        const F y = real(ram, a + 4) - real(ram, b + 4);
        sum = ee::madd(sum, y, y);
    }
    return ee::sqrt(ee::madd(sum, z, z)).bits;
}

void force_nearest(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const s32 count = out.count();
    wr32(ram, kNearest, 0);
    u32 near = 0;
    for (s32 k = 0; k < count; k++) {
        const u32 who = out.enemy(u32(k));
        if (k == 0 || real(ram, who + 0x20C) < real(ram, near + 0x20C))
            near = who;
    }
    if (count > 0 && s32(rd32(ram, near + 0x6BC)) > 0)
        wr32(ram, kNearest, near);
}

u32 force_pick_nearest(std::span<u8> ram, StepCall call, u32 self) {
    const Out out{ram, call};
    const s32 count = out.count();
    F least = real(ram, 0x3560C8);
    const u32 enemies = out.enemy(0);
    u32 pick = out(0x25C0C0);
    everyone(out, self, count, enemies, [&](u32 who) {
        if (alive(ram, who) && around(ram, who) && target(ram, self) != who && !dropping(ram, who, self, 0x354F7C) &&
            real(ram, who + 0x20C) < least) {
            least = real(ram, who + 0x20C);
            pick = who;
        }
        return true;
    });
    return pick;
}

u32 force_pick_ahead(std::span<u8> ram, StepCall call, u32 self) {
    const Out out{ram, call};
    const s32 count = out.count();
    const u32 enemies = out.enemy(0);
    const s32 now = heading(out, self, target(ram, self), 0x354F80);
    u32 pick = 0, least = 0xFFFF;
    everyone(out, self, count, enemies, [&](u32 who) {
        if (!alive(ram, who) || !around(ram, who) || !(real(ram, who + 0x20C) <= lit(kTwoThousand)) || target(ram, self) == who ||
            dropping(ram, who, self, 0x354F84))
            return true;
        s32 turn = s16(heading(out, self, who, 0x354F88) - now);
        if (turn < 0)
            turn = ~turn;
        if (turn < 0x3FFF && u32(turn) < least) {
            least = u32(turn);
            pick = who;
        }
        return true;
    });
    return pick != 0 ? pick : out(0x1B2F60, {self});
}

u32 force_pick_turn(std::span<u8> ram, StepCall call, u32 self, bool other_way) {
    const Out out{ram, call};
    const s32 count = out.count();
    const u32 enemies = out.enemy(0);
    const s32 now = heading(out, self, target(ram, self), 0x354F8C);
    u32 last = 0, first = 0, most = 0, least = 0xFFFF;
    everyone(out, self, count, enemies, [&](u32 who) {
        if (!alive(ram, who) || !around(ram, who) || !(real(ram, who + 0x20C) <= real(ram, 0x354F90)) || target(ram, self) == who ||
            dropping(ram, who, self, 0x354F94))
            return true;
        const u32 turn = u16(heading(out, self, who, 0x354F98) - now);
        if (most < turn) {
            most = turn;
            last = who;
        }
        if (turn < least) {
            least = turn;
            first = who;
        }
        return true;
    });
    if (last == 0)
        last = out(0x1B3108, {self});
    if (first == 0)
        first = out(0x1B3108, {self});
    return other_way ? first : last;
}

s32 force_count_near(std::span<u8> ram, StepCall call, u32 self) {
    const Out out{ram, call};
    const s32 count = out.count();
    const u32 enemies = out.enemy(0);
    s32 many = 0;
    everyone(out, self, count, enemies, [&](u32 who) {
        many += alive(ram, who) && !dropping(ram, who, self, 0x354F78);
        return true;
    });
    return many;
}

void force_face_goal(std::span<u8> ram, StepCall call, u32 self, u32 sp) {
    const Out out{ram, call};
    out(0x25C118, {sp});
    const u32 marker = out(0x25C108);
    wr32(ram, self + 0x68, marker);
    copy16(ram, marker + 0xE00, sp);
}

s32 force_ways_near(std::span<u8> ram, StepCall call, u32 list, u32 from, u32 sp, F within) {
    const Out out{ram, call};
    const u32 force = out(0x25C020);
    u32 way = rd32(ram, force + 0x1B5C), to = force + 0x1D60;
    wr32(ram, list, to);
    s32 many = 0;
    for (s32 left = s32(rd32(ram, force + 0x1D5C)); left > 0; left--, way += 16) {
        wr32(ram, sp, rd32(ram, way));
        wr32(ram, sp + 4, rd32(ram, from + 4));
        wr32(ram, sp + 8, rd32(ram, way + 8));
        wr32(ram, sp + 12, kOne);
        if (!(F::raw(out(0x1D4800, {sp, from})) < within))
            continue;
        copy16(ram, to, sp);
        to += 16;
        if (++many == 5)
            break;
    }
    return many;
}

void force_face_way(std::span<u8> ram, StepCall call, u32 self, u32 to, u32 sp) {
    const Out out{ram, call};
    const u32 at = self + 0xE00;
    F least = real(ram, 0x3560C4);
    const F between = apart(ram, at, to);
    wr32(ram, sp + 0x10, 0);
    for (u32 b = 0; b < 12; b += 4)
        wr32(ram, sp + b, ((real(ram, at + b) + real(ram, to + b)) * lit(0x3F000000)).bits);
    wr32(ram, sp + 12, kOne);
    const s32 many = s32(out(0x25C390, {sp + 0x10, sp}, {(between + between).bits}));
    u32 pick = to;
    for (s32 k = 0; k < many; k++) {
        const u32 way = rd32(ram, sp + 0x10) + 16 * u32(k);
        if (out(0x1B9C00, {self, way}) != 0)
            continue;
        const F mine = apart(ram, at, way), its = apart(ram, to, way);
        if (real(ram, 0x354F74) < mine && its < least) {
            least = its;
            pick = way;
        }
    }
    copy16(ram, target(ram, self) + 0xE00, pick);
}

void force_target_step(std::span<u8> ram, StepCall call, u32 self, u32 sp) {
    const Out out{ram, call};
    const u32 other = rival(ram, self), then = rd32(ram, self + 0x334), at = self + 0xE00;
    const u32 kind = rd16(ram, self + 0x324) & 0x3C00;
    const bool busy = rd16(ram, self + 0x14C) != 0 || (then != 0 && (kind == 0x1C00 || kind == 0x1800));
    const bool held = busy || (then != 0 && (rd32(ram, then + 0x28) & kFloorBit) != 0);
    const u32 pad = rd16(ram, self + 0x6CE);
    u32 pick = 0;
    if (!on_floor_move(ram, self) && !busy && (pad & 0x1800) != 0) {
        pick = out(0x1B33C8, {self, u32((pad & 0x800) != 0)});
    } else {
        const s32 count = out.count();
        const u32 enemies = out.enemy(0);
        const auto lost = [&] { return fallen(ram, target(ram, self)) || held; };
        bool someone = false;
        if ((out.marker(target(ram, self)) || (!out.marker(target(ram, self)) && !lost())) && rd32(ram, kPicked) == 0 &&
            rd32(ram, kBehind) == 0 && !on_floor_move(ram, self))
            everyone(out, self, count, enemies, [&](u32 who) {
                someone = alive(ram, who) && !dropping(ram, who, self, 0x354F9C) && around(ram, who);
                return !someone;
            });
        if (someone) {
            pick = out(0x1B3108, {self});
        } else if (!out.marker(target(ram, self)) && !lost() && !on_floor_move(ram, self) && rd32(ram, kPicked) == 0) {
            pick = out(0x25C108);
            out(0x25C118, {sp + 0x50});
            copy16(ram, pick + 0xE00, sp + 0x50);
        }
    }
    constexpr u32 kNoWalls = 14; // the stage where nothing hides anyone
    if (pick != 0 && s32(rd32(ram, other + 0x6BC)) > 0) {
        wr32(ram, kPicked, pick);
        if (!out.marker(pick) && target(ram, self) != pick && (rd64(ram, self + 0x6C8) & 0x1800000000000000u) != 0)
            out(0x2248A0, {0x1112, 0, 0x100});
        bool hidden = false;
        if (!out.marker(pick)) {
            const F gap = apart(ram, at, pick + 0xE00);
            hidden = lit(kTwoThousand) < gap && gap < real(ram, 0x354FA0) && out(0x1B9C00, {self, pick + 0xE00}) != 0 &&
                     out(0x197A98) != kNoWalls;
        }
        if (hidden) {
            wr32(ram, kBehind, pick);
            wr32(ram, self + 0x68, out(0x25C108));
            wr32(ram, kPicked, 0);
            out(0x1B2BA0, {self, rd32(ram, kBehind) + 0xE00});
        } else if (rd16(ram, self + 0x15C) == rd16(ram, rd32(ram, self + 0xC0) + 0x10)) { // a move has ended
            wr32(ram, self + 0x68, pick);
            wr32(ram, kPicked, 0);
            wr32(ram, kBehind, 0);
        }
    }
    const u32 behind = rd32(ram, kBehind);
    if (behind != 0) {
        if (out(0x1B9C00, {self, behind + 0xE00}) != 0) {
            out(0x1B2BA0, {self, behind + 0xE00});
            return;
        }
        if (rd32(ram, kPicked) == 0)
            wr32(ram, kPicked, behind);
        wr32(ram, kBehind, 0);
        return;
    }
    if (!out.marker(target(ram, self)) && out(0x197A98) != kNoWalls) {
        const u32 who = target(ram, self);
        const F gap = apart(ram, at, who + 0xE00);
        if (!(lit(kTwoThousand) < gap) || !(gap < real(ram, 0x354FA4)) || out(0x1B9C00, {self, who + 0xE00}) == 0)
            return;
        wr32(ram, kBehind, target(ram, self));
        const u32 marker = out(0x25C108);
        wr32(ram, self + 0x68, marker);
        out(0x1B2BA0, {self, marker + 0xE00});
        return;
    }
    if (out.marker(target(ram, self)) && out(0x1B2DE8, {self}) == 0)
        out(0x1B2F20, {self});
}

void force_target_landed(std::span<u8> ram, StepCall call, u32 self) {
    const u32 then = rd32(ram, self + 0x334), kind = rd16(ram, self + 0x324) & 0x3C00, picked = rd32(ram, kPicked);
    if (picked == 0 || on_floor_move(ram, self) || (then != 0 && (rd32(ram, then + 0x28) & kFloorBit) != 0) || kind == 0x1C00 || kind == 0x1800)
        return;
    wr32(ram, self + 0x68, fallen(ram, picked) ? picked : Out{ram, call}(0x1B3108, {self}));
    wr32(ram, kPicked, 0);
}

void force_target_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    u32 self = rd32(ram, kFighters);
    if (ram[self + 0x19D] != 0)
        self = rd32(ram, kFighters + 4);
    out(0x1B3E40);
    out(0x1B36C0, {self});
    if (out(0x25C590) != 0)
        wr16(ram, self + 0x2CA, 600);
    const s32 left = s32(rd32(ram, 0x357808));
    if (left > 0) {
        wr32(ram, 0x357808, u32(left - 1));
        if (left == 1)
            wr32(ram, 0x357804, 0);
    }
}

void scene_collect(std::span<u8> ram, StepCall call, u32 which, u32 probe, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kFound = 0x2C5600;
    const u32 root = out(0x209E38, {which});
    wr32(ram, kFound + 0x814, 0);
    wr32(ram, kFound + 0x7F8, kFound);
    copy16(ram, kFound + 0x800, probe + 0x30);
    out(0x1D5990, {sp, root});
    wr32(ram, sp + 0x40, probe);
    out(rd32(ram, 0x2C5040 + 4 * rd32(ram, probe + 0x70)), {rd32(ram, root + 0x44), sp});
    out(0x1951C8, {out(0x209E58, {which}), probe});
}

bool force_quad_between(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 quad, u32 sp) {
    const Out out{ram, call};
    const u32 a = sp, b = sp + 0x10, hit = sp + 0x20, gap = sp + 0x30, face = sp + 0x40, way = sp + 0x60;
    for (u32 k = 0; k < 4; k++)
        wr32(ram, sp + 0x50 + 4 * k, quad + 16 * k);
    copy16(ram, a, from);
    copy16(ram, face, quad + 0x40);
    copy16(ram, b, to);
    wr32(ram, face, (-real(ram, face)).bits);
    wr32(ram, b + 4, 0x42C80000); // both 100 high
    wr32(ram, a + 4, 0x42C80000);
    wr32(ram, face + 4, 0);
    wr32(ram, face + 8, (-real(ram, face + 8)).bits);
    wr32(ram, face + 12, kOne);
    out(0x1D4E90, {face, face});
    const auto side = [&](u32 point) {
        out(0x1D4D38, {gap, quad, point});
        wr32(ram, gap + 4, 0);
        return F::raw(out(0x1D4F78, {face, gap}));
    };
    const F one = side(a);
    if (!(one * side(b) <= F()))
        return false;
    out(0x1D4D38, {way, b, a});
    wr32(ram, way + 12, kOne);
    out(0x1D4E90, {way, way});
    if (F::raw(out(0x1D4F78, {face, way})) == F())
        return false;
    out(0x1B7678, {hit, face, quad, b, a});
    return out(0x1B74F8, {quad, face, hit}) != 0;
}

u32 force_wall_between(std::span<u8> ram, StepCall call, u32 self, u32 to, u32 sp) {
    const Out out{ram, call};
    const u32 at = self + 0xE00, middle = sp + 0x80, found = 0x2C5600;
    const F half = lit(0x3F000000);
    out(0x1D59D8, {middle});
    wr32(ram, middle + 0x34, 0);
    wr32(ram, middle + 0x3C, kOne);
    wr32(ram, middle + 0x30, ((real(ram, at) + real(ram, to)) * half).bits);
    wr32(ram, middle + 0x38, ((real(ram, at + 8) + real(ram, to + 8)) * half).bits);
    const F reach = apart(ram, at, to) * half;
    out(0x1D5990, {sp, middle});
    wr32(ram, sp + 0x40, reach.bits);
    wr32(ram, sp + 0x70, 2); // a ball
    out(0x1952B0, {0, sp});
    for (u32 item = found; item != rd32(ram, found + 0x7F8); item += 8) {
        const u32 body = rd32(ram, item), kind = rd32(ram, body + 0x40), quads = rd32(ram, body + 0x44);
        if (kind != 3 && kind != 9)
            continue;
        const s32 many = s32(rd32(ram, quads + (kind == 3 ? 0x10 : 0)));
        const u32 first = quads + (kind == 3 ? 0x20 : 0x10);
        for (s32 k = 0; k < many; k++)
            if (const u32 hit = out(0x1B96E8, {at, to, first + 0x50 * u32(k)}); hit != 0)
                return hit;
    }
    return 0;
}

void force_push_apart(std::span<u8> ram, StepCall call, u32 one, u32 two, u32 sp) {
    const Out out{ram, call};
    const s32 count = out.count();
    u32 who = out.enemy(0);
    const u32 self = ram[one + 0x19D] != 0 ? two : one;
    for (s32 k = 0; k < count; k++, who += kEnemy) {
        const bool thrown = rd16(ram, self + 0x14C) != 0 || rd16(ram, who + 0x14C) != 0;
        const bool together = (thrown && ram[self + 0x188] != 0 && ram[who + 0x188] != 0) ||
                              ((ram[self + 0x193] != 0 || ram[who + 0x193] != 0) && target(ram, self) == who);
        const u32 push = sp, spot = sp + 0x10, at = who + 0xE00;
        if (!together && rd32(ram, who + 0x4C) != 6)
            continue;
        for (u32 b = 0; b < 12; b += 4)
            wr32(ram, spot + b, rd32(ram, who + b));
        wr32(ram, spot + 12, 0);
        const u32 height = rd32(ram, at + 4);
        if (together) { // the longer of the two pushes, on the floor, moves the enemy
            const auto length = [&](u32 p) { return far(real(ram, p + 0x650), real(ram, p + 0x658)); };
            const u32 from = length(who) < length(self) ? self : who;
            copy16(ram, push, from + 0x650);
            wr32(ram, push + 4, 0);
        } else {
            copy16(ram, push, who + 0x650);
        }
        wr32(ram, push + 12, 0);
        out(0x1D4CF8, {at, at, push});
        if (!together)
            wr32(ram, at + 4, height);
        out(0x1D4CF8, {spot, spot, push});
        wr32(ram, who, rd32(ram, spot));
        wr32(ram, who + 8, rd32(ram, spot + 8));
    }
}

} // namespace t4r::fight
