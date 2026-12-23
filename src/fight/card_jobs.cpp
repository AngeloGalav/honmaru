// The memory card's jobs and their questions (J8.8), ported from docs/specs/saves.md §4, §7.

#include <algorithm>
#include <initializer_list>

#include "fight/card.h"

namespace t4r::fight {

namespace {

constexpr u32 kPrefix = 0x31F480, kPlain = 0x357228, kTwo = 0x357248;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 word(u32 at) const { return rd32(ram, at); }
    void set(u32 at, u32 v) const { wr32(ram, at, v); }
};

} // namespace

// --- what a status means: 1 no card, 2 not a PS2 card, 4 no format, 8 changed, 0x10 no room, 0x1000 no file, 0x2000 a broken one, 0x8000 busy ---

u32 card_job_status(u32 raw) {
    u32 s = raw & 0x800F;
    if ((raw & 0x20) != 0)
        s |= 0x1000 | (raw & 0x10);
    else if ((raw & 0x40) != 0)
        s |= 0x2000;
    return (raw & 0x100) != 0 ? s | 0x2000 : s;
}

u32 card_bad_replay(u32 status, u32 pressed) {
    if ((status & 3) != 0)
        return 1;
    if ((status & 4) != 0)
        return 0;
    if ((status & 0x2000) != 0 || (pressed & 0x10) != 0)
        return 1;
    return (status & 0x1000) == 0 && (status & 0x4000) != 0;
}

u32 card_bad_file(u32 status) { return card_bad_replay(status, status); }

u32 card_bad_any(u32 status) { return (status & 0x7017) != 0; }

u32 card_bad_load(u32 status) {
    if ((status & 3) != 0)
        return 2;
    if ((status & 4) != 0)
        return 1;
    if ((status & 0x2010) != 0)
        return 2;
    if ((status & 0x1000) != 0)
        return 1;
    return (status & 0x4000) != 0 ? 2 : 0;
}

u32 card_bad_list(u32 status) {
    if ((status & 7) != 0)
        return 1;
    return (status & 0x3010) == 0 && (status & 0x4000) != 0;
}

// --- the job's states ---

