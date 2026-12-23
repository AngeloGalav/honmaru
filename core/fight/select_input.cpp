#include "fight/select_input.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kKind = 0x2A8BF8;            // the game kind (u32)
constexpr u32 kTeamFlag = 0x2A8C06;        // u8
constexpr u32 kCells = 0x30F078;           // 20 cells of {u16 slot, u8 up, down, left, right}
constexpr u32 kEdge = 0x356028, kPulse = 0x356030; // per port (input.md)
constexpr u32 kFrameCounter = 0x356018;    // 0x197C90
constexpr u32 kUnlocked = 0x35789C;        // 0x1E2DD8's mask
constexpr u32 kPlaying = 0x357D84;         // 0x197BF0, per port

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

void sfx(const Out& out, u32 n) { out(0x2248A0, {n, 0, 0x100}); }

s32 bit(u32 w, int b) { return s32((w >> b) & 1); }

u8 state(std::span<const u8> ram, u32 Q) { return ram[Q + 0x20]; }
void next(std::span<u8> ram, u32 Q, u8 v) { ram[Q + 0x21] = v; }
s32 port(std::span<const u8> ram, u32 Q) { return s32(s8(ram[Q + 0x23])); }

u32 cell_slot(std::span<const u8> ram, u32 cell) { return rd16(ram, kCells + 6 * cell); }

// "Step j" of §8.4: the costume after j when j's file is already taken.
u32 step_costume(u32 slot, u32 j) {
    const s32 s = s32(slot);
    if (s >= 7 && s < 9)
        return j == 2 ? 0 : (j ^ 1);
    if (s == 0xF)
        return j ^ 1;
    return (j + 1) & 1;
}

} // namespace

void select_mode_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 P = out(0x1E4FD8);
    const u32 S = out(0x1E4FE8);
    if (out(0x1DE0E8) != 0)
        return;
    switch (out(0x197A28)) {
    case 0:
        out(0x1A8F30);
        wr32(ram, S + 0x90, out(0x1978A0) == 6 ? 0 : 1);
        if (rd32(ram, kKind) == 4)
            ram[kTeamFlag] = 0;
        out(0x221DD0);
        out(0x250C38);
        out(0x26BD18);
        if (out(0x201BA0) == 0)
            return;
        if (out(0x222938) != 0)
            return;
        out(0x22A030, {0});
        out(0x1E47A0, {S, P});
        out(0x1E36B8, {S, P, 1});
        out(0x1F7410);
        out(0x1FE3C8);
        out(0x225348, {rd32(ram, kKind)});
        out(0x224C60, {1});
        out(0x224B58, {2});
        out(0x197A18, {1});
        break;
    case 1:
        if (out(0x1F74D8) != 0 && out(0x1FE498) != 0 && out(0x2253C8, {rd32(ram, kKind)}) != 0) {
            out(0x1F7538);
            out(0x1F6B88);
            out(0x1FE520);
            out(0x197660, {0x24});
            out(0x197A18, {2});
            wr32(ram, S + 0xC, 0x2D);
            out(0x225418, {rd32(ram, kKind)});
            if (rd32(ram, S + 0x8C) == 0) {
                out(0x222F60, {0});
                out(0x222EF0, {0});
            }
            out(0x1E4FB0, {0});
        }
        break;
    case 2:
        if (out(0x1E4680, {S, P}) == 0) {
            if (s32(rd32(ram, S + 8)) > 0)
                wr32(ram, S + 8, rd32(ram, S + 8) - 1);
        } else if (out(0x2025C0, {0}) != 0 && out(0x2025C0, {1}) != 0) {
            out(0x197A18, {3});
        }
        out(0x1E36B8, {S, P, 0});
        out(0x1F7288, {P, P + 0x68, rd32(ram, S + 8)});
        out(0x1FE668);
        break;
    case 3: {
        out(0x1F7288, {P, P + 0x68, rd32(ram, S + 8)});
        out(0x1FE668);
        const s32 t = s32(rd32(ram, S + 0xC)) - 1;
        wr32(ram, S + 0xC, u32(t));
        if (t < 0)
            out(0x197A18, {4});
        break;
    }
    case 4:
        out(0x1E48A0, {S, P});
        out(0x1F7670);
        out(0x1FE5B8);
        out(0x222F80, {0xFFFFFFFFu, 0x78, 0});
        out(0x197888, {4, 0});
        break;
    default:
        break;
    }
    if (s32(out(0x197A28)) > 1) {
        out(0x1E30D8, {S, P});
        if (ram[0x2A8BFD] != 0)
            out(0x1E30E0);
    }
}

