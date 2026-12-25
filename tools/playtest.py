#!/usr/bin/env python3
"""Drive the ROM with button presses and check the controls. Usage: playtest.py [ROM] [SCREENSHOT.png]
Needs the libretro mGBA core (apt install libretro-mgba)."""
import sys
from emu import Emu, sheet

rom = sys.argv[1] if len(sys.argv) > 1 else "witch-hat.gba"
e = Emu(rom); shots = []; failed = 0
def check(name, ok, info=""):
    global failed
    failed += not ok
    print(("ok    " if ok else "FAIL  ") + name, info)
snap = lambda: shots.append(e.shot(2))
turn = lambda a, b: (b - a + 32768) % 65536 - 32768      # signed angle, + = clockwise/right
near = lambda a, b, t=.15: abs(a - b) < t

e.run(30); s = e.state()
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
a = e.state(); e.run(60, "UP"); b = e.state(); print("      run speed", round((b["z"] - a["z"]) / (b["ticks"] - a["ticks"]) * 60, 1), "units/s")
e.run(60, "DOWN")

# --- lock-on
e = Emu(rom); e.run(30)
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

e = Emu(rom); e.run(30); a = e.state(); e.run(60, "UP"); e.run(60, "DOWN")
# --- climb the platforms using only the d-pad and B
def goto(x=None, z=None, jump=False, limit=240):
    n = 0
    while n < limit:
        s = e.state(); k = []
        if x is not None and abs(s["x"] - x) > .15: k.append("RIGHT" if s["x"] < x else "LEFT")
        if z is not None and abs(s["z"] - z) > .15: k.append("UP" if s["z"] < z else "DOWN")
        if not k and s["grounded"]: return
        if jump and n < 24: k.append("B")
        e.run(2, *k); n += 2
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
e = Emu(rom); e.run(30)

# --- walls hold, including the seams between cliffs
for way in ("UP RIGHT", "DOWN RIGHT", "DOWN LEFT", "UP LEFT"):
    e.run(700, *way.split()); s = e.state(); e.run(200, way.split()[0]); t = e.state()
    check(f"cliffs hold: {way.lower()}", max(map(abs, (s["x"], s["z"], t["x"], t["z"]))) <= 29.05 and abs(s["x"]) < 28.1 and s["y"] == 0, (s["x"], s["z"]))
a = e.state(); e.run(120, "DOWN"); b = e.state()
fps = (b["frames"] - a["frames"]) / (b["ticks"] - a["ticks"]) * 60
check("frame rate", fps >= 29, f"{fps:.0f} fps")
if len(sys.argv) > 2: sheet(shots, 4, sys.argv[2])
sys.exit(bool(failed))
