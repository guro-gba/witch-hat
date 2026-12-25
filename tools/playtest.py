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
check("boots in turn mode on the ground", s["magic"] == 0x57495443 and s["mode"] == 0 and s["grounded"]); snap()

# --- turn mode
a = e.state(); e.run(40, "UP"); snap(); e.run(6); b = e.state()
check("turn: up runs forward", b["z"] - a["z"] > 3 and near(a["x"], b["x"]))
a = e.state(); e.run(20, "RIGHT"); e.run(24); b = e.state()
check("turn: right turns camera right, no walking", turn(a["yaw"], b["yaw"]) > 3000 and near(a["z"], b["z"]) and near(a["x"], b["x"]))
a = b; e.run(20, "LEFT"); e.run(24); b = e.state()
check("turn: left turns camera left", turn(a["yaw"], b["yaw"]) < -3000)
check("turn: player always faces away from camera", b["yaw"] == b["facing"])
a = b; e.run(60, "DOWN"); b = e.state()
info = (a["yaw"], b["yaw"])
check("turn: down flips the camera once, exactly 180", abs(turn(a["yaw"], b["yaw"])) == 32768 and near(a["z"], b["z"]), info)
e.run(6); e.tap("DOWN", after=30)
check("turn: down again flips back", e.state()["yaw"] == a["yaw"])
a = e.state(); e.run(30, "UP", "RIGHT"); b = e.state()
moved = ((b["x"] - a["x"]) ** 2 + (b["z"] - a["z"]) ** 2) ** .5
check("turn: run and turn together", turn(a["yaw"], b["yaw"]) > 3000 and moved > 2, f"moved {moved:.1f}")

# --- jump, shoot, pause
e.run(10); top = 0
e.run(14, "B")
for _ in range(40): e.run(1); top = max(top, e.state()["y"])
check("B jumps and lands", 1.9 < top < 2.5 and e.state()["grounded"], f"height {top}")
low = 0; e.run(3, "B")
for _ in range(40): e.run(1); low = max(low, e.state()["y"])
check("short press gives a lower jump", .3 < low < top - .4, f"height {low}")
e.run(1, "A"); e.run(17); check("A shoots, even on a one-frame tap", e.state()["shots"] == 1); snap()
e.run(90); check("shot expires", e.state()["shots"] == 0)
e.tap("START", after=6); a = e.state(); e.run(30, "UP", "B"); b = e.state(); snap()
check("Start pauses everything", b["paused"] and a["ticks"] == b["ticks"] and a["z"] == b["z"])
e.tap("START", after=6); a = e.state(); e.run(10); check("Start resumes", e.state()["ticks"] > a["ticks"] and not e.state()["paused"])

# --- lock mode, from a fresh start so the camera points along +z
e = Emu(rom); e.run(30); e.tap("L", after=4)
check("L switches to lock mode", e.state()["mode"] == 1)
for keys, dx, dz, face in (("UP", 0, 1, 0), ("RIGHT", 1, 0, 2), ("DOWN", 0, -1, 4), ("LEFT", -1, 0, 6), ("UP RIGHT", 1, 1, 1),
                           ("DOWN RIGHT", 1, -1, 3), ("DOWN LEFT", -1, -1, 5), ("UP LEFT", -1, 1, 7)):
    a = e.state(); e.run(24, *keys.split()); b = e.state()
    sign = lambda v: (v > .3) - (v < -.3)
    check(f"lock: {keys.lower()}", (sign(b["x"] - a["x"]), sign(b["z"] - a["z"])) == (dx, dz) and b["facing"] >> 13 == face
          and b["yaw"] == a["yaw"])
    snap()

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

# --- walls hold
e.run(400, "LEFT", "UP"); s = e.state(); check("cliffs keep the player in", -28 < s["x"] and s["z"] < 29.1 and s["y"] == 0, f"at {s['x']}, {s['z']}")
a = e.state(); e.run(120, "DOWN"); b = e.state()
fps = (b["frames"] - a["frames"]) / (b["ticks"] - a["ticks"]) * 60
check("frame rate", fps >= 29, f"{fps:.0f} fps")
if len(sys.argv) > 2: sheet(shots, 4, sys.argv[2])
sys.exit(bool(failed))