u32 select_players_frame(std::span<u8> ram, StepCall call, u32 S, u32 P) {
    const Out out{ram, call};
    for (u32 i = 0; i < 2; i++)
        out(0x1E3810, {P + 0x68 * i});
    for (u32 i = 0; i < 2; i++)
        ram[P + 0x68 * i + 0x22] = u8(out(0x1E4070, {S, P + 0x68 * i, P + 0x68 * (1 - i)}));
    for (u32 i = 0; i < 2; i++)
        out(0x1E3C68, {P + 0x68 * i});
    out(0x1E34F8, {S, P, 0});
    out(0x1E34F8, {S, P + 0x68, 1});
    return ram[P + 0x22] != 0 && ram[P + 0x8A] != 0 ? 1 : 0;
}

u32 select_player_step(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 O) {
    const Out out{ram, call};
    const s32 c = port(ram, Q);
    const u32 e = rd32(ram, kEdge + 4 * u32(c));
    const u32 p = rd32(ram, kPulse + 4 * u32(c));
    const u8 st = state(ram, Q);
    if (st >= 16)
        return 0;
    const u32 cu = u32(c);

    // States 2 and 3 after the decision (§8.3, "decided").
    auto decided = [&]() {
        const u32 k = rd32(ram, kKind);
        if (ram[kTeamFlag] == 0) {
            const u32 f = rd32(ram, Q + 0x10);
            switch (k) {
            case 0:
            case 5:
                out(0x1E8950, {kKind, f});
                out(0x1E3C28, {O, out(0x1E7AF8, {f, 0})});
                break;
            case 2:
                out(0x1E9438, {kKind, f});
                out(0x1E3C28, {O, out(0x1E7AF8, {f, 0})});
                break;
            case 3:
                out(0x1E8E10, {kKind});
                break;
            case 6:
                out(0x1E98E8, {kKind});
                break;
            case 9:
                out(0x1E9728, {kKind, f});
                break;
            default:
                break;
            }
        }
        const u32 k2 = rd32(ram, kKind);
        if (k2 < 11) {
            if (k2 == 4)
                next(ram, Q, 0xD);
            else if (k2 == 0 || k2 == 2 || k2 == 5 || k2 == 9)
                next(ram, Q, 5);
            else if (k2 == 3)
                next(ram, Q, 4);
            else
                next(ram, Q, 0xE);
        }
    };

    switch (st) {
    case 0: {
        ram[Q + 0x22] = 0;
        for (u32 i = 0; i < 8; i++)
            wr32(ram, Q + 0x40 + 4 * i, 0xFFFFFFFFu);
        out(0x1E3820, {S});
        switch (rd32(ram, kKind)) {
        case 0:
        case 1:
        case 2:
        case 10: {
            const u32 r = out(0x1E5030, {cu});
            if (r == 2)
                next(ram, Q, 3);
            else if (r < 2)
                next(ram, Q, 0xB);
            else if (r == 3)
                next(ram, Q, 0xE);
            out(0x1E3840, {Q, cu});
            break;
        }
        case 3:
            next(ram, Q, 3);
            out(0x1E3850, {Q, cu});
            break;
        case 4:
            next(ram, Q, out(0x197BF0, {cu}) == 0 ? 0xC : 1);
            out(0x1E38A0, {Q, cu});
            break;
        case 5:
        case 6:
        case 9:
            next(ram, Q, out(0x197BF0, {cu}) == 0 ? 0xD : 3);
            out(0x1E3840, {Q, cu});
            break;
        case 7:
        case 8:
            next(ram, Q, out(0x197BF0, {cu}) == 0 ? 9 : 3);
            out(0x1E3840, {Q, cu});
            break;
        default:
            break;
        }
        wr32(ram, Q + 0x1C, 0);
        wr32(ram, Q + 0xC, 0xFFFFFFFFu);
        wr32(ram, Q + 0x14, 0xFFFFFFFFu);
        wr32(ram, Q + 0x18, 0xFFFFFFFFu);
        const u32 slot = cell_slot(ram, rd32(ram, Q));
        if (out(0x1E4FF8, {cu}) == 0 && slot != 0x15) {
            wr32(ram, Q + 8, slot);
            wr32(ram, Q + 0x10, out(0x1E2F50, {slot, 0}));
        } else {
            wr32(ram, Q + 8, out(0x1E2FA0, {out(0x1E5070, {cu})}));
            wr32(ram, Q + 0x10, out(0x1E5070, {cu}));
        }
        return 0;
    }
    case 1:
        out(0x1E3A28, {Q, p});
        if (e & 0x8F0) {
            sfx(out, 9);
            next(ram, Q, 2);
        }
        return 0;
    case 2:
    case 3:
        out(0x1E3928, {S, Q, e});
        if (state(ram, Q) == 2 && (e & 0x800)) {
            sfx(out, 9);
        } else {
            if (state(ram, Q) == 2 && (e & 0x100) && out(0x1E3BA8, {Q}) != 0) {
                next(ram, Q, 1);
                return 0;
            }
            if (out(0x1E3CA8, {S, Q, e, O}) == 0)
                return 0;
        }
        decided();
        return 0;
    case 4:
        out(0x1E3AB0, {Q, e, p});
        if (e & 0x100) {
            out(0x1E3BA8, {Q});
            next(ram, Q, 3);
        } else if (e & 0xF0) {
            sfx(out, 9);
            next(ram, Q, 5);
        }
        return 0;
    case 5:
        if (c == s32(s8(u8(out(0x197AF8))))) {
            out(0x1E3618, {S});
            next(ram, Q, 7);
            wr32(ram, S + 0x98, cu);
            return 0;
        }
        wr32(ram, S + 0xA4, 0);
        next(ram, Q, 0xE);
        return 0;
    case 6:
        out(0x1E3618, {S});
        wr32(ram, S + 0x98, cu);
        next(ram, Q, 7);
        return 0;
    case 7:
        wr32(ram, S + 0x94, 1);
        if (out(0x1E3140, {S, Q, cu}) != 0) {
            wr32(ram, S + 0x94, 2);
            next(ram, Q, 0xE);
        }
        return 0;
    case 8:
        if (out(0x1E3348, {S, Q, e}) == 0)
            return 0;
        next(ram, Q, 0xE);
        return 0;
    case 9:
        if (state(ram, O) != 0xE)
            return 0;
        next(ram, Q, 10);
        wr32(ram, Q, rd32(ram, O));
        return 0;
    case 10: {
        const u32 c2 = u32(port(ram, O));
        out(0x1E3928, {S, Q, rd32(ram, kPulse + 4 * c2)});
        const u32 e2 = rd32(ram, kEdge + 4 * c2);
        if (e2 & 0x100) {
            out(0x1E3BA8, {O});
            next(ram, Q, 9);
            next(ram, O, 3);
        } else if (out(0x1E3CA8, {S, Q, e2, O}) != 0) {
            next(ram, Q, 0xF);
            next(ram, O, 6);
        }
        return 0;
    }
    case 12:
        wr32(ram, Q + 0x34, rd32(ram, O + 0x34));
        [[fallthrough]];
    case 11: {
        if (out(0x1DE450, {cu, 1}) == 0)
            return 1;
        next(ram, Q, 0);
        const u32 S2 = out(0x1E4FE8);
        const u32 m = rd32(ram, S2 + 4);
        if (((s32(m) >> (cu & 31)) ^ 1) & 1)
            wr32(ram, S2 + 4, m | (1u << (cu & 31)));
        sfx(out, 8);
        return 0;
    }
    default:
        return 1;
    }
}

