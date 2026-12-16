# The pose drivers — skeleton evaluation and world matrices (J8.1)

Two per-fighter drivers that turn the sampled motion into bone matrices. The hitboxes are built from
those matrices, so a fight with these steps missing has no attacks that connect (§3). All facts were
read from the raw disassembly, with delay slots and branch targets checked. **Verified** means read at
the addresses given and confirmed by the tests in §3.

Common names: `skel = u32 F+0xF08` (the fighter's rig), `bones = u32 skel+0x18C` (nodes of 0x90 bytes;
a node's matrix at +0x40, its parent pointer at +0x80), `side = u16 F+0x3E`.

## 1. Skeleton evaluation — `fn @ 0x183170(F)` (verified)

Called at the end of the root-motion step (`root_motion.md` §6). Frame 0x110 bytes: three vectors at
`sp+0`, `sp+0x10`, `sp+0x20`, one at `sp+0x40`, and the locals `side` (`sp+0x50`) and `bones` (`sp+0x54`).

1. `body_write(side, F, 0x2DBA50, bones)` (`0x182D28`).
2. For `k = 0 .. u32 skel+0x17C − 1`: `fn @ 0x18D9E0(bones + 0x3E70 + 0x90·k, u32 skel+0x1A0 + 0x534 + 0xC·k)`.
   (`0x3E70 = 111·0x90`: these nodes follow the 111 of §2.)
3. `fn @ 0x183B88(F)`, `fn @ 0x1842F8(F)`, `fn @ 0x2586A8(F)`.
4. When `F+0xE74 != 0`, the blend. `w = F+0xE88` (float), `tbl = u32 skel+0x1AC`. For bone `b = 1 .. 21`
   (`N = bones + 0x90·b`):
   1. For `k = 0, 1, 2`: `quad_scale3(sp+0x10k, tbl + 0x40·b + 0x10k, w)` (`0x1D4DD8`), then
      `add4_to(sp+0x10k, sp+0x10k, N + 0x10k)` (`0x1D4CF8`), then the word `sp+0x10k+0xC = 0`.
   2. `normalize3_to(N, sp)` (`0x1D4E90`).
   3. `d = dot3(sp+0x10, N)` (`0x1D4F78`, a float result).
   4. `quad_scale(sp+0x40, N, d)` (`0x1D4DB8`); `sub4_to(sp+0x40, sp+0x10, sp+0x40)` (`0x1D4D38`).
   5. `normalize3_to(N+0x10, sp+0x40)`; `cross_vu_to(N+0x20, N, N+0x10)` (`0x1D4F58`).
   So rows 0–2 of each bone's matrix get the weighted offset, then are re-orthonormalised (Gram–Schmidt).
5. Unless `flow_paused()` (`0x1A8F70`): `copy_m(u32 skel+0x1A8 + 0x40·i, bones + 0x90·i)` (`0x1D5990`) for
   `i = 0 .. 21`.
6. `head_aim(F)` (`0x18B5E8`). Unless `flow_paused()`: `body_wall_push(F)` (`0x1B8798`). Then
   `body_collision(F)` (`0x187808`).
7. When `u32@0x2DFBBC == 0x2DFC18` (the replay hook is on): `bone_matrices_to_halfquats(0x2DFEE8, F)`
   (`0x26A018`).
8. `fn @ 0x251E30(side, bones)`.

## 2. World matrices — `fn @ 0x182B08(F)` (verified)

Called per fighter from `fighters_motion_tick` (`root_motion.md` §7) and from five other places.

1. `copy_m(F+0xE10, F+0xDD0)` (`0x1D5990`): the root matrix.
2. For the 111 nodes `N = bones + 0x90·i`, `i = 0 .. 110`, in order:
   `mat_mul_to(N+0x40, (u32 N+0x80)+0x40, N)` (`0x1D57C0`), each node's world matrix from its parent's.
3. `rig_compose_extras_tail(F)` (`0x258D50`), `rig_block9_update(skel)` (`0x243728`).
4. `chains(u32 skel+0x198, skel, u32 skel+0x180, F+0x660)` (`0x18E1E0`, chains.md).
5. `body_step_history_shift(F)` (`0x1896E0`).

## 3. Verification

- Diff tests `skeleton_eval` (0x183170) and `world_matrices` (0x182B08) in
  `tools/diffharness/diff_contact.cpp`, on the user's save states (`+0xE74` / `+0xE88` and the replay
  hook randomised for the first). Unported callees run as the originals, nested. All RAM below the stack
  is compared. Deliberately broken ports caught: the blend's bone range, the scale handed to
  `quad_scale`, the node count of §2.
- The hit depends on them. With the live engine's stand-ins as `T4R_FRAME_STUB` and the walk-in punch of
  `contact.md` §5, the punch connects when either routine's own body runs (its unported callees stubbed),
  and misses when both are stubbed.
