# Porting checklist (J8.1.3: the live fight, one routine at a time)

This is the procedure for working through the port queue. Follow it step by step. When a step says
"stop", stop that routine and go to the next one. The rules in `AGENTS.md` (CLAUDE.md) always apply.

The pieces:

- **The port table** `core/fight/dispatch_table.cpp` (API in `core/fight/dispatch.h`):
  - Every ported routine that original code calls by address, with an adapter from the original's
    registers to the port.
  - The engine (`FightState`, with `T4R_LIVE_DISPATCH=1`) runs ports through it.
  - The whole-frame test `fight_frame_spine` installs every entry in place of the original. An entry is
    therefore verified once that test passes with it.
- **The queue** `tools/re/port_queue.py`: what is left, in order. `next` prints the next task.
- **The notes** `docs/dev/port_queue_notes.tsv`: routines you decided not to port (`stub`), or to leave
  for review (`hard`), with the reason.

## 0. Once per session

1. Read `docs/HANDOFF.md` (top entries), this file, and `docs/REVERSE_ENGINEERING.md` §rules.
2. Build:
   `docker/dev.sh sh -c 'cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/dev'`
3. If `build/re` is missing:
   `docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re`
4. If `build/coverage` is missing, make it (about 15 s per capture):

   ```sh
   mkdir -p build/coverage
   docker/dev.sh sh -c 'for f in build/cap/*_mem.bin build/ref/*/ee.bin; do n=$(echo $f | sed "s|build/||; s|/|_|g"); T4R_FRAME_COVERAGE=build/coverage/$n.tsv T4R_FIGHT_STATE=$f T4R_FIGHT_FRAMES=600 ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" fight_frame_spine >/dev/null 2>&1; done'
   ```

5. Run `docker/dev.sh python3 -I tools/re/port_queue.py`, then `… port_queue.py next`.

## 1. Task "table": a port exists, put it in the table

The queue says `next task: table ADDR`. A port of ADDR exists: its header says `fn @ 0xADDR` or
"the original's 0xADDR". Some routines that are not ported yet call it by address.

1. Find the port: `grep -rn -i "0xADDR" core/fight core/sdk`. Read its header comment (arguments, result,
   hooks).
2. Add one entry to `kTable` in `core/fight/dispatch_table.cpp`, **in address order**.

   ```cpp
   P(0xADDR, FRAME, RESULT, "port_name", <call the port with c.arg(i) / c.farg(i)>; return ...;),
   ```

   - **RESULT:**
     - `none`: the original returns nothing; end with `return kVoid;`.
     - `integer`: v0; `return I(value);`.
     - `real`: f0 bits; `return F(bits);`. Then also add ADDR to `kFloatResults` in
       `core/fight/dispatch.cpp`.
     - `wide`: a full 64-bit v0 (the caller stores it with `sd`, e.g. a packed word) —
       `return W(u64value);`. The port must produce the exact 64 bits; nothing sign-extends.
   - **Arguments:**
     - `c.arg(0..7)` are a0..a7.
     - `c.farg(0..7)` are f12..f19, float bits. Float arguments are numbered separately from integer
       arguments: the first float argument is always `c.farg(0)`.
     - If you cannot tell which registers the original reads, read its first instructions in
       `build/re/disasm.s`.
   - **FRAME:**
     - Use 0 unless the port takes a scratch or stack-frame address. Then give the original's frame size
       (the `addiu $sp, $sp, -N` in its prologue) and pass `c.sp`.
     - If the port's header says it needs more scratch than that, give the larger size. Keep it a
       multiple of 8.
   - **Hooks:**
     - Pass `XxxHooks{hook_call}` when the struct's `call` is `(ram, addr, args, n)`.
     - Pass `XxxHooks{hook_call_f}` when it also has `(…, fargs, nf)`.
     - When the hook struct has named function pointers instead of `call`, write captureless lambdas
       that call `dispatch(c.ram, ORIGINAL_ADDR, args, n)`. Take the original address of each pointer
       from the header comment.
   - **A port that only handles some inputs:** return `kDecline` for the others. Make the check match the
     header comment exactly. Decline before writing anything: the original then runs instead, in the
     engine through the outside and in the frame test from the original's entry
     (`Ee::hle_fall_through`). Pointers outside main RAM are one such input: unported callers can pass
     scratchpad addresses (0x70000000), which the ports' RAM span does not hold (0x18D9E0 declines them).