u32 select_decide(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 e, u32 O) {
    const Out out{ram, call};
    u32 j = 0;
    const u32 slot = out(0x1E38F8, {Q});
    wr32(ram, Q + 8, slot);
    if (rd32(ram, Q) != 8)
        wr32(ram, Q + 0x10, out(0x1E2F50, {slot, 0}));
    const s32 n = s32(out(0x1E2F10, {slot}));
    if (out(0x1E3830, {S}) == 0) {
        if ((e & 0xF0) == 0)
            return 0;
        const u32 B = n > 2 ? (n < 4 ? 0x30EF54u : 0x30EF58u) : 0x30EF50u;
        if (e & 0x80)
            j = ram[B];
        else if (e & 0x10)
            j = ram[B + 1];
        else if (e & 0x40)
            j = ram[B + 2];
        else if (e & 0x20)
            j = ram[B + 3];
    } else {
        j = out(0x20E038, {u32(n)});
    }
    if (slot == 0xF && n == 4)
        j ^= 2;
    if (out(0x1E2DA0, {out(0x1E2F50, {slot, j})}) == 0)
        j = out(0x1E4D98, {slot, j, 1});
    for (u32 u = 0; u < rd32(ram, O + 0x38); u++)
        if (rd32(ram, O + 0x40 + 4 * u) == out(0x1E2F50, {slot, j}))
            j = step_costume(slot, j);
    const u32 f = out(0x1E2F50, {slot, j});
    wr32(ram, Q + 8, slot);
    wr32(ram, Q + 0x10, f);
    wr32(ram, Q + 0xC, f);
    sfx(out, 9);
    sfx(out, 1);
    out(0x224A48, {0, out(0x1E2C90, {out(0x1E2FF8, {f})}), 1, 0x100});
    const u32 a = out(0x197BF0, {0}), b = out(0x197BF0, {1});
    if (ram[kTeamFlag] != 0 && (a != 0) + (b != 0) == 1) {
        const u32 g = out(0x1E5070, {ram[0x2A8C22], f});
        const u32 s2 = out(0x1E2FA0, {g});
        u32 j2 = out(0x1E2F80, {g});
        if (out(0x1E2F50, {s2, j2}) == f)
            j2 = step_costume(s2, j2);
        wr32(ram, O + 0x10, out(0x1E2F50, {s2, j2}));
    }
    out(0x1E3B48, {Q, f});
    return rd32(ram, Q + 0x34) <= rd32(ram, Q + 0x38) ? 1 : 0;
}

