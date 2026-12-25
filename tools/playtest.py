#!/usr/bin/env python3
"""Drive the ROM with button presses and check the controls. Run it with `make test`.
Usage: playtest.py ROM MANY_ENEMIES_ROM [SCREENSHOT.png]
The parts are independent and run side by side, one emulator each.
Needs the libretro mGBA core (apt install libretro-mgba)."""
import sys
from concurrent.futures import ProcessPoolExecutor
from emu import Emu, sheet

rom, many = sys.argv[1:3]
e, shots, results = None, [], []

def check(name, ok, info=""):
    results.append((bool(ok), name, info))
snap = lambda: shots.append(e.shot(2))
turn = lambda a, b: (b - a + 32768) % 65536 - 32768      # signed angle, + = clockwise/right
near = lambda a, b, t=.15: abs(a - b) < t

def controls():
    global e
    e = Emu(rom); e.run(30); s = e.state()
    check("boots on the ground", s["magic"] == 0x57495443 and s["grounded"]); snap()

    # --- d-pad moves relative to the camera
    MOVES = (("UP", 0, 1, 0), ("RIGHT", 1, 0, 2), ("DOWN", 0, -1, 4), ("LEFT", -1, 0, 6), ("UP RIGHT", 1, 1, 1),
             ("DOWN RIGHT", 1, -1, 3), ("DOWN LEFT", -1, -1, 5), ("UP LEFT", -1, 1, 7))
    sign = lambda v: (v > .3) - (v < -.3)
    for keys, dx, dz, face in MOVES:
        a = e.state(); e.run(24, *keys.split()); snap(); e.run(6); b = e.state()
        check(f"d-pad {keys.lower()}", (sign(b["x"] - a["x"]), sign(b["z"] - a["z"])) == (dx, dz) and b["facing"] >> 13 == face
              and b["yaw"] == a["yaw"])

    # --- L and R rotate the camera
    a = e.state(); e.run(30, "R"); snap(); e.run(24); b = e.state()
    check("R rotates the camera right", turn(a["yaw"], b["yaw"]) > 8000 and near(a["x"], b["x"]) and near(a["z"], b["z"]))
    check("standing player keeps her heading", a["facing"] == b["facing"])
    a = b; e.run(30, "L"); e.run(24); b = e.state()
    check("L rotates the camera left", turn(a["yaw"], b["yaw"]) < -8000)
    a = e.state(); e.run(40, "UP", "R"); b = e.state(); e.run(24); c = e.state()
    check("run and rotate together", turn(a["yaw"], b["yaw"]) > 8000 and abs(turn(b["facing"], b["yaw"])) < 200)

    # --- L+R flips by exactly 180 degrees
    for name, first in (("same frame", []), ("L 5 frames early", ["L"]), ("R 10 frames early", ["R"])):
        a = e.state()
        if first: e.run(5 if first == ["L"] else 10, *first)
        e.run(60, "L", "R"); e.run(6, "R"); e.run(24); b = e.state()
        check(f"L+R flips exactly 180, once ({name})", abs(turn(a["yaw"], b["yaw"])) == 32768, (a["yaw"], b["yaw"]))
    a = e.state(); e.run(30, "UP", "L", "R"); e.run(6, "UP"); b = e.state()
    check("holding up through a flip runs the new way", turn(a["yaw"], b["facing"]) in (-32768, 32768))
    e.run(24)

    # --- jump height follows how long B is held
    heights = []
    for hold in (1, 4, 8, 12, 16, 24):
        top = 0
        for i in range(hold + 60): e.run(1, *(["B"] if i < hold else [])); top = max(top, e.state()["y"])
        heights.append(top)
    check("jump height grows with hold time", all(b > a for a, b in zip(heights, heights[1:-1])) and heights[-1] >= heights[-2]
          and heights[-1] > 2.5 * heights[0], heights)
    check("full jump clears short platforms (1.5) but not tall ones (2.4)", 1.55 < heights[-1] < 1.8, heights[-1])
    check("lands again", e.state()["grounded"])

    e.run(1, "A"); e.run(17); check("A shoots, even on a one-frame tap", e.state()["shots"] == 1); snap()
    e.run(90); check("shot expires", e.state()["shots"] == 0)
    e.tap("START", after=6); a = e.state(); e.run(30, "UP", "B", "R"); b = e.state(); snap()
    check("Start pauses everything", b["paused"] and a["ticks"] == b["ticks"] and a["z"] == b["z"] and a["yaw"] == b["yaw"])
    e.tap("START", after=6); a = e.state(); e.run(10); check("Start resumes", e.state()["ticks"] > a["ticks"] and not e.state()["paused"])

    e = Emu(rom); e.run(30)       # fresh start: camera points along +z
    a = e.state(); e.run(60, "UP"); b = e.state(); check("run speed", True, f"{round((b["z"] - a["z"]) / (b["ticks"] - a["ticks"]) * 60, 1)} units/s")
    e.run(60, "DOWN")

