# A round's record and the soft reset (J8.5)

Facts from Ghidra and the listing. Port: `core/fight/fight_reset.{h,cpp}`. **Verified** by `mode4_frames`: `0x19B2E0`, `0x19B490`, `0x1A72E8`, `0x1A72B8`, `0x20D420`,
`0x1BB7B0`, `0x2A2A00`, and `0x1DE0E8` when it isn't asked for. **Not tested**: the reset itself, the volumes, the screen's offset, `0x24E338`, `0x26D3B0`.

- `0x1DE0E8`: nothing unless `0x231730` is 0, both pads ask (`0x215E78(1)`), word `0x35786C` allows it, and `0x201BA0` and `0x2695A8` agree. Then `0x1DE050` stops
  everything, the replay and the demo are forgotten, the music's volume comes back, and mode 2 is asked for.
- `0x19B2E0(first)` opens the record at u32[`0x3577C0`]: stage, area, the characters, health (+0xC, +0x14), and, for the first round, the state of the
  breakable objects. `0x19B490(k)` copies it (0x70 bytes), both fighters (0x5CD0 bytes each, u32[`0x3577BC`]) and the stage's flags (0x400, u32[`0x3577C4`]) to number k, 9 at most.
- `0x1A72E8(fold)`: the area whose middle is nearest to the fighters; with `fold`, area 3 counts as 0 on stage 5 and area 2 as 1 on stage 3.
- `0x20D420(film)`: each breakable object's steps, all undone from the last, then done again up to the film's count. Kind 2 shows a model (+0xA6), kind 3 hides it.
- `0x222E08(channel, value)` writes two bytes for the sound program, 0x20 | channel then the value; `0x222C60` writes 0x11 for mono, 0x10 for stereo.
- `0x2A2A00` is the C library's `sprintf`. The port knows `%d %u %x %c %s %%` with a width; for anything else it declines. The library's own state
  (`0x3048A8` to `0x304B93`) is left out of the comparison: only the library reads it.