void select_stage_list(std::span<u8> ram, StepCall call, u32 S) {
    const Out out{ram, call};
    wr32(ram, S + 0x88, 0);
    for (u32 t = 0; t < 0x1A; t++) {
        if (out(0x1E9E60, {t}) != 0) {
            wr32(ram, S + 0x14 + 4 * rd32(ram, S + 0x88), t);
            wr32(ram, S + 0x88, rd32(ram, S + 0x88) + 1);
        }
    }
    wr32(ram, S + 0x14 + 4 * rd32(ram, S + 0x88), 0x1A);
    wr32(ram, S + 0x84, 0);
    wr32(ram, S + 0x80, rd32(ram, S + 0x88));
    wr32(ram, S + 0x88, rd32(ram, S + 0x88) + 1);
}

u32 select_stage_step(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 c) {
    const Out out{ram, call};
    const u32 p = rd32(ram, kPulse + 4 * c);
    const s32 a = bit(p, 13) - bit(p, 15);
    const u32 t = ram[Q + 0x22] != 0 ? out(0x197A98) : rd32(ram, S + 0x14 + 4 * rd32(ram, S + 0x80));
    s32 b = 0;
    if (t != 0x1A) {
        const s32 v = s32(out(0x1E9EE8, {t}));
        if (v >= 2)
            b = bit(p, 14) - bit(p, 12);
        const s32 x = s32(rd32(ram, S + 0x84)) + b;
        wr32(ram, S + 0x84, u32(x));
        if (b != 0) {
            if (x < 0) {
                wr32(ram, S + 0x84, 0);
                b = 0;
            }
            if (v <= s32(rd32(ram, S + 0x84))) {
                b = 0;
                wr32(ram, S + 0x84, u32(v - 1));
            }
        }
    }
    if (a != 0 || b != 0)
        sfx(out, 8);
    const s32 cur = s32(rd32(ram, S + 0x80)) + a;
    const s32 last = s32(rd32(ram, S + 0x88)) - 1;
    wr32(ram, S + 0x80, u32(cur < 0 ? last : (cur > last ? 0 : cur)));
    if ((rd32(ram, kEdge + 4 * c) & 0xF0) == 0 && out(0x1E3830, {S}) == 0) {
        if (a != 0)
            wr32(ram, S + 0x84, 0);
        return 0;
    }
    sfx(out, 9);
    u32 i = rd32(ram, S + 0x80);
    if (rd32(ram, S + 0x14 + 4 * i) == 0x1A) {
        i = rd32(ram, S + 0x10);
        const s32 v = s32(out(0x1E9EE8, {rd32(ram, S + 0x14 + 4 * i)}));
        wr32(ram, S + 0x84, v < 2 ? 0 : out(0x20E038, {u32(v)}));
    }
    out(0x197A88, {rd32(ram, S + 0x14 + 4 * i)});
    return 1;
}