u32 card_job_state(std::span<u8> ram, StepCall call, u32 j, u32 state) {
    const Out out{ram, call};
    const u32 box = j + 0x190;
    const u32 status = out.word(j + 4), raw = out.word(j + 8);
    const bool busy = (status & 0x8000) != 0, failed = (raw & 0x800) != 0;
    const auto go = [&](u32 to) { ram[j] = u8(to); };
    const auto say = [&](u32 id) { out(0x22EE00, {box, id}); };
    const auto sound = [&](u32 id) { out(0x2248A0, {id, 0, 0x100}); };
    const auto good = [&] { sound(0x10A9); };
    const auto bad = [&] { sound(0x10A8); };
    const auto pressed = [&] { return out.word(j + 0x188); };
    const auto hold = [&] { ram[j + 0x10] = 0x3C; }; // the text stays a second
    const auto rest = [&](u32 then) { out.set(j + 0xC, then), go(6), hold(); };
    const auto until_button = [&](u32 then) { out.set(j + 0xC, then), go(5); };
    const auto choose = [&](u32 answer) { out(0x1ED550, {box, answer}); };
    const auto answered = [&] { return out(0x1ED558, {box, out.word(j + 0x188), out.word(j + 0x18C)}) != 0; };
    const auto yes = [&] { return out(0x1ED600, {box}) != 0; };
    const auto start = [&](u32 driver) { return out(0x22CF20, {driver}) == 0; };
    const auto decide = [&](u32 on_yes, u32 on_no) {
        if (answered())
            go(yes() ? on_yes : on_no);
    };
    const auto format_first = [&](u32 then, u32 on_failure) { go(0x14), ram[j + 0x14] = u8(then), ram[j + 0x15] = u8(on_failure), hold(); };
    // What is wrong, by the first bit of the status that has a text; `other` when none has.
    struct Text {
        u32 bit, id;
    };
    const auto explain = [&](std::initializer_list<Text> texts, u32 other) {
        for (const Text& t : texts)
            if ((status & t.bit) != 0)
                return say(t.id);
        if (other != 0)
            say(other);
    };
    // The question of a save: over a card without a format, a new file, a card changed, or the file there.
    const auto save_question = [&](u32 fresh, u32 changed, u32 there) {
        say((status & 4) != 0 ? 0x20 : (status & 0x1000) != 0 ? fresh : changed != 0 && (raw & 8) != 0 ? changed : there);
    };
    const auto ask_save = [&](u32 fresh, u32 changed, u32 there, u32 save, u32 refused, u32 format_failed, bool wait) {
        save_question(fresh, changed, there);
        if (!answered())
            return;
        if (!yes())
            return go(refused);
        if ((status & 4) != 0)
            return format_first(save, format_failed);
        if (wait)
            hold();
        go(save);
    };
    switch (state) {
    case 0:
        ram[j + 1] = 0;
        out.set(j + 0x180, 3);
        return 0;
    case 1:
        if (out(0x22CDA8, {out.word(j + 0x18), j + 0x1C, j + 0x5C, j + 0x9C, out.word(j + 0xDC), out.word(j + 0xE0), out.word(j + 0xE4)}) == 0)
            go(8);
        return 0;
    case 2:
        if (out(0x22CEA0, {out.word(j + 0x18), j + 0x1C, j + 0x5C, j + 0x9C, out.word(j + 0xDC), out.word(j + 0xE8), out.word(j + 0xF0)}) != 0)
            return 0;
        go(ram[j + 0xC]);
        return 1;
    case 3: // over at a button
        if (out.word(j + 0x1A4) != 0 || pressed() == 0)
            return 0;
        ram[j + 1] = 0;
        go(4);
        return 1;
    case 4:
        say(0);
        if (out.word(j + 0x1A4) != 0)
            return 0;
        go(0);
        return 1;
    case 5:
        if (out.word(j + 0x1A4) != 0 || pressed() == 0)
            return 0;
        go(ram[j + 0xC]);
        return 1;
    case 6: case 8:
        if (busy || (state == 6 && ram[j + 0x10] != 0))
            return 0;
        go(ram[j + 0xC]);
        return 1;
    case 7:
        if (start(1))
            go(8);
        return 0;

    // Loading the system data
    case 9: case 0xE: case 0x16: case 0x1A:
        choose(0);
        go(state + (state == 0xE || state == 9 ? 2 : 1));
        return 0;
    case 0xB:
        if (out(0x22EF78, {status}) != 0) {
            bad();
            go(0xA);
            return 1;
        }
        say(0x15);
        hold();
        decide(0xC, 4);
        return 0;
    case 0xA:
        if (out(0x22EF78, {status}) == 0 && !busy) {
            go(9);
            return 1;
        }
        explain({{1, 0x1A}, {2, 0x1B}, {4, 0x1D}, {0x2000, 0x1F}, {0x1000, 0x1E}, {0x4000, 0x1C}}, 0);
        if (pressed() != 0)
            go(4);
        return 0;
    case 0xC:
        say(0x16);
        if (start(0x18))
            go(0xD);
        return 0;
    case 0xD:
        if (busy)
            return 0;
        if (status == 0 && !failed) {
            out(0x1E1F98);
            ram[j + 3] = 0, ram[j + 2] = 1;
            good();
            say(0x17);
            rest(4);
        } else {
            say(0x18);
            bad();
            go(3);
        }
        return 0;

    // Saving the system data
    case 0x10:
        if (out(0x22EEC8, {status}) != 0) {
            go(0xF);
            bad();
            return 1;
        }
        ask_save(8, 0xA, 9, 0x11, 4, 3, false);
        return 0;
    case 0xF: case 0x28:
        if (out(0x22EEC8, {status}) == 0 && !busy) {
            go(state == 0xF ? 0xE : 0x26);
            return 1;
        }
        explain({{1, 0x10}, {2, 0x11}, {0x2000, 0x14}, {0x10, 0x13}, {0x4000, 0x12}}, 0);
        if (state == 0xF) {
            if (pressed() == 0)
                return 0;
            go(4);
            return 1;
        }
        if (pressed() != 0)
            go(0x2E);
        return 0;
    case 0x11:
        say(0xC);
        hold();
        go(0x12);
        return 1;
    case 0x12:
        if (start(0x10))
            go(0x13);
        return 0;
    case 0x13:
        if (busy)
            return 0;
        if (status == 0 && !failed) {
            say(0xD);
            good();
            ram[j + 3] = 0, ram[j + 2] = 1;
            rest(4);
        } else {
            say(0xE);
            bad();
            go(3);
        }
        return 0;
    case 0x14: // the format before a save
        say(0x21);
        if (start(0xC))
            out.set(j + 0xC, 0x15), go(6);
        return 0;
    case 0x15:
        if (busy)
            return 0;
        if ((status & 4) == 0) {
            say(0x22);
            rest(ram[j + 0x14]);
        } else {
            bad();
            say(0x23);
            go(ram[j + 0x15]);
        }
        return 1;

    // A format, and a format taken away, by themselves
    case 0x17: case 0x1B:
        say(state == 0x17 ? 0x24 : 0x27);
        decide(state + 1, 4);
        return 0;
    case 0x18: case 0x1C:
        say(state == 0x18 ? 0x25 : 0x28);
        if (start(state == 0x18 ? 0xD : 0x1E))
            go(state + 1);
        return 0;
    case 0x19: case 0x1D:
        if (busy)
            return 0;
        say(state == 0x19 ? 0x26 : 0x29);
        good();
        go(3);
        return 1;

    // Loading at the start of the game
    case 0x1E: case 0x49: {
        const u32 how = out(0x22EFC8, {status});
        if (busy)
            return 0;
        choose(0);
        hold();
        const u32 to[2][3] = {{0x1F, 0x24, 0x22}, {0x4A, 0x4E, 0x4C}};
        go(to[state == 0x49][std::min(how, 2u)]);
        return 1;
    }
    case 0x1F: case 0x4A:
        say(state == 0x1F ? 0x16 : 0x51);
        if (start(0x18))
            go(state + 1);
        return 0;
    case 0x20: case 0x4B:
        if (busy)
            return 0;
        if (s32(out(0x22EFC8, {status})) < 2 && !failed) {
            go(state == 0x20 ? 0x24 : 0x4E);
            ram[j + 2] = 1;
            if (state == 0x20)
                ram[j + 3] = 0;
        } else {
            go(state + 1);
        }
        return 1;
    case 0x21: case 0x22: case 0x4C:
        if (s32(out(0x22EFC8, {status})) < 2 && !busy && !failed) {
            go(state == 0x4C ? 0x49 : 0x1E);
            return 1;
        }
        if (state == 0x21)
            say(7);
        else if (state == 0x22)
            explain({{1, 2}, {2, 3}, {0x10, 5}, {0x2000, 6}}, 4);
        else
            explain({{1, 0x52}, {2, 0x53}, {0x10, 0x55}}, 0x54);
        if (state == 0x4C)
            decide(0x4E, 0x4D);
        else
            decide(0x24, 0x23);
        return 0;
    case 0x23:
        say(1);
        rest(0x1E);
        return 0;
    case 0x4D:
        say(1);
        if (start(0x18))
            rest(0x49);
        return 0;
    case 0x24: case 0x4E:
        go(4);
        return 1;

    // Saving by itself
    case 0x25:
        if (busy)
            return 0;
        hold();
        go(raw == 0 ? 0x29 : 0x26);
        return 1;
    case 0x26: case 0x34:
        choose(0);
        go(state + 1);
        return 1;
    case 0x27:
        if (out(0x22EEC8, {status}) != 0) {
            go(0x28);
            bad();
            return 1;
        }
        ask_save(8, 0xA, 9, 0x29, 0x2E, 0x2D, true);
        return 0;
    case 0x29: case 0x52:
        say(state == 0x29 ? 0xC : 0x49);
        if (start(0x10))
            go(state + 1);
        return 0;
    case 0x2A: case 0x39: case 0x53:
        if (busy)
            return 0;
        go(status == 0 && !failed ? state + 1 : state + 2);
        return 1;
    case 0x2B:
        ram[j + 3] = 0, ram[j + 2] = 1;
        say(0xD);
        rest(4);
        return 0;
    case 0x2C:
        say(0xE);
        go(0x2D);
        return 1;
    case 0x2D:
        if (out.word(j + 0x1A4) == 0 && pressed() != 0)
            go(0x2E);
        return 0;
    case 0x2E:
        choose(0);
        say(0xF);
        go(0x2F);
        return 1;
    case 0x2F: // go on without a save?
        decide(4, 0x26);
        return 0;

    // Loading a file (a replay, a combo)
    case 0x30: {
        const u32 wrong = out(0x22EF78, {status});
        if (busy)
            return 0;
        hold();
        go(wrong == 0 ? 0x31 : 0x33);
        return 0;
    }
    case 0x31:
        say(0x35);
        if (start(0x18))
            go(0x32);
        return 0;
    case 0x32:
        if (busy)
            return 0;
        if (status == 0 && !failed) {
            go(4);
            ram[j + 2] = 1;
        } else {
            bad();
            say(0x36);
            go(3);
        }
        return 1;
    case 0x33:
        explain({{1, 0x37}, {2, 0x38}, {4, 0x3A}, {0x2000, 0x39}, {0x1000, 0x3B}, {0x4000, 0x39}}, 0);
        go(3);
        return 1;

    // Saving a replay
    case 0x35:
        if (out(0x22EF20, {status, raw}) != 0) {
            go(0x36);
            bad();
            return 1;
        }
        ask_save(0x2A, 0, 0x2C, 0x37, 0x3D, 0x3C, false);
        return 0;
    case 0x36:
        if (out(0x22EF20, {status, raw}) == 0 && !busy) {
            go(0x34);
            return 1;
        }
        explain({{1, 0x31}, {2, 0x32}, {0x10, 0x34}}, 0x33);
        if (pressed() != 0)
            go(0x3D);
        return 0;
    case 0x37:
        say(0x2D);
        hold();
        go(0x38);
        return 1;
    case 0x38:
        if (start(0x10))
            go(0x39);
        return 0;
    case 0x3A: case 0x54:
        ram[j + 2] = 1;
        say(state == 0x3A ? 0x2E : 0x4A);
        rest(4);
        return 0;
    case 0x3B: case 0x55:
        say(state == 0x3B ? 0x2F : 0x4B);
        go(state + 1);
        return 1;
    case 0x3C: case 0x56:
        if (pressed() != 0)
            go(state + 1);
        return 0;
    case 0x3D: case 0x57:
        choose(0);
        say(state == 0x3D ? 0x30 : 0x4C);
        go(state + 1);
        return 1;
    case 0x3E:
        decide(4, 0x34);
        return 0;

    // Deleting a replay
    case 0x3F:
        if (start(1)) {
            choose(0);
            go(0x40);
        }
        return 0;
    case 0x40:
        if ((status & 0x1007) != 0 && (status & 0x2007) != 0x2000) {
            go(0x43);
            bad();
            return 0;
        }
        say(0x3D);
        if (answered()) {
            if (yes()) {
                go(0x41);
            } else {
                ram[j + 2] = 2;
                go(4);
            }
        }
        return 0;
    case 0x41:
        hold();
        say(0x3E);
        if (start(0x1B))
            go(0x42);
        return 0;
    case 0x42:
        if (busy)
            return 0;
        if ((status & 0x3007) != 0x1000 || failed) {
            bad();
            say(0x40);
            until_button(4);
        } else {
            say(0x3F);
            good();
            ram[j + 2] = 1;
            rest(4);
        }
        return 0;
    case 0x43:
        if (busy)
            return 0;
        explain({{1, 0x41}, {2, 0x42}, {4, 0x44}, {0x4000, 0x43}}, 0x40);
        until_button(4);
        return 0;

    // The list of replays
    case 0x44:
        if (start(1))
            go(0x45);
        return 0;
    case 0x45:
        if (busy)
            return 0;
        if ((status & 7) == 0) {
            say(0x35);
            hold();
            go(0x46);
        } else {
            go(0x48);
            bad();
        }
        return 1;
    case 0x46:
        if (start(0xF))
            go(0x47);
        return 0;
    case 0x47:
        if (busy)
            return 0;
        if (out(0x22F020, {status}) == 0 && !failed) {
            const u32 n = out(0x1EE1C0, {out.word(kCardRequest + 0x2C), out.word(j + 0xE8), j + 0xF4});
            out.set(out.word(j + 0xEC), n);
            if (n != 0) {
                good();
                go(4);
                ram[j + 2] = 1;
                return 1;
            }
            say(0x3C);
        } else {
            say(0x39);
        }
        until_button(4);
        bad();
        return 0;
    case 0x48:
        explain({{1, 0x37}, {2, 0x38}, {4, 0x3A}}, 0x39);
        bad();
        until_button(4);
        return 0;

    // Saving a combo
    case 0x4F:
        if (start(1)) {
            go(0x50);
            choose(0);
        }
        choose(0);
        return 0;
    case 0x50:
        if (out(0x22EEC8, {status}) != 0) {
            go(0x51);
            bad();
            return 1;
        }
        ask_save(0x46, 0x48, 0x47, 0x52, 0x57, 0x56, true);
        return 0;
    case 0x51:
        if (out(0x22EEC8, {status}) == 0 && !busy) {
            go(0x4F);
            return 1;
        }
        explain({{1, 0x4D}, {2, 0x4E}, {0x2004, 0x4F}, {0x10, 0x50}}, 0);
        if (pressed() != 0)
            go(0x57);
        return 0;
    case 0x58:
        decide(4, 0x50);
        return 0;
    default: return 0;
    }
}

