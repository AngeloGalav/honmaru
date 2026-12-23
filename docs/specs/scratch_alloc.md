# Scratchpad block allocator — fn @ 0x2320E0

Facts from the raw disassembly (read 2026-12-18). `0x2320E0(mode, size)` hands out the EE
scratchpad (physical `0x70000000`, 16 KB — the interpreter's `kScratchBase` window): it always
returns the block base `0x70000050` and writes a small control block into the scratchpad header at
`+0x20..+0x2E`. 78 callers; the only one that runs as ported code is `chains.cpp` (`kAlloc`,
`{1, 0x150}` — chains.md §0). 4502 live fallback hits.

## 1. The layout it writes (all scratchpad-relative)

```
a    = (size + 0xF) & 0x3FF0        # size rounded up to 16, capped at 0x3FF0
b    = 0x3FB0 - a                   # what is left under the 0x3FB0 usable top
base = 0x70000050 + a
+0x20 = 0; +0x24 = 0; +0x28 = 0; +0x2C(u32) = 0; +0x2E(u8) = mode & 0xFF
mode 0: nothing more (the block is the whole pad below 0x3FB0 minus a).
mode 1: +0x20 = base;               +0x2C(u16) = b & 0x3FF0        # one block
mode 2: s = (b >> 1) & 0x3FF0;      +0x20 = base; +0x24 = base + s; +0x2C(u16) = s   # two halves
mode 3: s = (b * 0x5555) >> 16 & 0x3FF0;                           # ≈ b/3 thirds
        +0x20 = base; +0x24 = base + s; +0x28 = +0x24 + s; +0x2C(u16) = s
other modes: only the zeroed header + the mode byte.
```

Then it tail-calls `0x232CE0`: if `u32 @ scratch+0x38 != 0` it calls `0x180470`, which
spin-waits until bit `0x100` clears in a status word (the VU0 busy flag). Returns `0x70000050`
in `v0` on every path. **Verified** (interpreter runs of the original: the harness's scratch
starts zeroed, `+0x38` is never written by any flow the interpreter executes — VU0 code never
runs there — so the hook path is never taken and the call only touches the scratchpad).

## 2. Who reads the control block

Only the original's own callers, inside the interpreter: an EE `jal 0x2320E0` runs the machine
code directly (the dispatcher is not involved), so those callers keep the real allocator and read
their header back from the scratchpad. The ported flow is the exception: `chains.cpp` keeps its
work block `W` in its own frame and nothing in the ported flow reads the scratchpad header
(chains.md §0, verified during the chains port).

## 3. Port

`P(0x2320E0, 0, integer, "scratch_alloc", …)` (`core/fight/dispatch_table.cpp`): returns
`0x70000050` and writes nothing. The engine models main RAM only — the scratchpad is an
interpreter artifact — and the control block is unread by the ported flow (§2), so the port's
observable effect equals the original's on all modeled state. The diff test (`scratch_alloc`)
proves the original leaves main RAM untouched and `v0` is the constant `0x70000050` for every
mode and size. **Known limit:** a future flow that sets the hook word at `scratch+0x38` from
ported code would need the original; no current flow does, and a port cannot observe it (main
RAM only).
