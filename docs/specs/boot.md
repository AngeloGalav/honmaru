# The game's start

What the program sets up before its first screen, so that the front end runs from the disc alone.
Ports: `core/fight/boot.{h,cpp}`. **Verified** unless marked: listings, and the differential tests of §6.

## 1. Order

1. The entry point `0x180088` clears the uninitialised data and calls the main routine `0x1969F8`.
2. `0x29A660` runs the static constructors once (§4).
3. `0x229B60` runs `0x229968` (hardware, then a few words) and `0x229A48` (§2). Mode 0 is pending.
4. Mode 0's handler `0x229C38` runs one sub-state after another:
   - 0: `0x229B90` (§2);
   - 1: waits for `0x2291A8` (§3), then starts the memory card's job;
   - 2: `0x1E1F98` (the options applied), `0x229C10` (`0x1E6F80`, `0x197A58(1)`);
   - 3: `0x2210D8`, `0x197CA8(1)` (word `0x357D94` = 1), and mode 5 (the logos) is requested.

**The native start** `boot_ram` lays the program's image into cleared RAM, runs the constructors and both
halves, applies the options, and requests the mode it is given (2, the main menu). It leaves out: the
hardware and IOP set-up, the display buffers `0x22A748`, the pad ports `0x221008`, the memory card (`0x22ED20`,
`0x231B70`, `0x1EDB78`), and the logos and title. `0x1E24C8` and `0x1E2520` (where the picture sits on the TV,
interlace) have no port and do nothing.

## 2. The two halves

**`0x229A48`:** mode 0 requested (`0x197888(0, 0)`); the ranking defaults `0x1E9F30`; packet pointers
`0x357BF0/F4` = `0x21D43800`; the text queue `0x22C7F0(0x1CD07A0, 0x4000)`; `0x250FE8`, `0x250C38`, `0x1A8F30`,
`0x24F078`, `0x1EFCE8`, `0x1E9F08`; the menu's cursor words `0x36C288..90` = 0; the replay film's records
(`0x2674B0`, `0x267690`, `0x268400`); `0x1BE528`; `0x205A48`; the option defaults `0x1E1E88`; the autosave bytes.

**`0x229B90`:** the fighters' table `0x198A68` (100 pointers at `0x2A9420`; the first two are the players at
`0x2A95B0 + 0xF20·i`, the rest 0; s16 f+0x3C and f+0x3E = i), `0x1B2280`, `0x197BD8(p, 0)`, `0x197A88(0)`, the
resource slots `0x203A50`, the first requests `0x229248` (§3), the sound tables, the camera `0x21F440`.

**The options.** `0x1E1E88` puts the defaults of the 15 pages (`0x2B9DF0`, 0x18 bytes each) into the options
block; sides 9 and 10; 0 in the unlock and card bytes. `0x1E1F98` silences the setters (`0x3565F4` = 0), calls
every item's setter with its value (`0x1E1F10`), applies the four button maps (`0x1E2570`), and counts the
unlocks (`0x1E2CC0`).

## 3. The resident resources

`0x229248` requests slots 0x4B, 0x3C, 0x3F and 0x47–0x49, then `0x228EB8` the rest: 0x3D, 0x3E, 0x40–0x46, 0x4A, 0x39,
0x3A, 0x3B, 0x5F and the list at `0x2C38A8` (s16 slot, id, buffer; ended by 0x7B). `0x2291A8` and `0x229058` answer whether
the first set and all of them are loaded.

## 4. The static constructors

A list of routine addresses at `0x2A8BB4`, ended by 0. Nothing else calls them, so a call graph shows them
as dead code.

| Routine | What it sets |
|---|---|
| `0x1FE098` | `0x357934` = the word at `0x3103B8` |
| `0x209208` | f32: 1, 1, 0, 1, 1, 0 at `0x1B21730` and at `0x1B21750`; 1 at `0x1B21748` and `0x1B21768` |
| `0x23D420` | 39 records of 0x10 bytes at `0x1CDAFA0`: +4, +8, +0xC = 0 |
| `0x248960` | the 241 help texts at `0x1CE50E0` = 0 (layout2d.md §5.2) |
| `0x24D090` | three 0x50-byte records at `0x1CE5D20` (+0..+0x18 = 0, +0x20 = 4) and five text boxes from `0x1CE5C60` |
| `0x269678` | the replay film's mode objects and six buffer descriptions |
| `0x26D4B0` | nine 0x68-byte records at `0x1E33D40`: u8 +1, +8, +0xC = 0 |
| `0x26FF40`, `0x273650`, `0x279748`, `0x27C2F0` | text boxes of the option pages and menus |
| `0x196EF8` | registers the C++ exception tables; not ported |

A text box is seven words (layout2d.md §5.3), set by `0x2346E8`. The help box is (36, 361, 568, 64, 0, 1, 0).

## 5. Unknown

What the records of `0x209208`, `0x23D420` and `0x26D4B0` belong to.

## 6. Verification

- `tools/diffharness/diff_boot.cpp`: `boot_resets`, `boot_names`, `boot_options`, `boot_camera`, `boot_loads`,
  `boot_steps`, `boot_static_init`, from scrambled words, on the main_menu and practice_mode captures.
- In the app, headless, 2026-12-22: the main menu, the menu with another entry chosen, and the options page are
  **pixel-identical** to the same screens started from the main_menu capture (`T4R_MENU_SEED`, `T4R_MENU_RELOAD=1`).