void card_jobs_step(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 j = kCardJob;
    if (ram[j] == 0)
        return;
    for (u32 k : {0x184u, 0x188u, 0x18Cu})
        out.set(j + k, 0);
    for (u32 port = 0; port < 2; port++)
        if ((out.word(j + 0x180) >> port & 1) != 0)
            for (const auto& [to, from] : {std::pair<u32, u32>{0x188, 0x356028}, {0x184, 0x356030}, {0x18C, 0x356020}})
                out.set(j + to, out.word(j + to) | out.word(from + 4 * port));
    const u32 raw = out(0x22D050);
    out.set(j + 8, raw);
    out.set(j + 4, out(0x231590, {raw}));
    while (out(out.word(0x31F768 + 4 * ram[j]), {j}) != 0) {
    }
    if (ram[j + 0x10] != 0)
        ram[j + 0x10]--;
    if ((out.word(j + 4) & 0x8000) == 0) // keep looking at the card
        out(0x22CFB0);
    out(0x22EE98, {j + 0x190});
}

// --- what starts a job ---

u32 card_replay_title(std::span<u8> ram, StepCall call, u32 to, u32 header) {
    const Out out{ram, call};
    u32 names[2];
    for (u32 i = 0; i < 2; i++)
        names[i] = out(0x222650, {out(0x1E2FF8, {ram[header + 0x13 + i]})});
    const u32 row = 0x31F3B8 + 12 * out(0x197C80);
    out(0x2A2A00, {to, 0x31F400, out.word(row + 4), names[0], out.word(row + 8), names[1]});
    return ram[row];
}