def lock_on():
    global e
    # --- lock-on, with a crowd
    e = Emu(many); e.run(30)
    e.run(4, "SELECT"); first = e.state()["lock"]; snap(); e.run(50); s = e.state(); snap()
    check("Select locks on", first >= 0)
    check("target is brought to mid-screen", near(s["ret_x"], 120, 4), s["ret_x"])
    seen = [first]
    for _ in range(4): e.tap("SELECT", after=40); seen.append(e.state()["lock"])
    check("each press moves to a new enemy", len(set(seen)) == 5, seen); snap()
    a = e.state(); e.run(120, "RIGHT"); b = e.state(); snap()
    check("lock holds while circling", b["lock"] == a["lock"] and near(b["ret_x"], 120, 20) and b["x"] != a["x"], b["ret_x"])
    e.run(30); s = e.state(); check("standing player faces the target", abs(turn(s["facing"], s["yaw"])) < 6000)
    e.run(300, "UP"); s = e.state(); check("running at the target stops beside it", s["lock"] == a["lock"] and near(s["ret_x"], 120, 30))
    e.run(40, "SELECT"); check("holding Select releases", e.state()["lock"] == -1)
    e.run(20); a = e.state(); e.run(20); check("camera stays put after release", e.state()["yaw"] == a["yaw"])
    e.tap("LEFT", after=2); e.run(4, "R"); e.run(30); e.run(1, "SELECT"); e.run(30)
    locked = e.state()["lock"]; e.run(10, "L"); check("one-frame tap locks; L or R lets go", locked >= 0 and e.state()["lock"] == -1)

def combat():
    global e
    # --- combat, against the single gnome
    def watch(frames, keys, state):
        """Mash A and log (tick, ammo, health) whenever either changes."""
        log = []
        for i in range(frames):
            e.run(1, *keys, *(["A"] if i % 4 < 2 else [])); s = e.state()
            if (s["ammo"], s["health"]) != (state["ammo"], state["health"]): log.append((s["ticks"], s["ammo"], s["health"]))
            state = s
        return log
    shots_at = lambda log, first: [t for (t, n, _), m in zip(log, [first] + [l[1] for l in log]) if n == m - 1]
    gaps = lambda t: [b - a for a, b in zip(t, t[1:])]
    e = Emu(rom); e.run(30); s = e.state()
    check("starts with 20 rounds and a 24 health gnome", s["ammo"] == 20 and s["health"] == 24)
    e.tap("SELECT", after=30); check("locks on to the gnome", e.state()["lock"] == 0)
    e.tap("SELECT", after=20); check("Select with no other enemy keeps the lock", e.state()["lock"] == 0)
    log = watch(260, [], e.state()); snap()
    healths = [h for i, (_, _, h) in enumerate(log) if h != ([24] + [l[2] for l in log])[i]]
    check("six hits of 4 damage defeat it", healths == [20, 16, 12, 8, 4, 0], healths)
    check("lock lets go of a defeated enemy", e.state()["lock"] == -1)
    g = gaps(shots_at(log, 20)); check("standing fire rate: 40 ticks a shot", g and all(39 <= x <= 42 for x in g), g)
    e.run(1); a = e.state()
    log = watch(200, ["LEFT"], a); g = gaps(shots_at(log, a["ammo"])); check("running fire rate: the same", len(g) > 3 and all(39 <= x <= 42 for x in g), g)
    while e.state()["ammo"]: watch(4, [], e.state())
    e.run(4); a = e.state(); snap(); e.run(40, "A"); snap()
    check("reloads by itself at 0, no firing meanwhile", a["reload"] > 0 and e.state()["ammo"] == 0)
    e.run(45); check("back to 20 rounds", e.state()["ammo"] == 20 and e.state()["reload"] == 0)
    e.run(330); check("gnome returns for more testing", e.state()["health"] == 24)
    def hold(frames, *keys):
        """Hold A without letting go; returns (tick, ammo) at each change and the facings seen."""
        log, faces, last = [], [], e.state()["ammo"]
        for _ in range(frames):
            e.run(1, "A", *keys); s = e.state(); faces.append(s["facing"])
            if s["ammo"] != last: log.append((s["ticks"], s["ammo"])); last = s["ammo"]
        return log, faces
    e = Emu(rom); e.run(30)
    for how in ([], ["DOWN"]):
        e.run(30); log, _ = hold(260, *how); g = gaps([t for t, _ in log])
        check(f"holding A fires at the maximum rate ({'running' if how else 'standing'})", len(g) >= 5 and all(39 <= x <= 42 for x in g), g)
    e.run(30); a = e.state(); e.run(40); check("letting go stops", e.state()["ammo"] == a["ammo"])
    log, _ = hold(950); ammo = [n for _, n in log]
    check("held fire resumes after the reload", 0 in ammo and ammo[ammo.index(0) + 1:][:3] == [20, 19, 18], ammo)
    e = Emu(rom); e.run(30); e.tap("SELECT", after=30); hold(20, "LEFT"); _, faces = hold(130, "LEFT")
    check("she keeps facing the target during held fire", all(abs(turn(a, b)) < 1500 for a, b in zip(faces, faces[1:])))
    for z, hit in ((-1.5, True), (-4.6, False)):         # gnome at z 7: 8.5 and 11.6 units away
        e = Emu(rom); e.run(30)
        for _ in range(300):
            s = e.state(); k = ["RIGHT"] * (s["x"] < 3.95) + (["DOWN"] if s["z"] > z else [])
            if not k: break
            e.run(2, *k)
        e.tap("UP", after=6); e.tap("A", after=60); s = e.state()
        check(f"shot from {7 - s['z']:.1f} units " + ("hits" if hit else "falls short"), (s["health"] == 20) == hit and s["ammo"] == 19)