3. Build and test (§4). Then commit: `J8.1: dispatch <port_name> (0xADDR)`.

## 2. Task "port": write a new port

The queue says `next task: port ADDR`.

### 2.1 Decide what it is (5 minutes at most)

1. Run `docker/dev.sh python3 -I tools/re/port_queue.py show ADDR`. It lists the callers, the callees
   with their status, and how often the fight entered the routine.
2. Read the disassembly (reading only, never copy it into the repository):

   ```sh
   awk '$0=="fn_00ADDR:"{p=1} p{print} p&&/^$/{exit}' build/re/disasm.s
   ```

   Ghidra can also help with reading: `docker/ghidra.sh decompile 0xADDR`. Its output never goes into the
   repository, not even reworded line by line.
3. **Presentation?** Is it presentation and nothing else? Signs:
   - It only builds GS, VIF or DMA packets.
   - It writes hardware registers (addresses 0x1000xxxx / 0x1100xxxx / 0x1200xxxx).
   - It calls sound, IOP, CD or memory-card routines.
   - It draws: HUD, effects meshes, camera upload.

   If so, add a line to `docs/dev/port_queue_notes.tsv` (`ADDR<TAB>stub<TAB>reason`, sorted), commit
   (`J8.1: mark 0xADDR presentation (stub)`), and take the next task. **Only if** it writes no fight
   state: no fighter structs (0x2A95B0…), no round globals, no RAM the fight logic reads. If unsure,
   it is not a stub.
4. **Hard?** Mark it `hard` with the reason, commit, and take the next task, if any of these apply:
   - it uses VU0 macro instructions (`vadd`, `vmul`, `vmadd`, `lqc2`, `sqc2`, `qmfc2`, `qmtc2`, `vcallms`);
   - it reads stack it did not write;
   - it calls through function pointers you cannot resolve;
   - it is over about 1500 bytes and you cannot split it into ported callees;
   - you tried 3 times and the test still differs (§2.5).

   Exception: VU0 helpers that are already ported in `core/fight/vec4.h` and `core/sdk/vu0.*` are fine to
   use.

### 2.2 Write the facts (the spec)

1. Find the spec for the area in `docs/specs/` (`grep -l 0xCALLER docs/specs/*.md` for its callers'
   area). Add a section for the routine. If no spec fits, create `docs/specs/<area>.md` and add it to
   `docs/specs/README.md`.
2. Write, in English prose and tables:
   - the arguments, the result, every field read and written (offsets), and the constants (with their
     addresses);
   - the branches as conditions;
   - the callees in order, with their arguments;
   - the order of operations wherever it matters (floats, stores to the same address).
3. Mark each fact **verified** (with the command), **inferred** or **unknown**.
4. **No code:** no disassembly, no decompiler output, no C copied from either. A sentence like "if u16
   f+0x40 > 0x13, the result is 0x13" is a fact. A pasted `if (*(short *)(param_1 + 0x40) > 0x13)` is
   not.

### 2.3 Implement from the facts

1. Put the code in the area's file, `core/fight/<area>.{h,cpp}`, or a new pair added to `t4r_fight` in
   `CMakeLists.txt`.
2. The header comment must say `fn @ 0xADDR` (the queue finds ports by that). Describe what it does.
   Name things by meaning, never `fn_xxx`, `param_1` or `uVar3`: `tools/check_tree.py` rejects those.
3. **Memory:** it works on `std::span<u8> ram` indexed by EE address, with `rd32` / `wr32` / `rd16` /
   `wr16` / `ram[a]` from `base/bytes.h`.
4. **Integer semantics:**
   - signed versus unsigned loads (`lh` gives `s16`, `lhu` gives `u16`, `lb` gives `s8`);
   - signed versus unsigned compares (`slt` versus `sltu`);
   - 32-bit wrap-around.
5. **Floats:** always PS2 floats through `t4r::ee` (`base/ee_float.h`): `ee::add`, `ee::sub`, `ee::mul`,
   `ee::div`, `ee::compare`, `ee::to_int`, `ee::from_int`, `ee::neg`. Never host `float` arithmetic.
   Keep the original's operation order, including `madd` / `msub` chains.
6. **Calls to routines outside the port** go through a hook struct whose `call` has the generic shape:

   ```cpp
   struct XxxHooks { u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n); };
   ```

   For float arguments, add `const u32* fargs, u32 nf`. The table then plugs in `hook_call` or
   `hook_call_f`. A callee that is already ported may be called directly.