void card_for_replay(std::span<u8> ram, StepCall call, const u32* a) {
    const Out out{ram, call};
    const u32 j = a[0];
    out.set(j + 0xE0, a[1]);
    out.set(j + 0xE4, a[2]);
    out.set(j + 0x180, 1u << (a[4] & 31));
    out.set(j + 0x18, 1);
    out(0x2A2A00, {j + 0x5C, kPlain, a[3]});
    out(0x2A2A00, {j + 0x1C, kPlain, j + 0x5C});
    out.set(j + 0xDC, out(0x2317A8, {j + 0x9C, j + 0x140}));
}

u32 card_system_start(std::span<u8> ram, StepCall call, u32 state, u32 y) {
    const Out out{ram, call};
    if (ram[kCardJob] != 0)
        return 0;
    if (state == 0xE)
        ram[kCardJob + 3] = 0;
    out(0x2318E0, {kCardJob});
    out(0x231AB0, {kCardJob, state, y});
    return 1;
}

u32 card_replay_start(std::span<u8> ram, StepCall call, const u32* a, u32 state) {
    const Out out{ram, call};
    if (ram[kCardJob] != 0)
        return 0;
    out(0x231970, {kCardJob, a[0], a[1], a[2], a[3]});
    out(0x231AB0, {kCardJob, state, 200});
    return 1;
}