void select_move_cursor(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 e) {
    const Out out{ram, call};
    if ((e & 0xF000) == 0)
        return;
    u32 d = 0;
    if (rd32(ram, S + 0x90) == 0) {
        if (e & 0x2000)
            d = 3;
        else if (e & 0x8000)
            d = 2;
        else if (e & 0x1000)
            d = 0;
        else
            d = (e & 0x4000) ? 1 : 0;
    } else {
        if (e & 0x2000)
            d = 1;
        else if (e & 0x8000)
            d = 0;
        else if (e & 0x1000)
            d = 3;
        else
            d = (e & 0x4000) ? 2 : 0;
    }
    const u32 n = ram[kCells + 6 * rd32(ram, Q) + 2 + d];
    if (out(0x1E2DD8, {cell_slot(ram, n)}) == 0) {
        if (n != 8)
            return;
        wr32(ram, Q, 8);
    } else {
        wr32(ram, Q, n);
    }
    sfx(out, 8);
}

void select_pick_count(std::span<u8> ram, StepCall call, u32 Q, u32 p) {
    const Out out{ram, call};
    const u32 v = rd32(ram, Q + 0x34);
    const s32 d = bit(p, 13) - bit(p, 15);
    u32 nv = v;
    if (d != 0 && v + u32(d) < 9)
        nv = v + u32(d);
    if (nv > 8)
        nv = 8;
    if (nv == 0)
        nv = 1;
    if (v != nv)
        sfx(out, 8);
    wr32(ram, Q + 0x34, nv);
}

void select_handicap(std::span<u8> ram, StepCall call, u32 Q, u32 e, u32 p) {
    const Out out{ram, call};
    const s32 v = s32(rd32(ram, Q + 0x60));
    s32 d = bit(p, 13) - bit(p, 15);
    s32 nv = v;
    if (d != 0) {
        if (rd32(ram, Q + 0x64) == 0)
            d = -d;
        if ((e & 0xA000) == 0)
            d <<= 2;
        nv = v + d;
        if (nv < 1)
            nv = 1;
        if (nv > 0x96)
            nv = 0x96;
    }
    if (v != nv)
        sfx(out, 8);
    wr32(ram, Q + 0x60, u32(nv));
}

