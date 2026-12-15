#pragma once

// The per-frame input pipeline (J4). The facts are in docs/specs/input.md: the pad read is
// external (the caller passes the raw values), everything else reads and writes a byte image of
// EE RAM indexed by EE address, exactly like the originals at 0x197590/0x197668/0x197770/0x197800.

#include "base/bytes.h"

namespace t4r::fight {

// The button remap (the original's 0x197590): OR the port's table entries for the set raw bits,
// cancel opposite direction pairs, store the mapped state at 0x356040 + 4p and its press edge at
// 0x356048 + 4p.
void input_remap(std::span<u8> ram, u32 port, u32 raw);

// The raw-button update (the original's 0x197668): store raw at 0x356020 + 4p, the (demo-masked)
// press edge at 0x356028 + 4p, then walk the sixteen hold counters at 0x357D18 + 0x10p and store
// the pulse bits at 0x356030 + 4p and the on bits at 0x356038 + 4p.
void input_buttons(std::span<u8> ram, u32 port, u32 raw);

// The either-player merge (the original's 0x197770): raw|raw, edge|edge, pulse|pulse, on|on at
// 0x356050..0x35605C.
void input_merge(std::span<u8> ram);

// The per-frame pump (the original's 0x197800) without the pad read and without the demo/menu
// handlers it also runs: decrement the countdown, both ports (remap then buttons), merge.
void input_frame(std::span<u8> ram, u32 raw0, u32 raw1);

// Pad state accessors (the originals' 0x197BF0/0x197A48/0x197C08). The block at
// 0x357D84..0x357D94 holds one word per port, written by the pad read (fn @ 0x221540, not
// ported); callers treat nonzero as "pad present" (**inferred**).
u32 pad_active(std::span<u8> ram, u32 port);
u32 pad_active_p2(std::span<u8> ram); // the original's 0x197A48: rd32(0x357D8C)
// fn @ 0x197BD8(port, v): u32@(0x357D84 + 4·port) = v — enables a port (round_flow.md §5).
void pad_active_set(std::span<u8> ram, u32 port, u32 v);
// fn @ 0x197A68(v): u32@0x357D58 = v, the round intro flag (round_flow.md).
void global_357D58_set(std::span<u8> ram, u32 v);
// fn @ 0x197A78(): the round intro flag, the u32 at 0x357D58 (round_flow.md).
u32 global_357D58_get(ByteSpan ram);
// 1 if word 1 or word 0 (checked in that order, skipping the one whose index equals `stop`) is
// nonzero — i.e. a pad is present in one of the other slots; 0 otherwise.
u32 pad_present_scan(std::span<u8> ram, s32 stop);

// fn @ 0x19D838(obj): clears the fighter's input history (input.md §4.1): u32 +0x6D8/+0x6DC/
// +0x6E0 and u16 +0x6E4/+0x6E6/+0x6E8, the three 256-entry u16 rings at +0x6EA (dir) / +0x8EA
// (btn) / +0xAEA (new dir) and the three 25-entry u16 change logs at +0xCEA/+0xD1C/+0xD4E.
// +0xAEA is cleared by the 256-entry loop (the original reuses its cursor register).
void input_rings_clear(std::span<u8> ram, u32 obj);

// fn @ 0x19E700(obj): the reacquire step of input.md §"Consumers" (+0x6D0 == 0): sets
// u16 obj+0x6CC = 0x20, u16 obj+0x6CA = obj+0x6CE = 0 and u32 obj+0x6D4 = the mapped input
// word kMapped[port & 1] for the port bit u16(obj+0x3E) & 1, then clears the input rings
// (input_rings_clear).
void input_reacquire(std::span<u8> ram, u32 obj);

// fn @ 0x19DA48(obj, side, mapped, edge): the command matcher of the live input tick (input.md,
// "The command matcher"): the keypad directions held / freshly pressed (+0x6CC / +0x6CE), the
// button word +0x6CA, the attack latch +0x268..+0x26A, and +0x6D4 = mapped.
void input_command_match(std::span<u8> ram, u32 obj, u32 side, u32 mapped, u32 edge);

// The original-address call the live tick makes for its callees (dispatch.h's hook_call).
using InputCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n);
// fn @ 0x19F200(f): the fighter's live input tick (input.md, "The live tick"): picks this frame's
// input word and edges by controller type (pad, script, CPU, AI), then runs the command matcher
// and 0x19D8D8. sp is the original's 0x80-byte frame: the input word and edges are its locals at
// sp+4 / sp+8, written by the callees through pointers.
void input_live_tick(std::span<u8> ram, u32 f, u32 sp, InputCall call);
// fn @ 0x197DD0(f): by u32 f+0x6D0: 0 → reacquire (0x19E700), 1 or 2 → the live tick (0x19F200).
void input_fighter_tick(std::span<u8> ram, u32 f, InputCall call);
// fn @ 0x197E18(): input_fighter_tick for both fighters (skipped in two 0x2DFBBC states) and every
// extra fighter (input.md, "The per-frame input step").
void input_fighters_tick(std::span<u8> ram, InputCall call);

// fn @ 0x19D8D8(obj): record one frame of the fighter's input history (input.md / requirements.md
// §4.1). With i25 = s32(u32@+0x6E0) % 25: when the gate u32@+0x6D8 is set, log a change into the
// 25-entry change log at +0xCEA/+0xD1C/+0xD4E only when the held buttons (+0x6CA & 0xF0 vs the
// masked +0x6E4) or the held direction (+0x6CC vs +0x6E6) changed — a held-button change logs the
// masked buttons with a zero new-direction and zeroes u16 +0x6E8; when the gate is clear the log
// fires on any change of the packed {+0x6CA, +0x6CC} vs {+0x6E4, +0x6E6} or of +0x6CE vs +0x6E8,
// logging the full words. A logged frame advances +0x6E0 (wraps to 0 past 0x17) and refreshes
// +0x6E4/+0x6E6 (+0x6E8 too, except the held-button path). Then the 256-frame ring at index
// u32@+0x6DC mod 256 takes {+0x6EA, +0x8EA, +0xAEA} = {+0x6CA, +0x6CC, +0x6CE} and +0x6DC
// advances (wraps to 0 past 0xFE). Returns the new +0x6DC.
u32 input_history_record(std::span<u8> ram, u32 obj);

// fn @ 0x19B0D8(f, act): the round-reset input sync (input.md). No-op for port u16(f+0x3E) >= 2.
// With p the port and pad = u32@0x3577C0 (the pad/AI state block), both tables are indexed by
// act−2 (0..7). In replay mode the table at 0x309EF0 copies the AI word into kMapped[p] — act
// 2/3 from pad+0x20+8p, 4/5 from pad+0x30+4p, 6..9 from pad+0x24+8p — returning the word read,
// except act 4/5, which returns the kMapped[p] address. Out of replay mode the table at 0x309F10
// writes kMapped[p] into the pad block instead: act 2/3 → pad+0x20+8p and 4/5 → pad+0x30+4p
// (both returning the kMapped[p] address), 6..9 → pad+0x24+8p + (u32@0x356078 % 10)·0x70
// (returning that word's address). Returns 0 for port >= 2, and the lui value 0x310000 when
// act−2 is not 0..7 (the beqz delay slot).
u32 input_sync_round_reset(std::span<u8> ram, u32 f, u32 act);

} // namespace t4r::fight