u32 card_replay_save(std::span<u8> ram, StepCall call, const u32* a) {
    const Out out{ram, call};
    if (ram[kCardJob] != 0)
        return 0;
    std::copy_n(ram.begin() + a[2], 0x40, ram.begin() + kCardJob + 0x140);
    out(0x1EDE28, {kCardJob + 0x140, kPrefix});
    out(0x231970, {kCardJob, a[0], a[1], kCardJob + 0x160, a[3]});
    out(0x231AB0, {kCardJob, 0x34, 0x140});
    return 1;
}

u32 card_replay_list(std::span<u8> ram, StepCall call, const u32* a) {
    const Out out{ram, call};
    constexpr u32 j = kCardJob;
    if (ram[j] != 0)
        return 0;
    out.set(j + 0x18, 1);
    out.set(j + 0xE8, a[1]), out.set(j + 0xEC, a[0]), out.set(j + 0xF0, a[2]);
    out(0x2A2A00, {j + 0xF4, kPlain, kPrefix});
    out(0x2A2A00, {j + 0x1C, kPlain, 0x357258});
    out(0x2A2A00, {j + 0x5C, kTwo, kPrefix, 0x357260});
    out(0x2A2A00, {j + 0x9C, kPlain, 0x31F3A0});
    ram[j] = 2;
    out.set(j + 0xC, 0x44);
    ram[j + 1] = 1;
    out.set(j + 0xDC, 0);
    ram[j + 2] = 0;
    out(0x22EDC0, {j + 0x190, 200});
    return 1;
}

} // namespace t4r::fight