u32 select_take_back(std::span<u8> ram, StepCall call, u32 Q) {
    const Out out{ram, call};
    const s32 n = s32(rd32(ram, Q + 0x38));
    if (n >= 1) {
        const u32 at = Q + 0x40 + 4 * u32(n - 1);
        const u32 f = rd32(ram, at);
        wr32(ram, at, 0xFFFFFFFFu);
        wr32(ram, Q + 0x38, u32(n - 1));
        const u32 id = out(0x1E2FA0, {f});
        wr32(ram, Q + 0x24, rd32(ram, Q + 0x24) | (1u << (id & 31)));
        sfx(out, 9);
    }
    return n < 1 ? 1 : 0;
}

void select_record_pick(std::span<u8> ram, StepCall call, u32 Q, u32 f) {
    const Out out{ram, call};
    wr32(ram, Q + 0x40 + 4 * rd32(ram, Q + 0x38), f);
    const u32 id = out(0x1E2FA0, {f});
    wr32(ram, Q + 0x24, rd32(ram, Q + 0x24) & ~(1u << (id & 31)));
    wr32(ram, Q + 0x38, rd32(ram, Q + 0x38) + 1);
}

void select_state_bytes(std::span<u8> ram, u32 Q) {
    const u32 at = 0x30EF20 + u32(3 * s32(s8(ram[Q + 0x20])));
    wr32(ram, Q + 0x28, ram[at]);
    wr32(ram, Q + 0x2C, ram[at + 1]);
    wr32(ram, Q + 0x30, ram[at + 2]);
}

void select_stream(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 c) {
    const Out out{ram, call};
    const s32 st = s32(rd32(ram, Q + 0x1C));
    if (st == 1) {
        if (rd32(ram, Q + 0x10) == rd32(ram, Q + 0x18)) {
            if (out(0x2025C0, {c}) != 0) {
                wr32(ram, S + 4 * c + 0x9C, rd32(ram, Q + 0x18));
                wr32(ram, Q + 0x1C, 0);
            }
        } else {
            out(0x202598, {c});
            wr32(ram, Q + 0x1C, 2);
        }
    } else if (st == 0) {
        u32 f = rd32(ram, Q + 0x10);
        if (f != rd32(ram, Q + 0x14)) {
            out(0x1E34A0, {c, f});
            out(0x2024A0, {c});
            out(0x202608, {c});
            f = rd32(ram, Q + 0x10);
            wr32(ram, Q + 0x1C, 1);
            wr32(ram, Q + 0x18, f);
        }
        if (s32(f) >= 0)
            wr32(ram, Q + 0x14, f);
    } else if (st == 2 && out(0x2025E0, {c}) != 0) {
        wr32(ram, Q + 0x1C, 0);
        wr32(ram, Q + 0x14, 0xFFFFFFFFu);
    }
}

void select_set_fighter(std::span<u8> ram, StepCall, u32 c, u32 f) {
    const u32 R = rd32(ram, 0x2A9420 + 4 * c);
    wr16(ram, R + 0x48, u16(f));
    const s32 id = s32(s16(rd16(ram, R + 0x48)));
    wr16(ram, R + 0x42, rd16(ram, u32(0x30E100 + 0x1C * id)));
    wr32(ram, R + 0x44, rd32(ram, u32(0x30E10C + 0x1C * id)));
    const u32 v = s16(rd16(ram, R + 0x42)) == 0x12 ? u32(s32(s16(rd16(ram, R + 0x40))))
                                                    : rd32(ram, u32(0x30E108 + 0x1C * id));
    wr16(ram, R + 0x40, u16(v));
}

void select_preload(std::span<u8> ram, StepCall call, u32 S, u32 P, u32 force) {
    const Out out{ram, call};
    for (s32 i = 0; i < 2; i++) {
        const u32 Q = P + 0x68 * u32(i);
        const s32 t = s32(rd32(ram, kFrameCounter)) + i;
        if (t % 3 == 0 || force != 0) {
            for (;;) {
                u32 v;
                do {
                    s32 x = s32(rd32(ram, Q + 4)) + 1;
                    if (x < 0)
                        x = 0x14;
                    else if (x > 0x14)
                        x = 0;
                    wr32(ram, Q + 4, u32(x));
                    v = u32(x);
                } while (((s32(rd32(ram, Q + 0x24)) >> (v & 31)) & 1) == 0);
                if (out(0x1E2DD8, {v}) != 0)
                    break;
            }
        }
    }
    if ((s32(rd32(ram, kFrameCounter)) + 2) % 3 != 0 && force == 0)
        return;
    const s32 x = s32(rd32(ram, S + 0x10)) + 1;
    const s32 last = s32(rd32(ram, S + 0x88)) - 2;
    wr32(ram, S + 0x10, u32(x < 0 ? last : (x > last ? 0 : x)));
}

