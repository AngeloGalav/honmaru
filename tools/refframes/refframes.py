#!/usr/bin/env python3
"""Export PCSX2 captures as J8 reference frames (docs/PLAN-J8-fidelity.md, J8.0).

Usage:
    python3 -I tools/refframes/refframes.py <outdir> <capture.p2s>...
    python3 -I tools/refframes/refframes.py --inventory <outdir> <capture.p2s>...

For each capture, writes <outdir>/<name>/:
    screenshot.png  the original's frame (PCSX2's 640x480 shot of the 448-line GS frame)
    ee.bin          EE RAM (32 MiB), for the engine's --from-state (fighter bone matrices)
    state.txt       one "key value..." per line: what the engine needs to render the same moment

--inventory prints one Markdown row per capture (mode, kind, players, stage) and writes nothing.

Every address below is a fact recorded in the specs (cited per constant); nothing is read from the program.
Outputs are game data: they go to build/ (gitignored), never into the tree.
"""
import os
import struct
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "pcsx2_state"))
from p2s import read_member  # noqa: E402

MODE = 0x00357D38          # u32 cur/pend/prev game mode (modes.md, t4flow.py)
SUB = 0x00357D44           # u32 x3 sub-state
GAME_KIND = 0x002A8BF8     # game kind (menus.md §2 kinds)
PLAYER_FILE = 0x003578A0   # s32 x2 character file per player (modes.md §4.2)
SLOTS = 0x002C1148         # resource slots, 0x54 each; slot 0 +0x14 = loaded stage (menus.md §4)
FIGHTERS = 0x002A9420      # u32 x2 fighter bases (character_render.md §2.1)
CAM_SLOTS = 0x01CC96B0     # camera slot n at + 0x150 n (camera.md §1)
TIMER = 0x00356064         # round timer, frames (hud.md, t4flow.py hud)

KINDS = {0: "ARCADE", 2: "STORY", 3: "VS", 4: "TEAM", 6: "SURVIVAL", 7: "PRACTICE", 8: "TRAINING",
         10: "ATTRACT"}


def u32(ee, a):
    return struct.unpack_from("<I", ee, a)[0]


def s32(ee, a):
    return struct.unpack_from("<i", ee, a)[0]


def f32s(ee, a, n):
    return struct.unpack_from("<%df" % n, ee, a)


def in_ram(a, n=4):
    return 0 < a and a + n <= 32 << 20


def camera(ee, slot):
    b = CAM_SLOTS + 0x150 * slot
    m = list(f32s(ee, b, 16))
    m[3] = m[7] = m[11] = 0.0  # the slot's .w lanes hold other data (camera.md §1); the view is affine
    m[15] = 1.0
    fx, fy = f32s(ee, b + 0x40, 1)[0], f32s(ee, b + 0x54, 1)[0]
    c, t = f32s(ee, b + 0xD0, 3), f32s(ee, b + 0xE0, 3)
    return m, fx, fy, c, t


def plausible_camera(cam):
    """A live slot has an orthonormal rotation, focal lengths in the game's range and C != T."""
    m, fx, fy, c, t = cam
    rows = [m[0:3], m[4:7], m[8:11]]
    unit = all(abs(sum(v * v for v in r) - 1.0) < 1e-3 for r in rows)
    dist = sum((a - b) ** 2 for a, b in zip(c, t)) ** 0.5
    return unit and 100 < fx < 5000 and 100 < fy < 5000 and dist > 100


def state_of(ee):
    st = {}
    st["mode"] = struct.unpack_from("<3I", ee, MODE)
    st["sub"] = struct.unpack_from("<3I", ee, SUB)
    st["kind"] = u32(ee, GAME_KIND)
    st["files"] = (s32(ee, PLAYER_FILE), s32(ee, PLAYER_FILE + 4))
    st["stage"] = s32(ee, SLOTS + 0x14)
    st["timer"] = s32(ee, TIMER)
    st["cams"] = [camera(ee, s) for s in (0, 1)]
    st["cam_slot"] = next((s for s in (0, 1) if plausible_camera(st["cams"][s])), -1)
    st["fighters"] = []
    for p in range(2):
        f = u32(ee, FIGHTERS + 4 * p)
        if not in_ram(f, 0x1000):
            continue
        rig = u32(ee, f + 0xF08)
        fi = {"base": f, "char_id": struct.unpack_from("<h", ee, f + 0x42)[0],
              "matrix": f32s(ee, f + 0xE10, 16),
              "hp": s32(ee, f + 0x6BC), "maxhp": s32(ee, f + 0x6C0),
              "wins": struct.unpack_from("<h", ee, f + 0x8E)[0], "rig": rig}
        if in_ram(rig, 0x300):
            fi["bones"] = u32(ee, rig + 0x178)
            fi["bone_records"] = u32(ee, rig + 0x18C)
            fi["bind"] = u32(ee, rig + 0x194)
        st["fighters"].append(fi)
    return st


def fmt(v):
    return " ".join("%.9g" % x for x in v)


def write_state(path, name, st):
    lines = ["capture %s" % name,
             "mode %d %d %d" % st["mode"],
             "sub %d %d %d" % st["sub"],
             "kind %d" % st["kind"],
             "files %d %d" % st["files"],
             "stage %d" % st["stage"],
             "timer %d" % st["timer"],
             "cam_slot %d" % st["cam_slot"]]
    for s, (m, fx, fy, c, t) in enumerate(st["cams"]):
        lines.append("cam%d_view %s" % (s, fmt(m)))
        lines.append("cam%d_focal %.9g %.9g" % (s, fx, fy))
        lines.append("cam%d_ct %s %s" % (s, fmt(c), fmt(t)))
    for p, fi in enumerate(st["fighters"]):
        lines.append("p%d_char %d" % (p, fi["char_id"]))
        lines.append("p%d_matrix %s" % (p, fmt(fi["matrix"])))
        lines.append("p%d_hud %d %d %d" % (p, fi["hp"], fi["maxhp"], fi["wins"]))
        if "bones" in fi:
            lines.append("p%d_rig %d %d %d" % (p, fi["bones"], fi["bone_records"], fi["bind"]))
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


def main(argv):
    inventory = argv[:1] == ["--inventory"]
    if inventory:
        argv = argv[1:]
    if len(argv) < 2:
        print(__doc__)
        return 2
    out, caps = argv[0], argv[1:]
    if inventory:
        print("| Capture | Mode (cur/pend/prev) | Sub | Kind | Files | Stage | Timer | Camera slot |")
        print("|---|---|---|---|---|---|---|---|")
    for cap in caps:
        name = os.path.basename(cap.rstrip("/"))
        if name.endswith(".p2s"):
            name = name[:-4]
        ee = read_member(cap, "eeMemory.bin")
        st = state_of(ee)
        if inventory:
            print("| `%s` | %s | %s | %d %s | %d, %d | %d | %d | %d |" % (
                name, "/".join(map(str, st["mode"])), "/".join(map(str, st["sub"])), st["kind"],
                KINDS.get(st["kind"], "?"), st["files"][0], st["files"][1], st["stage"],
                st["timer"] // 60, st["cam_slot"]))
            continue
        d = os.path.join(out, name)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "screenshot.png"), "wb") as f:
            f.write(read_member(cap, "Screenshot.png"))
        with open(os.path.join(d, "ee.bin"), "wb") as f:
            f.write(ee)
        write_state(os.path.join(d, "state.txt"), name, st)
        print("%s: mode %s sub %s stage %d cam slot %d, %d fighters" % (
            name, st["mode"], st["sub"], st["stage"], st["cam_slot"], len(st["fighters"])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