7. **Bytes the original never writes** (a record built in its stack frame and passed on, see
   `frame_spine.md` §4.1): write zero there and say so in the spec.

### 2.4 The differential test

1. Create `tools/diffharness/diff_<area>.cpp` or add to it. Start from `diff_rig.cpp`
   (`fight_rig_kinds`) or `diff_moveset_setup.cpp`.
2. The test:
   1. Loads `T4R_FIGHT_STATE`; it skips with a note when the variable is missing.
   2. Per iteration, takes real inputs from the capture (fighters `u32@0x2A9420/24`, their fields) and
      **randomises** the fields the routine branches on, so that every branch runs. Use `ctx.note`
      counters to prove it.
   3. Runs the port on a copy of RAM, with a logging hook for outside calls.
   4. Runs the original with `ee.hle(callee, …)` for those same callees, through the same logging hook,
      returning the same values.
   5. Compares all RAM below 0x1FF0000, the call logs, and the return value (`.v0.lo` or `.f0`).
   6. Uses at least 200 iterations. Keep each test under about 15 s (`ctx.iterations`).
7. Two traps the synthetic tests hit: snapshot RAM **before** `ee.call` whenever the port reads memory
   the original writes (including `dst == src` aliasing); and when the port takes a call hook that runs
   the callee as the original (`ee.call_nested`), the callee writes the interpreter's RAM, not the
   port's copy — copy the block it touches back into the copy inside the hook before comparing.
8. When a callee is not ported and running it for real would need the whole world behind it, install it
   with `ee.hle(addr, fn)` (read its arguments with `e.a(i)`, not `e.r32(i)`) and give the port a hook
   that logs the same line; compare the two call logs along with what the routine itself writes.
9. The COP1 branches read the flags the other way round from what you may remember: in the `cop1code`
   field the **low bit is "branch on true"** and **bit 1 is "likely"** — `bc1f` 0x45000000, `bc1t`
   0x45010000, `bc1fl` 0x45020000, `bc1tl` 0x45030000 (binutils `opcodes/mips-opc.c`; the interpreter
   decodes it the same way, `ee_fpu.cpp`). So a `bc1fl` jumps when the `c.lt.s` flag is *clear* and
   nullifies its delay slot when it does not jump.
10. Compute every branch target as `pc + 4 + imm * 4` and re-read the instruction it lands on: a search
    loop whose exit branch lands *past* a load skips that load, so that path returns the register's
    earlier value (0x2249E0 returns the initial 4, not the word after the table). A **branch-likely**
    whose branch is *not* taken also skips its delay slot, so a loop that counts in it leaves the
    register at whatever the last test wrote (0x269EB8 always returns 0). `--trace` shows the executed
    order when a hand-trace disagrees with the harness.
11. `Arg::integer` takes an `s64`, so a `u32` argument is **zero-extended** into the 64-bit register and
    the original's signed tests (`blez`, `slt`, `bgez`) then see a large positive value — a count loop
    runs for billions of iterations instead of returning. Pass `s64(s32(v))` for a signed 32-bit
    argument, which is what a real caller's `lw`/`lh` leaves behind.
12. The R5900 `mult`/`multu`/`madd` also **write `rd` = LO** (the EE extends MIPS here — binutils shows
    the 3-register form `mult $rd, $rs, $rt`). A `mult $v0, $v0, $v1` with no `mflo` is *not* dead code:
    `$v0` holds the product (0x26A198 indexes a 0x14-stride array that way). Check the `rd` field of
    every `mult` before calling it dead.
