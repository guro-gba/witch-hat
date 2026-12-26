#!/usr/bin/env python3
"""Drive the ROM with button presses and check the controls. Run it with `make test`.
Usage: playtest.py ROM PASSIVE_ROM MANY_ENEMIES_ROM [SCREENSHOT.png]
The parts are independent and run side by side, one emulator each.
Needs the libretro mGBA core (apt install libretro-mgba)."""
import sys
from concurrent.futures import ProcessPoolExecutor
from emu import Emu, sheet

live, rom, many, crowd, big, dry = sys.argv[1:7]      # dry: without the river; rom: the gnome stands still, for tests he would disturb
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
    e.tap("START", after=6); a = e.state(); e.run(30, "UP", "R"); b = e.state(); snap()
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
    e.run(18); n = 0                                      # a pause, so two legs the same way are not a double tap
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

IDLE, NOTICE, STRAFE, COVER, PEEK, AIM, THROW, RETURN = range(8)

def play(frames, keys=lambda t, s: []):
    """Run frame by frame; returns every state."""
    log = [e.state()]
    for t in range(frames): e.run(1, *keys(t, log[-1])); log.append(e.state())
    return log
def phases(log):
    """[(state, ticks spent)], leaving out the unfinished last one."""
    out, start = [], log[0]
    for a, b in zip(log, log[1:]):
        if a["foe_state"] != b["foe_state"]: out.append((a["foe_state"], b["ticks"] - start["ticks"])); start = b
    return out
def sight(s, box):
    """Does the straight line between player and gnome cross the box?"""
    x0, x1, z0, z1 = box
    pts = ((s["x"] + (s["foe_x"] - s["x"]) * i / 200, s["z"] + (s["foe_z"] - s["z"]) * i / 200) for i in range(201))
    return any(x0 < x < x1 and z0 < z < z1 for x, z in pts)
BOXES = [(4, 8, 10, 14), (1.2, 3, 8.2, 9.4), (8.2, 10, 3.6, 4.8)]

def distance(s): return ((s["x"] - s["foe_x"]) ** 2 + (s["z"] - s["foe_z"]) ** 2) ** .5
def approach():
    """Start the real game and walk up the path to fighting distance."""
    global e
    e = Emu(dry); e.run(30)
    while e.state()["z"] < 2.8: e.run(1, "UP")

