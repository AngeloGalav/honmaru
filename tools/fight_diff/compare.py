"""The same fights with the game's floats and with the console's (docs/dev/GAME_FLOATS.md).
python3 -I tools/fight_diff/compare.py <build folder> <disc image> [frames, default 2400] [jobs, default 16] [only names with this]
For each: the frame of the fight in which state, time, health or moves first part, or that they never do, and how far apart the places got
until then. Exit 1 when a game stopped or a sum had no answer."""
import concurrent.futures, subprocess, sys

build, disc = sys.argv[1], sys.argv[2]
frames = sys.argv[3] if len(sys.argv) > 3 else "2400"
jobs = int(sys.argv[4]) if len(sys.argv) > 4 else 16
only = sys.argv[5] if len(sys.argv) > 5 else ""
START = "230:cross,560:cross,760:start"
MOVES = "230:cross,400:right,420:down,560:cross,760:start,1000-1030:square,1040-1060:triangle,1070-1200:right,1210:cross,1230:circle,1250-1290:left,1300:square,1310:cross"
TAPS = "560:cross,760:start" + "".join(f",{f}:{b}" for f, b in zip(range(900, 2400, 37), ["cross", "square", "right", "triangle", "circle", "down", "start", "cross", "left"] * 6) if b != "start")
plays = {}
for k, who in enumerate("9,65 5,57 12,5 9,12 57,9 5,12 65,5 12,57 9,5 57,65 5,9 65,12 9,57 12,65 5,65 57,12 9,65 12,9 57,5 65,9".split()):
    stage = [0, 0, 3, 3, 6, 6, 9, 9, 1, 2, 4, 5, 7, 8, 10, 1, 2, 4, 5, 7][k]
    plays[f"computers, stage {stage}, files {who}"] = ["--stage", str(stage), "--kind", "1", "--files", who, "--pad", "99999:cross"]
plays["story, scripted moves"] = ["--pad", MOVES]
plays["story, stage 11"] = ["--stage", "11", "--pad", START]
for kind in (0, 2, 3, 4, 5, 6, 7, 8):
    plays[f"kind {kind}, buttons"] = ["--kind", str(kind), "--pad", TAPS]
for stage in (12, 13, 14, 15):
    plays[f"Tekken Force, stage {stage}"] = ["--stage", str(stage), "--bot", "--pad", "560:cross,760:start"]
plays["from the start, no buttons"] = ["--mode", "5", "--pad", "99999:cross"]
plays = {n: a for n, a in plays.items() if only in n}


def run(job):
    name, exact = job
    r = subprocess.run([f"{build}/t4r_fight_log" + ("_exact" if exact else ""), disc, "--frames", frames, *plays[name]], capture_output=True, text=True)
    return r.returncode, r.stdout.splitlines(), r.stderr.strip().splitlines()[-1:] or [""]


todo = [(n, e) for n in plays for e in (True, False)]
with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
    done = dict(zip(todo, pool.map(run, todo)))
same = bad = 0
for name in plays:
    (ce, exact, _), (cf, mine, said) = done[name, True], done[name, False]
    start = next((i for i, l in enumerate(exact) if " st13 " in l), None)
    parted, far = None, 0.0
    for i, (p, q) in enumerate(zip(exact, mine)):
        p, q = p.split(" at "), q.split(" at ")
        if p[0] != q[0]:
            parted = i
            break
        if len(p) > 1:
            far = max([far] + [abs(float(a) - float(b)) for a, b in zip(p[1].split(), q[1].split())])
    none = not said[0].endswith(": 0, the first -1")
    stopped = ce or cf or len(mine) != int(frames)
    same += parted is None
    bad += bool(none or stopped)
    how = "the same to the end" if parted is None else f"parts after {parted - (start or 0)} frames of fight"
    at = next((l.split(" st13")[0].split(" ", 1)[1] for l in exact if " st13 " in l), "no fight")
    print(f"{name} ({at}): {how}, places at most {far:.3f} apart until then; the fight from {start}" + (f"; {said[0]}" if none else "") + (f"; STOPPED ({ce}, {cf})" if stopped else ""))
print(f"{same} of {len(plays)} the same to the end, {bad} with something wrong")
sys.exit(bad > 0)