13. A float computation that looks dead inside the routine may be the **f0 return value**: the caller
    can use `$f0` after the `jal` without reloading it (0x1B1AC0's `(x′+40)/80` is stored into the
    caller's history array). Before calling a trailing float op dead, read the callers' first use of
    `$f0`. Such an entry is `real` + `return F(bits)` **and** the address in `kFloatResults`
    (`core/fight/dispatch.cpp`) — the table check enforces they agree — and the frame spine catches a
    missing f0 even when the unit test passes, because the leaf replaces the whole call.
14. In VU0, **`vf0` reads (0, 0, 0, 1.0)** — its w lane is one, not zero. A `vmaddw.xyz fd, ft, vf0w`
    is `ACC + ft·1.0`, a full add of `ft` (0x20E950's last op adds the matrix's fourth row, making
    the block an affine transform, not a linear one). The interpreter models this (`ee_vu0.cpp`
    sets `vf[0] = {0, 0, 0, kOne}`), so a port that treats `vf0w` as zero is a few-ULP-off mismatch.
 15. On a **branch-likely** (`beql`, `bnel`, `blezl`, `bgtzl`, `bc1tl`, …) the delay slot belongs to the
    **taken** path: it runs when the branch is taken and is nullified when it is not — the opposite of
    what plain-branch intuition suggests. A counter `addiu` sitting in a `beql` delay slot (0x20AD70)
    therefore decrements on the taken path only; reading it as "always runs" double-counts. Check which
    side of a likely branch each delay-slot instruction belongs to before modelling it.
3. Run it on three captures:

   ```sh
   docker/dev.sh sh -c 'cmake --build build/dev --target t4r_diffharness && for s in stance_a mid_swing practice_mode; do T4R_FIGHT_STATE=build/ref/$s/ee.bin ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" <test_name> | tail -4; done'
   ```

### 2.5 When the test differs

1. Read the first differing address. Find which store in the original writes it, and fix the port and
   the spec.
2. Never weaken the test: no tolerances, no skipped words, no fewer iterations to hide a failure.
3. After 3 failed fix attempts, stop:
   1. revert the port (`git checkout -- <files>`);
   2. mark the routine `hard` with what you found;
   3. take the next task.

### 2.6 Into the table

Add the table entry as in §1.2, then §4.

## 3. Coverage and the queue are build outputs

`build/port_queue.md` and `build/coverage/` are never committed. Re-run `port_queue.py` after each commit;
`next` always reflects the current tree.

## 4. Before every commit

1. Run the table check:
   `docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" fight_dispatch_table`
2. Run the whole-frame test with the table, 200 frames, on four captures. They must PASS:

   ```sh
   docker/dev.sh sh -c 'for f in build/ref/stance_a/ee.bin build/ref/mid_swing/ee.bin build/cap/ko_match1_mem.bin build/cap/timeout_match3_mem.bin; do T4R_FIGHT_STATE=$f T4R_FIGHT_FRAMES=200 ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" fight_frame_spine | grep -E "^(PASS|FAIL)|leaf ports hit"; done'
   ```

   For a table entry the coverage says the fight enters, check that ADDR appears in "leaf ports hit" on
   at least one capture.
3. Known failures that are **not yours**, as of 2026-12-09. They are all in the head-aim state at
   0x357B2C (HANDOFF):
   - `attract_demo` from frame 69;
   - `mid_fight` from frame 151;
   - `mid_fight2` and the round transitions from about frame 220.

   The four captures above pass. Do not try to fix these unless HANDOFF assigns them. Do not let the
   count grow: compare against a run on `git stash`, if in doubt.
4. Commit with the pre-commit hook enabled (`git config core.hooksPath .githooks` once per clone).
   **Never use `--no-verify`.**
   - The subject is English, imperative, ≤ 72 characters, starting `J8.1:`. One routine (or one table
     entry, or one notes line) per commit.
   - End the message with the trailer line that `AGENTS.md` / HANDOFF specify for your model.
5. `git push origin main`.
6. Every ~10 commits, and whenever you mark something `hard`, append a short entry to `docs/HANDOFF.md`
   under "Port queue log" (date, what moved, the queue counts from `port_queue.py`).

**Autopilot.** `tools/re/autopilot.sh next` prints the queue's next task with its work packet
(disassembly, spec hits, the diff-test RAM window, where the table entry sorts). After writing the
port and its diff test, `tools/re/autopilot.sh done --subject "…" [--body "…"]…` runs every check
above (build first, so a stale binary can never pass; then table, diff test, four spine captures)
and, only if all pass, commits the changed files under `src/ tools/ docs/` with the trailer and
pushes. It never commits anything when a check fails. The rules above (one routine per commit, the
notes file, the HANDOFF log) still apply around it.

## 5. Never

- Copy disassembly or Ghidra/m2c output into the repository, even reworded line by line.
- Commit game data, `build/`, coverage files or the queue report.
- Install anything on the host. Every tool runs through `docker/dev.sh` or `docker/ghidra.sh`.
- Change an existing port's behaviour without its own diff test still passing.
- Force-push, rewrite history, or publish anything.
- Edit `docs/PLAN-*.md` decisions.