def gnome():
    global e
    e = Emu(dry); e.run(150); s = e.state()
    check("player starts at 50 health, gnome unaware", s["hp"] == 50 and s["foe_state"] == IDLE and s["knives"] == 0)
    check("player starts well away from him", distance(s) > 15, round(distance(s), 1))
    log = play(150, lambda t, s: ["SELECT"] if t < 3 else ["A"])
    check("he cannot be hit from the start", log[-1]["health"] == 24 and log[-1]["foe_state"] == IDLE)
    for name, keys in (("straight on", ["UP"]), ("from the right", ["UP", "RIGHT"])):
        e = Emu(dry); e.run(30)
        log = play(120, lambda t, s: keys + ["A"]); i = next((i for i, s in enumerate(log) if s["foe_state"] == NOTICE), 0)
        check(f"notices her before the wand can reach him, {name}", i and distance(log[i]) > 11.5 and log[i]["health"] == 24,
              round(distance(log[i]), 1))
        if name == "straight on": snap()
    approach()

    log = play(700); ph = phases(log); hp = [s["hp"] for s in log]
    drops = [(b["ticks"], a["hp"] - b["hp"]) for a, b in zip(log, log[1:]) if b["hp"] < a["hp"]]
    check("each knife does 5 damage", drops and all(d == 5 for _, d in drops), hp[-1])
    throws = [t for p, t in ph[1:] if p == THROW]
    check("two knives, a third of a second apart", all(18 <= t <= 22 for t in throws) and len(drops) >= 2 * len(throws), throws)
    waits, run = [], None
    for p, t in ph[1:]:
        if p in (STRAFE, COVER): run = (run or 0) + t
        elif run is not None: waits.append(run); run = None
    check("cooldown of 1.5 seconds", waits and all(88 <= w <= 93 for w in waits), waits)
    check("pauses before throwing", all(22 <= t <= 26 for p, t in ph[1:] if p == AIM))
    aim = [(a, b) for a, b in zip(log, log[1:]) if a["foe_state"] == b["foe_state"] == AIM]
    check("stands still during the pause", aim and all((a["foe_x"], a["foe_z"]) == (b["foe_x"], b["foe_z"]) for a, b in aim))
    ends = [a for a, b in zip(log, log[1:]) if a["foe_state"] == COVER and b["foe_state"] == PEEK]
    check("spends the cooldown behind cover when it can", ends and all(any(sight(s, b) for b in BOXES) for s in ends), len(ends))
    fired = [a for a, b in zip(log, log[1:]) if a["foe_state"] == AIM and b["foe_state"] == THROW]
    check("comes out before throwing", fired and not any(sight(s, b) for s in fired for b in BOXES))

    approach()                                            # in the open, away from cover: strafes
    log = play(1200, lambda t, s: ["DOWN"] if s["z"] > -9 and t > 50 else [])
    xs = [s["foe_x"] for s in log if s["foe_state"] == STRAFE]
    check("strafes side to side in the open", xs and max(xs) - min(xs) > 1.5, f"{min(xs)}..{max(xs)}"); snap()

    approach() # circle him the whole time
    log = play(1500, lambda t, s: ["SELECT"] if t < 3 else ["LEFT"] if t // 200 % 2 else ["RIGHT"])
    def score(log):
        return sum(b["hp"] < a["hp"] for a, b in zip(log, log[1:])), sum(p == THROW for p, _ in phases(log))
    slow = [t for p, t in phases(log) if p == PEEK]; check("finds a throwing spot promptly, even while circled", max(slow or [0]) < 150, slow)
    f = (log[-1]["frames"] - log[0]["frames"]) / (log[-1]["ticks"] - log[0]["ticks"]) * 60
    check("frame rate in a fight", f >= 29, f"{f:.0f} fps")

    def duel(*turns, volleys=6):
        """Lure him to open ground, then circle. turns: frames after the first knife to reverse at.
        Returns hits by first and second knives. An odd number of reversals per volley keeps them in the open."""
        global e
        approach(); s = e.state()
        for _ in range(600):                              # walk to the south-east field
            k = (["RIGHT"] if s["x"] < 12 else []) + (["DOWN"] if s["z"] > -8 else [])
            if not k: break
            e.run(1, *k); s = e.state()
        for _ in range(600):                              # let him catch up, and finish a volley
            if s["foe_state"] == STRAFE and s["foe_x"] > 5 and s["foe_z"] < 2: break
            e.run(1); s = e.state()
        e.run(4, "SELECT"); e.run(50)
        way, first, hits, n, was = ["RIGHT", "LEFT"], None, [0, 0], 0, e.state()
        for t in range(2400):
            e.run(1, way[0]); s = e.state()
            if s["foe_state"] == THROW and was["foe_state"] != THROW: first = t; n += 1
            if first is not None:
                if s["hp"] < was["hp"]: hits[t - first > 25] += 1
                if t - first in turns: way.reverse()
                if t - first == 75:
                    if len(turns) % 2 == 0: way.reverse()
                    first = None
                    if n == volleys: break
            if s["hp"] <= 10: break                       # before the area restarts
            was = s
        return n, hits
    n, hits = duel()                                      # low health may end it before the last knife lands
    check("circling on gets hit by both knives", n >= 2 and hits[0] == n and hits[1] >= n - 1, f"{hits} of {n}")
    for turn in (2, 6):
        n, hits = duel(turn)
        check(f"one reversal, {turn} frames after the first knife, dodges only that one", n >= 4 and hits[0] == 0 and hits[1] >= n - 1, f"{hits} of {n}")
    n, hits = duel(6, 26)
    check("reversing after each knife dodges both", n >= 5 and sum(hits) == 0, f"{hits} of {n}")
    n, hits = duel(18)
    check("reversing 18 frames after is too late for the first knife", n >= 4 and hits[0] >= n - 1, f"{hits} of {n}")
    approach()
    log = play(2600); low = min(s["hp"] for s in log); i = next((i for i, s in enumerate(log) if s["hp"] == 0), None)
    check("losing all health restarts the area", i is not None and log[min(i + 110, len(log) - 1)]["hp"] == 50
          and near(log[min(i + 110, len(log) - 1)]["z"], -8) and log[min(i + 110, len(log) - 1)]["foe_state"] == IDLE)

def leash():
    global e
    from_home = lambda s: ((s["x"] - 4) ** 2 + (s["z"] - 7) ** 2) ** .5
    approach(); log = play(500, lambda t, s: ["DOWN"] if s["z"] > -10 else [])    # retreat, but not too far
    s = log[-1]; check("follows her while she stays near his post", s["foe_state"] not in (IDLE, RETURN) and s["foe_z"] < 4, (s["foe_x"], s["foe_z"]))
    log = play(1700, lambda t, s: ["RIGHT"] if s["x"] < 22 else ["DOWN"] if s["z"] > -23 else [])
    i = next((i for i, s in enumerate(log) if s["foe_state"] == RETURN), 0)
    check("gives up once she is too far from it", i and 29.5 < from_home(log[i]) < 34, round(from_home(log[i]), 1))
    s = log[-1]; check("walks back to exactly where he started", s["foe_state"] == IDLE and (s["foe_x"], s["foe_z"]) == (4, 7), (s["foe_x"], s["foe_z"]))
    check("throws nothing on the way back", max(s["knives"] for s in log[i + 40:]) == 0)
    log = play(600, lambda t, s: ["UP"] if s["z"] < -4 else ["LEFT"] if s["x"] > 5 else [])
    check("notices her again when she comes back", any(s["foe_state"] == NOTICE for s in log))

def dash():
    global e
    FULL, COST = 600, 300
    def fresh():
        global e
        e = Emu(rom); e.run(40)
    def double(*keys, down=4, gap=4, stagger=0, hold=()):
        """Two taps; with stagger, the second key of a diagonal lands that many frames late."""
        for _ in range(2):
            if stagger: e.run(stagger, keys[0], *hold)
            e.run(down, *keys, *hold); e.run(gap, *hold)
    dashed = lambda log: any(s["dash"] for s in log)

    # --- directions
    for keys, face in (("UP", 0), ("RIGHT", 2), ("DOWN", 4), ("LEFT", 6), ("UP RIGHT", 1), ("DOWN RIGHT", 3), ("DOWN LEFT", 5), ("UP LEFT", 7)):
        for stagger in ((0, 2) if " " in keys else (0,)):
            fresh(); double(*keys.split(), stagger=stagger); s = e.state()
            check(f"double tap {keys.lower()} dashes that way" + (" (uneven thumb)" if stagger else ""),
                  s["mana"] < FULL - 60 and s["facing"] >> 13 == face, s["facing"] >> 13)
    fresh(); e.run(20, "UP"); double("RIGHT", hold=("UP",)); s = e.state()
    check("double tap right while running up dashes diagonally", s["mana"] < FULL - 60 and s["facing"] >> 13 in (0, 1))

    # --- what must not dash
    fresh(); check("one tap does not dash", not dashed(play(40, lambda t, s: ["UP"] if t < 4 else [])))
    fresh(); check("running does not dash", not dashed(play(60, lambda t, s: ["UP"])))
    fresh(); check("two slow taps do not dash", not dashed(play(60, lambda t, s: ["UP"] if t < 4 or 24 < t < 30 else [])))
    fresh(); check("tapping two different ways does not dash", not dashed(play(40, lambda t, s: ["LEFT"] if t < 4 else ["RIGHT"] if 8 < t < 12 else [])))
    fresh(); check("wiggling back and forth does not dash", not dashed(play(60, lambda t, s: [["LEFT"], [], ["RIGHT"], []][t // 3 % 4])))
    fresh(); log = play(40, lambda t, s: ["RIGHT"] if t < 4 else ["B"] if t < 10 else ["RIGHT", "B"] if t < 30 else [])
    check("a tap before a jump and one after it do not dash", not dashed(log))

    # --- in the air
    def leap(when, then=()):                       # jump up, double tap up at some moment
        fresh(); return play(110, lambda t, s: (["B"] if t < 20 else []) + (["UP"] if 0 <= t - when < 3 or 6 <= t - when < 9 else []))
    for when, name in ((8, "rising"), (26, "falling")):
        log = leap(when); d = [s for s in log if s["dash"]]; plain = leap(999)
        check(f"dash while {name}: goes forward and stays level", d and not d[0]["grounded"] and d[-1]["z"] - d[0]["z"] > 3
              and max(s["y"] for s in d) - min(s["y"] for s in d) < .05, d and (round(d[-1]["z"] - d[0]["z"], 2), d[0]["y"], d[-1]["y"]))
        up = lambda log: sum(not s["grounded"] for s in log)
        after = [s["y"] for s in log[log.index(d[-1]):] if not s["grounded"]]
        check("then she falls again and lands", log[-1]["grounded"] and log[-1]["y"] == 0 and after == sorted(after, reverse=True))
        if when == 26: check("it buys about a dash of extra time in the air", 8 <= up(log) - up(plain) <= 30, up(log) - up(plain))
        check("costs the same", FULL - COST <= d[0]["mana"] <= FULL - COST + 2, d[0]["mana"])
        if when == 8: snap()

    # --- speed, mana
    fresh(); two = lambda t: t % 8 < 4 and t < 16
    log = play(24, lambda t, s: ["UP"] if two(t) else []); d = [s for s in log if s["dash"]]
    speed = (d[-1]["z"] - d[0]["z"]) / (d[-1]["ticks"] - d[0]["ticks"]) * 60
    check("dash is over twice as fast as running (7.2)", speed > 15, f"{speed:.1f} units/s"); snap()
    fresh(); log = play(700, lambda t, s: ["RIGHT", "LEFT"][t // 25 % 2:][:1] if two(t % 25) else [])
    starts = [b["ticks"] - log[0]["ticks"] for a, b in zip(log, log[1:]) if b["dash"] and not a["dash"]]
    check("two dashes back to back, then a wait of about 5 seconds each", len(starts) >= 3 and starts[1] - starts[0] < 40
          and 260 < starts[2] - starts[0] < 360, starts)
    fresh(); log = play(400, lambda t, s: ["UP"] if two(t) else []); i = next(i for i, s in enumerate(log) if s["dash"])
    check("a dash costs half the mana", FULL - COST <= log[i]["mana"] <= FULL - COST + 2, log[i]["mana"])
    steps = [b["mana"] - a["mana"] for a, b in zip(log[i:], log[i + 1:])]
    full = next(s["ticks"] for s in log[i:] if s["mana"] == FULL) - log[i]["ticks"]
    check("mana refills smoothly, all of it in 10 seconds", max(steps) <= 2 and min(steps) >= 0 and 296 <= full <= 302, full)

    # --- weapon
    fresh(); log = play(100, lambda t, s: ["A"] + (["RIGHT"] if t > 50 and two(t - 51) else []))
    during = [(a, b) for a, b in zip(log, log[1:]) if a["dash"] and b["dash"]]
    check("cannot shoot mid-dash", during and all(b["ammo"] == a["ammo"] for a, b in during))
    check("holding A picks up again afterwards", log[-1]["ammo"] < during[-1][1]["ammo"])

    # --- lining up and then jumping the same way
    fresh(); log = play(30, lambda t, s: ["UP"] if t < 4 else ["UP", "B"] if t > 7 else [])
    check("tap, then forward and jump together, is just a jump", not dashed(log) and log[-1]["mana"] == FULL and max(s["y"] for s in log) > 1)
    fresh(); log = play(60, lambda t, s: ["B"] if t < 5 else []); air = next(i for i, s in enumerate(log) if not s["grounded"])
    land = next(i for i in range(air, len(log)) if log[i]["grounded"])
    fresh(); log = play(60, lambda t, s: ["B"] if t < 5 else ["UP"] if land - 7 <= t < land - 4 or land + 2 <= t < land + 5 else [])
    check("a tap in the air and one on the ground do not dash", not dashed(log) and log[land - 4]["z"] > log[0]["z"], land)

    # --- dashing straight into the first knife: only the untouchable start of the dash can get through
    line = ""
    for wait in range(10, 42, 2):                         # from too early to too late, 24 ticks after he starts to aim
        approach(); e.run(3, "SELECT"); s = e.state()
        while s["foe_state"] != AIM: e.run(1); s = e.state()
        log = play(46, lambda t, s: ["UP"] if wait <= t < wait + 2 or wait + 5 <= t < wait + 7 else [])
        thrown = next(s["ticks"] for s in log if s["foe_state"] == THROW)
        line += "x" if any(s["hp"] < log[0]["hp"] for s in log if s["ticks"] <= thrown + 21) else "."
    check("dashing through a knife works only when well timed", line.strip("x").strip(".") == "" and 3 <= line.count(".") <= 7
          and line[0] == line[-1] == "x", line)

def weapons():
    global e
    MISSILE, HAMMER = 0, 1
    def pick(*keys, after=4): e.tap("START", after=4); [e.tap(k, after=4) for k in keys]; e.tap("START", after=after)
    def walk(x, z, near=.15):
        for _ in range(500):
            s = e.state(); k = (["RIGHT"] if s["x"] < x - near else ["LEFT"] if s["x"] > x + near else []) + (["UP"] if s["z"] < z - near else ["DOWN"] if s["z"] > z + near else [])
            if not k: break
            e.run(1, *k)
        e.run(18)

    # --- menu
    e = Emu(rom); e.run(30); s = e.state(); check("starts with Magic Missile", s["weapon"] == MISSILE)
    e.tap("START", after=6); a = e.state(); snap(); seen = [a["pick"]]
    for k in ("DOWN", "DOWN", "UP", "UP"): e.tap(k, after=12); seen.append(e.state()["pick"])
    b = e.state(); check("Start pauses, down and up go round the weapons", a["paused"] and b["paused"] and seen == [0, 1, 0, 1, 0] and a["ticks"] == b["ticks"], seen)
    e.tap("LEFT", after=4); e.tap("RIGHT", after=4); check("left and right do nothing there", e.state()["pick"] == 0)
    e.tap("B", after=6); s = e.state(); check("closing on the same weapon costs nothing", not s["paused"] and s["weapon"] == MISSILE and s["ammo"] == 20 and s["reload"] == 0 and s["y"] == 0)
    for k in ("A", "B", "START"):
        e = Emu(rom); e.run(30); e.tap("START", after=4); e.tap("DOWN", after=4); e.tap(k, after=4); s = e.state()
        check(f"{k} closes it with the weapon in the box", s["weapon"] == HAMMER and not s["paused"] and s["reload"] > 60)

    # --- pages
    e = Emu(rom); e.run(100); e.tap("START", after=6); seen = [e.state()["page"]]
    for k in "RRRRLLLL": e.tap(k, after=6); seen.append(e.state()["page"])
    check("L and R go round the four pages, starting at the weapons", seen == [0, 1, 2, 3, 0, 3, 2, 1, 0], seen)
    e.tap("R", after=6); e.tap("DOWN", after=6); e.tap("A", after=6); s = e.state(); check("the inventory is empty and changes nothing", s["paused"] and s["pick"] == 0 and not s["show_fps"]); snap()
    e.tap("R", after=6); e.tap("R", after=6); on = []
    for k in ("A", "A", "RIGHT", "LEFT", "RIGHT"): e.tap(k, after=6); on.append(e.state()["show_fps"])
    snap(); e.tap("START", after=80); s = e.state(); snap(); check("settings: A, left or right switches the counter", on == [1, 0, 1, 0, 1] and s["show_fps"] and not s["paused"] and s["fps"] >= 29, (on, s["fps"]))
    e.tap("START", after=6); check("opens at the weapons again", e.state()["page"] == 0)
    e = Emu(rom); e.run(30); e.tap("SELECT", after=30); a = e.state(); e.tap("START", after=6); e.run(12, "R"); e.run(4, "R", "START"); e.run(20, "R"); b = e.state()
    check("holding R while closing does not turn the camera or drop the lock", a["lock"] == b["lock"] == 0 and not b["paused"], (a["lock"], b["lock"]))
    e = Emu(rom); e.run(30); e.tap("START", after=4); e.run(60, "A"); s = e.state(); check("the press that closes the menu does not fire", s["ammo"] == 20)
    e.run(3); e.run(30, "A"); check("the next one does", e.state()["ammo"] == 19)

    # --- swapping always costs a reload
    e = Emu(rom); e.run(30); pick("DOWN"); log = play(100, lambda t, s: ["A"] if t < 70 else [])
    first = next(i for i, s in enumerate(log) if s["ammo"]); wait = log[first]["ticks"] - log[0]["ticks"]
    check("swapping weapons starts a full reload, no attacks meanwhile", log[0]["ammo"] == 0 and 66 <= wait <= 76 and log[first]["ammo"] >= 2 and not any(s["swing"] for s in log[:first]), wait)
    pick("UP", after=2); s = e.state(); check("and again when swapping back", s["weapon"] == MISSILE and s["ammo"] == 0 and s["reload"] > 60)
    e = Emu(rom); e.run(30); e.tap("SELECT", after=30); e.run(14, "A"); a = e.state(); pick("DOWN", after=40); b = e.state()
    check("a missile in flight keeps its own damage", a["shots"] == 1 and b["health"] == 20, b["health"])

    # --- topping up after 3 seconds
    e = Emu(rom); e.run(30); e.run(14, "A"); log = play(320); t0 = log[0]["ticks"]
    began = next(s["ticks"] for s in log if s["reload"]) - t0; full = next(s["ticks"] for s in log if s["ammo"] == 20) - t0
    check("3 seconds without attacking starts a reload", 170 <= began <= 182 and 73 <= full - began <= 77, (began, full))
    e = Emu(rom); e.run(30); e.run(14, "A"); play(200); a = e.state(); e.run(14, "A"); b = e.state()
    check("attacking breaks off that reload", a["reload"] > 0 and a["ammo"] == 19 and b["reload"] == 0 and b["ammo"] == 18)

    # --- hammer against the lone gnome at (4, 7)
    def at_gnome(dx, dz, face):
        global e
        e = Emu(rom); e.run(30); pick("DOWN"); walk(4 + dx, 7 + dz); e.run(80); e.run(2, face); e.run(6)
        s = e.state(); return ((s["x"] - 4) ** 2 + (s["z"] - 7) ** 2) ** .5
    at_gnome(0, -1.9, "UP"); log = play(150, lambda t, s: ["A"])
    hits = [(b["ticks"], a["health"] - b["health"]) for a, b in zip(log, log[1:]) if b["health"] < a["health"]]
    check("three swings of 8 damage, two a second, defeat a gnome", [d for _, d in hits] == [8, 8, 8] and all(29 <= b[0] - a[0] <= 32 for a, b in zip(hits, hits[1:])), hits)
    out = next(i for i, s in enumerate(log) if s["ammo"] == 0); re = next((s for s in log[out:] if s["reload"]), None)
    check("swings go left and right in turn", all(a["left"] != b["left"] for a, b in zip(log, log[1:]) if b["swing"] and (not a["swing"] or b["swing"] < a["swing"])) and len({s["left"] for s in log}) == 2)
    check("then it has to reload", re and not any(b["ammo"] < a["ammo"] for a, b in zip(log[out:], log[out + 1:])))
    for dz, face, hit in ((-2.7, "UP", True), (-3.5, "UP", False), (-1.9, "DOWN", False), (-1.9, "RIGHT", False)):
        d = at_gnome(0, dz, face); e.run(30, "A"); s = e.state()
        check(f"swing from {d:.1f} units facing {face.lower()} " + ("hits" if hit else "misses"), (s["health"] == 16) == hit and s["ammo"] == 2)

    # --- three dummies, on the far side from the gnome
    def at_dummies(weapon):
        global e
        e = Emu(live); e.run(30)
        if weapon: pick("DOWN")
        walk(-13, -8); walk(-13, -18.9); e.run(60); e.run(2, "DOWN"); e.run(6)
        return e.state()
    s = at_dummies(HAMMER); check("dummies have twice the gnome's health", (s["h1"], s["h2"], s["h3"]) == (48, 48, 48))
    e.run(30, "A"); s = e.state(); check("one swing hits all three", (s["h1"], s["h2"], s["h3"]) == (40, 40, 40), (s["h1"], s["h2"], s["h3"]))
    log = play(200); check("dummies never fight back", log[-1]["hp"] == 50 and max(s["knives"] for s in log) == 0)
    log = play(420, lambda t, s: ["A"]); check("dummies can be defeated", min(s["h2"] for s in log) == 0)
    fps = lambda log: (log[-1]["frames"] - log[0]["frames"]) / (log[-1]["ticks"] - log[0]["ticks"]) * 60
    check("frame rate, dummies filling the foreground", fps(log) >= 26, f"{fps(log):.1f} fps")
    at_dummies(HAMMER); e.run(40, "L", "R"); e.run(24); e.run(2, "UP"); e.run(6); log = play(200, lambda t, s: ["A"]); snap()
    check("frame rate from behind her, all three being hit", fps(log) >= 29 and log[-1]["h2"] <= 24, f"{fps(log):.1f} fps")
    at_dummies(MISSILE); e.run(3, "A"); e.run(40); s = e.state(); snap()
    check("Magic Missile hits only one", sorted((s["h1"], s["h2"], s["h3"])) == [44, 48, 48], (s["h1"], s["h2"], s["h3"]))

def rate(a, b): return (b["frames"] - a["frames"]) / (b["ticks"] - a["ticks"]) * 60
def speed():
    global e
    e = Emu(crowd); e.run(30)
    e.tap("START", after=4); e.tap("L", after=4); e.tap("A", after=4); e.tap("B", after=4)          # frame-rate counter on
    while e.state()["z"] < 1: e.run(1, "UP")
    log = [e.state()]; peak = []; low = []
    for t in range(1500):
        e.run(1, *(["SELECT"] if t < 3 else ["LEFT"] if t // 150 % 2 else ["RIGHT"])); s = e.state()
        if t == 300: snap()
        if s["hp"] <= 0: break
        if t % 60 == 59: log.append(s); peak.append(s["load"]); low.append(s["fps"])
    check("five gnomes at once: frame rate", rate(log[0], log[-1]) >= 29.5, f"{rate(log[0], log[-1]):.1f} fps over {len(peak)} s, busiest frames {max(peak)}%")
    check("the on-screen counter agrees", min(low[1:]) >= 28 and max(low) <= 31, low)
def big_level():
    global e
    e = Emu(big); e.run(30); a = e.state(); worst = 60; most = 0; r = []
    check("a big level loads only what is near", 5 < a["boxes"] <= 40, a["boxes"])
    e.run(30, "R"); start = p = e.state()
    for t in range(1500):                          # off to one side, over and round whatever is there
        e.run(1, *(["UP"] + (["B"] if t % 60 < 20 else []) + (["LEFT"] if t % 240 > 200 else [])))
        if t % 60 == 59: s = e.state(); r.append(rate(p, s)); p = s; most = max(most, s["boxes"])
    snap()
    check("frame rate crossing it", sum(r) / len(r) >= 29 and min(r) >= 26, f"average {sum(r) / len(r):.1f}, worst second {min(r):.1f} fps, from {start['x'], start['z']} to {p['x'], p['z']}, {most} loaded")
    # platforms out there are solid: walk at one that was not loaded at the start
    e = Emu(big); e.run(30); hit = None
    while abs((e.state()["yaw"] / 65536 * 360) - 90) > 2.5: e.run(1, "R")
    for t in range(900):
        o = e.state(); e.run(2, "UP"); s = e.state()
        if s["x"] > 45 and abs(s["x"] - o["x"]) < .02: hit = s; break
    check("distant platforms are solid once she gets there", hit and 53 < hit["x"] < 118, hit and (hit["x"], hit["z"]))

def river():
    global e
    from random import Random
    def bank(x=4, z=-8):                           # on the start side, away from the bridge
        global e
        e = Emu(live); e.run(30)
        while e.state()["x"] < x: e.run(1, "RIGHT")
        while e.state()["z"] < z: e.run(1, "UP")
        e.run(4)
    bank(); log = play(130, lambda t, s: ["UP"]); i = next(i for i, s in enumerate(log) if s["drown"]); a, b = log[i], log[-1]
    out = next(s for s in log[i:] if not s["drown"])
    check("walking into the river costs a quarter of her health", (log[i - 1]["hp"], a["hp"]) == (50, 37), a["hp"])
    check("and puts her back on the bank", out["y"] == 0 and out["grounded"] and -5.2 < out["z"] < -4.4, (out["x"], out["z"], out["ticks"] - a["ticks"]))
    check("holding the pad does not march her back in", b["hp"] >= 32 and not b["drown"] and abs(b["z"] - out["z"]) < .05)
    e.run(3); e.run(10, "DOWN"); check("letting go gives control back", e.state()["z"] < out["z"] - .8)
    bank(z=-6.2); a = e.state()                    # a jump that is too short, from further back
    log = play(110, lambda t, s: ["UP"] + (["B"] if t < 40 else [])); out = next((s for i, s in enumerate(log) if i and log[i - 1]["drown"] and not s["drown"]), None)
    check("jumping in puts her back where she jumped from", out and abs(out["z"] - a["z"]) < .3 and out["x"] == a["x"], (a["z"], out and out["z"]))
    bank(z=-4.9); log = play(50, lambda t, s: ["UP"] + (["B"] if t < 45 else [])); s = log[-1]
    check("a good jump clears it", s["z"] > -1 and not any(s["drown"] for s in log), s["z"])
    bank(z=-5); log = play(80, lambda t, s: ["UP"] if t < 3 or 6 <= t < 40 else []); check("so does a dash", any(s["dash"] for s in log) and not any(s["drown"] for s in log) and log[-1]["z"] > -1, log[-1]["z"])
    bank(z=-6.4); log = play(80, lambda t, s: ["UP"] if t < 3 or 6 <= t < 9 else []); check("unless it ends over the water", any(s["dash"] for s in log) and any(s["drown"] for s in log))
    e = Emu(live); e.run(30); log = play(80, lambda t, s: ["UP"]); check("the bridge is safe", log[-1]["z"] > 1 and not any(s["drown"] for s in log))
    bank(); falls = 0; log = [e.state()]; dead = 0
    for t in range(1500):                          # over and over
        s = e.state(); e.run(1, *(["UP"] if t % 8 else [])); n = e.state(); falls += n["drown"] > 0 and not s["drown"]
        if n["hp"] == 0: dead = 1
        if dead and n["hp"] == 50: break
    check("falling in once too often is deadly, and starts the area over", dead and 2 <= falls <= 4 and n["x"] == 0 and n["z"] < -7.5, (falls, n["x"], n["z"]))

    # --- the gnome: over the bridge, never through the water
    mid = lambda x: next(z0 + (z1 - z0) * (x - x0) / (x1 - x0) for x0, z0, x1, z1 in
        ((-32, -.5, -22, -1.5), (-22, -1.5, -13, -4), (-13, -4, -4, -2.5), (-4, -2.5, 4, -2.5), (4, -2.5, 12, -4.5), (12, -4.5, 21, -2), (21, -2, 32.1, -3)) if x0 <= x < x1)
    wet = lambda s: abs(s["foe_z"] - mid(s["foe_x"])) < 1.7 and abs(s["foe_x"]) > 1.2
    for x in (-14, 12):
        e = Emu(live); e.run(30); log = play(100, lambda t, s: ["UP"] if s["z"] < -5.6 else [])
        log += play(900, lambda t, s: (["LEFT"] if s["x"] > x + .2 else ["RIGHT"] if s["x"] < x - .2 else []) + (["DOWN"] if s["z"] > -13 else []))
        over = next((i for i, s in enumerate(log) if s["foe_z"] < mid(s["foe_x"])), 0)
        check(f"he follows her over the bridge, x {x}", over and abs(log[over]["foe_x"]) < 1.2 and not any(map(wet, log)), (log[-1]["foe_x"], log[-1]["foe_z"], over))
    r = Random(3); n = 0; e = Emu(live); e.run(30); keys = []; crossed = 0
    for t in range(2500):
        if t % 20 == 0: keys = [k for k in ("UP", "DOWN", "LEFT", "RIGHT", "B", "L") if r.random() < .35]
        e.run(1, *keys); s = e.state(); n += wet(s)
    check("he keeps his feet dry whatever she does", n == 0, n)

PARTS = [river, speed, big_level, controls, weapons, lock_on, combat, gnome, leash, dash, platforms, walls]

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
    if len(sys.argv) > 7: sheet(pictures, 4, sys.argv[7])
    sys.exit(bool(failed))