def goto(x=None, z=None, jump=False, limit=240):
    n = 0
    while n < limit:
        s = e.state(); k = []
        if x is not None and abs(s["x"] - x) > .15: k.append("RIGHT" if s["x"] < x else "LEFT")
        if z is not None and abs(s["z"] - z) > .15: k.append("UP" if s["z"] < z else "DOWN")
        if not k and s["grounded"]: return
        if jump and n < 24: k.append("B")
        e.run(2, *k); n += 2

def platforms():
    global e
    e = Emu(rom); e.run(30)
    # --- climb the platforms using only the d-pad and B
    for name, y, steps in (("first platform", 1.3, [dict(x=6), dict(z=9), dict(z=12, jump=True)]),
                           ("second platform", 2.6, [dict(x=7.5, z=13.5), dict(x=11.5, z=14.6, jump=True)]),
                           ("third platform", 3.9, [dict(x=10.7), dict(z=16), dict(z=20.5, jump=True)]),
                           ("floating slab", 5.2, [dict(x=9.4, z=19.6), dict(x=6, z=18.5, jump=True)]),
                           ("last platform", 2.6, [dict(x=5.5, z=19), dict(z=23, jump=True)])):
        for st in steps: goto(**st)
        s = e.state(); check(f"reach {name}", near(s["y"], y, .02) and s["grounded"], f"at {s['x']}, {s['y']}, {s['z']}"); snap()
    goto(z=20.3); s = e.state(); check("walk off the edge and fall to the ground", s["y"] == 0)

    e = Emu(rom); e.run(30)
    for name, y, steps in (("left short platform", 1.2, [dict(x=-8, z=7.8), dict(z=10.7, jump=True)]),
                           ("left tall platform", 2.4, [dict(x=-9, z=12), dict(x=-13, z=12.8, jump=True)])):
        for st in steps: goto(**st)
        s = e.state(); check(f"reach {name}", near(s["y"], y, .02) and s["grounded"], f"at {s['x']}, {s['y']}, {s['z']}")
    e = Emu(rom); e.run(30)
    for name, y, steps in (("rear short platform", 1.5, [dict(z=-8.5), dict(x=-3), dict(z=-12, jump=True)]),
                           ("rear tall platform", 2.8, [dict(x=-2, z=-13.3), dict(x=2.5, z=-14, jump=True)])):
        for st in steps: goto(**st)
        s = e.state(); check(f"reach {name}", near(s["y"], y, .02) and s["grounded"], f"at {s['x']}, {s['y']}, {s['z']}")
    e = Emu(rom); e.run(30); goto(x=-1, z=-8.5); goto(x=-1.0 + 1.2); goto(z=-16, limit=200); goto(x=3, jump=True, limit=120)
    check("tall platform cannot be reached from the ground", e.state()["y"] < 2)

def walls():
    global e
    e = Emu(rom); e.run(30)
    # --- walls hold, including the seams between cliffs
    for way in ("UP RIGHT", "DOWN RIGHT", "DOWN LEFT", "UP LEFT"):
        e.run(700, *way.split()); s = e.state(); e.run(200, way.split()[0]); t = e.state()
        check(f"cliffs hold: {way.lower()}", max(map(abs, (s["x"], s["z"], t["x"], t["z"]))) <= 29.05 and abs(s["x"]) < 28.1 and s["y"] == 0, (s["x"], s["z"]))
    a = e.state(); e.run(120, "DOWN"); b = e.state()
    fps = (b["frames"] - a["frames"]) / (b["ticks"] - a["ticks"]) * 60
    check("frame rate", fps >= 29, f"{fps:.0f} fps")

PARTS = [controls, lock_on, combat, platforms, walls]

def run(i):
    PARTS[i]()
    return results, shots

if __name__ == "__main__":
    failed = 0
    pictures = []
    with ProcessPoolExecutor(max_tasks_per_child=1) as pool:
        for part, (res, pics) in zip(PARTS, pool.map(run, range(len(PARTS)))):
            print(part.__name__)
            for ok, name, info in res: print("  ok   " if ok else "  FAIL ", name, info)
            failed += sum(not r[0] for r in res); pictures += pics
    print(f"{failed} failed" if failed else "all passed")
    if len(sys.argv) > 3: sheet(pictures, 4, sys.argv[3])
    sys.exit(bool(failed))