void select_setup_players(std::span<u8> ram, StepCall call, u32 S, u32 P) {
    const Out out{ram, call};
    u32 m = 0;
    for (u32 s = 0; s < 0x15; s++)
        if (out(0x1E2DD8, {s}) != 0)
            m++;
    u32 mask = 0;
    for (u32 k = 0; k < 0x14; k++) {
        const u32 slot = cell_slot(ram, k);
        if (slot != 0x15)
            mask |= 1u << (slot & 31);
    }
    wr32(ram, S + 0x94, 0);
    for (u32 i = 0; i < 2; i++) {
        const u32 Q = P + 0x68 * i;
        ram[Q + 0x23] = u8(i);
        ram[Q + 0x20] = 0;
        ram[Q + 0x21] = 0;
        wr32(ram, Q + 4, out(0x20E038, {m}));
        wr32(ram, Q + 0x64, i != 0 ? 1 : 0);
        wr32(ram, Q + 0x24, mask);
    }
}

void select_finish(std::span<u8> ram, StepCall call, u32, u32 P) {
    const Out out{ram, call};
    for (u32 i = 0; i < 2; i++) {
        const u32 Q = P + 0x68 * i;
        const u32 k = rd32(ram, kKind);
        if (out(0x197BF0, {i}) != 0) {
            out(0x197BA8, {i, 0});
            out(0x1E22A0, {i, rd32(ram, Q)});
        }
        switch (k) {
        case 3:
            wr16(ram, 0x2A8C3E + 4 * i, rd16(ram, Q + 0x60));
            [[fallthrough]];
        case 0:
        case 1:
        case 2:
        case 5:
        case 6:
        case 9:
        case 10:
            if (out(0x197BF0, {i}) != 0)
                out(0x1E50A0, {i, rd32(ram, Q + 0x40)});
            ram[kTeamFlag] = 1;
            break;
        case 4: {
            const u32 b = 0x2A8C61 + 13 * i;
            ram[b + 9] = 0;
            ram[b + 0xA] = ram[Q + 0x38];
            ram[b + 0xC] = ram[Q + 0x34];
            for (u32 j = 0; j < 8; j++)
                ram[b + j] = ram[Q + 0x40 + 4 * j];
            break;
        }
        case 7:
        case 8:
            out(0x1E50A0, {i, rd32(ram, Q + 0x40)});
            out(0x1E50B8, {i, 0});
            ram[kTeamFlag] = 1;
            break;
        default:
            break;
        }
    }
}

u32 select_next_costume(std::span<u8> ram, StepCall call, u32 slot, u32 i, u32 step) {
    const Out out{ram, call};
    const s32 n = s32(out(0x1E2F10, {slot}));
    if (n < 1)
        return out(0x1E2F50, {slot, 0});
    const s32 j = (s32(i) + s32(step)) % n;
    if (out(0x1E2DA0, {out(0x1E2F50, {slot, u32(j)})}) == 0)
        return out(0x1E4D98, {slot, u32(j), 1});
    return u32(j);
}

u32 select_ladder_pair(std::span<u8> ram, StepCall call, u32 f, u32 j) {
    const Out out{ram, call};
    const u32 a = rd32(ram, 0x36C5A0 + 8 * j);
    u32 b = rd32(ram, 0x36C5A4 + 8 * j);
    if (out(0x1E2F50, {a, b}) == f)
        b = out(0x1E4D98, {a, b, 1});
    return out(0x1E2F50, {a, b});
}

} // namespace t4r::fight
