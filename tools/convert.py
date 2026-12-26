#!/usr/bin/env python3
"""Convert the sprite packs and built-in art to C data. Usage: convert.py PACKS_DIR OUT_DIR"""
import io, math, os, re, sys, zipfile
import numpy as np
from PIL import Image
from palette import LUNELLE, auto_map, snap

packs, out = sys.argv[1:3]
os.makedirs(out, exist_ok=True)

def pack(prefix):
    for f in sorted(os.listdir(packs)) if os.path.isdir(packs) else []:
        if f.startswith(prefix) and f.endswith(".zip"):
            return zipfile.ZipFile(os.path.join(packs, f))
    sys.exit(f"Missing sprite pack '{prefix}*.zip' in {packs}. See assets/packs/README.md")

lun, low = pack("Lunelle"), pack("craftpix-net-459799")
load = lambda z, n: np.array(Image.open(io.BytesIO(z.read(n))).convert("RGBA"))

# ---- background palette: 1-31 world, 32+ sprites drawn into the framebuffer
WORLD = [l.split() for l in """GRASS 5cd652
GRASS_DARK 4cc44a
GRASS_LIGHT 74e05c
GRASS_FAR 6cdc6a
TOP 9cfa50
LIP 6cc83c
ROCK_L 'c68c7b
ROCK_D 7a463e
ROCK2_L a8705f
ROCK2_D 62362f
ROCK_BOT 4a2826
PATH d8b478
PATH_DARK c49c62
SHADOW 2a7a34
SHADOW_TOP 58a830
WATER 3c8ce0
WATER_L 78c0f4
BANK 7c5434
PLANK b47840
PLANK_D 8a5830
MOUNT_D 08629c
MOUNT_L 18a4d6
WHITE ffffff""".replace("'", "").split("\n")]
rgb = lambda h: tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))
pal = [(0, 0, 0)] * 256
for i, (n, h) in enumerate(WORLD):
    pal[i + 1] = snap(rgb(h))

frames, blob = [], bytearray()

def add(img, cmap, base, ax, ay):
    """Crop to the opaque area, index the colours and store with an anchor offset."""
    m = img[..., 3] > 0
    if not m.any():
        frames.append((0, 0, 0, 0, 0)); return
    ys, xs = np.where(m)
    x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
    idx = np.zeros(m.shape, np.uint8)
    for (y, x) in zip(ys, xs):
        idx[y, x] = base[cmap[tuple(int(v) for v in img[y, x, :3])]]
    x0 -= (x0 - ax) & 1; x1 += (x0 - x1) & 3        # even offset, whole words: quick to draw
    idx = np.pad(idx, ((0, 0), (1, 4)))[:, x0 + 1:x1 + 1]
    frames.append((len(blob), x1 - x0, y1 - y0, x0 - ax, y0 - ay))
    blob.extend(idx[y0:y1].tobytes())

def alloc(start, colours):
    colours = sorted(set(colours))
    assert len(colours) <= 15, len(colours)
    for i, c in enumerate(colours):
        pal[start + i] = c
    return {c: start + i for i, c in enumerate(colours)}

defs = []
DIRS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]     # clockwise, seen from the camera
lb = alloc(32, LUNELLE.values())
for a, n in (("idle", 16), ("move", 12), ("jump", 12), ("attack", 10), ("hurt", 7), ("dash", 9)):
    defs.append((f"SPR_{a.upper()}", len(frames)))
    for d in DIRS:
        for i in range(n):
            im = load(lun, f"Lunelle/frames/{a}/{d}/{i:02d}.png")
            ay = 57
            if a == "jump":     # the pack bakes the lift into the art; the game moves her instead
                ay = min(57, int(np.where(im[..., 3].any(1))[0].max()) - 1)
            add(im, LUNELLE, lb, 32, ay)

fxmap = {c: snap(c) for c in (rgb("8452fa"), rgb("ff89bd"), rgb("fff6b0"))}
fb = alloc(80, fxmap.values())
defs.append(("SPR_COMET", len(frames)))
for d in DIRS:
    for i in range(8):
        add(load(lun, f"Lunelle/frames/comet_flight/{d}/{i:02d}.png"), fxmap, fb, 48, 48)
defs.append(("SPR_IMPACT", len(frames)))
for i in range(12):
    add(load(lun, f"Lunelle/frames/comet_impact/all/{i:02d}.png"), fxmap, fb, 64, 64)

for name, num, base in (("MUSHROOM", 3, 48), ("GNOME", 44, 64)):
    im = load(low, f"PNG/Transperent/Icon{num}.png")
    m = im[..., 3] > 0
    cmap = auto_map(im[m][:, :3])
    defs.append((f"SPR_{name}", len(frames)))
    add(im, cmap, alloc(base, cmap.values()), 16, int(np.where(m.any(1))[0].max()) + 1)

# thrown knife, spinning through eight angles (original art)
KNIFE = [rgb(h) for h in ("201820", "f0f4fc", "a8b4c8", "8a4a28")]
kb = alloc(96, [snap(c) for c in KNIFE])
defs.append(("SPR_KNIFE", len(frames)))
for i in range(8):
    im = np.zeros((20, 20, 4), np.uint8)
    c, s = math.cos(i * math.pi / 4), math.sin(i * math.pi / 4)
    for y in range(20):
        for x in range(20):
            u, v = (x - 9.5) * c + (y - 9.5) * s, (y - 9.5) * c - (x - 9.5) * s
            tip = 1.8 if u < 5 else 1.8 - (u - 5) * .55
            k = 3 if -7.5 < u < -2 and abs(v) < 1.3 else 0 if -2 <= u < -.6 and abs(v) < 2.8 else \
                (1 if v < 0 else 2) if -.6 <= u < 8.3 and abs(v) < tip else None
            if k is not None: im[y, x] = (*KNIFE[k], 255)
    m = np.pad(im[..., 3] > 0, 1)
    edge = (np.roll(m, 1, 0) | np.roll(m, -1, 0) | np.roll(m, 1, 1) | np.roll(m, -1, 1))[1:-1, 1:-1] & (im[..., 3] == 0)
    im[edge] = (*KNIFE[0], 255)
    add(im, {c: snap(c) for c in KNIFE}, kb, 10, 10)

def shade(size, colour_at, colours, base):
    """Draw a small sprite from a function (x, y) -> colour number or None, outlined in colour 0."""
    im = np.zeros((size, size, 4), np.uint8); mid = (size - 1) / 2
    for y in range(size):
        for x in range(size):
            k = colour_at(x - mid, y - mid)
            if k is not None: im[y, x] = (*colours[k], 255)
    m = np.pad(im[..., 3] > 0, 1)
    edge = (np.roll(m, 1, 0) | np.roll(m, -1, 0) | np.roll(m, 1, 1) | np.roll(m, -1, 1))[1:-1, 1:-1] & (im[..., 3] == 0)
    im[edge] = (*colours[0], 255)
    add(im, {c: snap(c) for c in colours}, base, size // 2, size // 2)

# Star Hammer (original art): origin at the star, handle towards the player; 16 angles, 0 = pointing up the screen
HAMMER = [rgb(h) for h in ("201820", "ffd23c", "fff6b0", "d88a1c", "8a4a28", "b87038", "8452fa")]
hb = alloc(101, [snap(c) for c in HAMMER])
def star(u, v, r):
    """Is (u, v) inside a five-pointed star of radius r with one point along +u?"""
    d, a = math.hypot(u, v), abs((math.atan2(v, u) + math.pi / 5) % (math.tau / 5) - math.pi / 5)
    inner = r * .52
    # straight edge from the tip (r at angle 0) to the notch (inner at angle 36 degrees)
    ix, iy = inner * math.cos(math.pi / 5), inner * math.sin(math.pi / 5)
    px, py = d * math.cos(a), d * math.sin(a)
    return (r - px) * iy - (r - ix) * py >= 0
def hammer(a, r, handle):
    s, c = math.sin(a), -math.cos(a)
    def at(x, y):
        u, v = x * s + y * c, y * s - x * c
        if math.hypot(x, y) < r * .24: return 6
        if star(u, v, r): return 2 if star(u + 1.2, v + 1.6 * (1 if s >= 0 else -1), r * .72) else 3 if (v > r * .3) == (s >= 0) and abs(v) > r * .3 else 1
        if -handle < u < 0 and abs(v) < 1.7: return 6 if u < -handle + 3 else 5 if v < 0 else 4
    return at
defs.append(("SPR_HAMMER", len(frames)))
for i in range(16): shade(60, hammer(i * math.tau / 16, 13.5, 28), HAMMER, hb)
defs.append(("SPR_SPARK", len(frames)))
for r in (7, 5, 3):
    im = np.zeros((16, 16, 4), np.uint8)
    for y in range(16):
        for x in range(16):
            dx, dy = abs(x - 7), abs(y - 7)
            if dx * dy * 3 + dx + dy <= r: im[y, x] = (*rgb("fff6b0" if dx + dy < r * .6 else "ff89bd"), 255)
    add(im, fxmap, fb, 7, 7)

# where the hammer lands: a star that pops, opens into a ring of points and fades
defs.append(("SPR_POP", len(frames)))
for r, hole in ((7, 0), (11, 3), (13, 8), (14, 11.5)):
    im = np.zeros((32, 32, 4), np.uint8)
    for y in range(32):
        for x in range(32):
            u, v = y - 15.5, x - 15.5
            if star(-u, v, r) and not (hole and star(-u, v, hole)):
                im[y, x] = (*rgb("fff6b0" if star(-u, v, (r + hole) / 2) else "ff89bd" if star(-u, v, r - 1) else "8452fa"), 255)
    add(im, fxmap, fb, 16, 16)

# falling into the river: a ring of drops that flies up and apart
SPLASH = [rgb(h) for h in ("f0fcff", "a4dcfc", "78c0f4")]
sb = alloc(120, [snap(c) for c in SPLASH])
defs.append(("SPR_SPLASH", len(frames)))
for t in range(5):
    im = np.zeros((48, 64, 4), np.uint8)
    for k in range(13):
        a = math.pi * (k + .5) / 13; reach = (18 + k * 7 % 9) * (t + 1) / 5
        cx, cy = 31.5 + math.cos(a) * reach * 1.4, 42 - math.sin(a) * (10 + k * 5 % 13) * math.sin((t + 1) * .52) * 1.8
        r = (3.6, 3.4, 2.8, 2.2, 1.5)[t]
        for y in range(48):
            for x in range(64):
                d = math.hypot(x - cx, y - cy)
                if d < r: im[y, x] = (*SPLASH[0 if d < r * .5 else 1 if d < r * .8 else 2], 255)
    for y in range(48):                            # foam where she went in
        for x in range(64):
            d = math.hypot((x - 31.5) / (10 + 4 * t), (y - 43) / (3 + .6 * t))
            if (.72 if t else 0) < d < 1: im[y, x] = (*SPLASH[0 if d < .9 else 1], 255)
    add(im, {c: snap(c) for c in SPLASH}, sb, 32, 43)

# training dummy: the gnome carved out of wood, on a stand (edited from the same icon)
im = load(low, "PNG/Transperent/Icon44.png")
WOOD = [rgb(h) for h in ("2a1810", "5a3418", "80502a", "a8723c", "cc9858", "e8c084")]
m = im[..., 3] > 0; lum = im[..., :3] @ np.array([.3, .59, .11])
lo, hi = np.percentile(lum[m], (4, 96))
wood = np.zeros((36, 32, 4), np.uint8)
for y, x in zip(*np.where(m)):
    k = 1 + min(4, max(0, int((lum[y, x] - lo) / (hi - lo) * 5)))
    if lum[y, x] < lo + 6: k = 0
    elif k > 1 and (x * 7 + int(2.2 * math.sin(y * .55))) % 5 == 0: k -= 1      # grain
    wood[y, x] = (*WOOD[k], 255)
foot = int(np.where(m.any(1))[0].max())
for y, x0, x1, k in ((foot + 1, 6, 26, 4), (foot + 2, 5, 27, 3), (foot + 3, 5, 27, 0)):      # round base
    wood[y, x0:x1] = (*WOOD[k], 255); wood[y, [x0, x1 - 1]] = (*WOOD[0], 255)
defs.append(("SPR_DUMMY", len(frames)))
add(wood, {c: snap(c) for c in WOOD}, alloc(112, [snap(c) for c in WOOD]), 16, foot + 4)

# ---- hardware sprites: HUD, labels, clouds (original art, 4bpp)
FONT = {"A": "01110 10001 10001 11111 10001 10001 10001", "B": "11110 10001 10001 11110 10001 10001 11110",
        "C": "01111 10000 10000 10000 10000 10000 01111", "D": "11110 10001 10001 10001 10001 10001 11110",
        "E": "11111 10000 10000 11110 10000 10000 11111", "F": "11111 10000 10000 11110 10000 10000 10000",
        "G": "01111 10000 10000 10011 10001 10001 01111", "H": "10001 10001 10001 11111 10001 10001 10001",
        "I": "11111 00100 00100 00100 00100 00100 11111", "J": "00111 00001 00001 00001 00001 10001 01110",
        "K": "10001 10010 10100 11000 10100 10010 10001", "L": "10000 10000 10000 10000 10000 10000 11111",
        "M": "10001 11011 10101 10101 10001 10001 10001", "N": "10001 11001 11001 10101 10011 10011 10001",
        "O": "01110 10001 10001 10001 10001 10001 01110", "P": "11110 10001 10001 11110 10000 10000 10000",
        "Q": "01110 10001 10001 10001 10101 10010 01101", "R": "11110 10001 10001 11110 10100 10010 10001",
        "S": "01111 10000 10000 01110 00001 00001 11110", "T": "11111 00100 00100 00100 00100 00100 00100",
        "U": "10001 10001 10001 10001 10001 10001 01110", "V": "10001 10001 10001 10001 10001 01010 00100",
        "W": "10001 10001 10001 10101 10101 11011 10001", "X": "10001 10001 01010 00100 01010 10001 10001",
        "Y": "10001 10001 01010 00100 00100 00100 00100", "Z": "11111 00001 00010 00100 01000 10000 11111",
        "0": "01110 10001 10011 10101 11001 10001 01110", "1": "00100 01100 00100 00100 00100 00100 01110",
        "2": "01110 10001 00001 00110 01000 10000 11111", "3": "11110 00001 00001 01110 00001 00001 11110",
        "4": "00010 00110 01010 10010 11111 00010 00010", "5": "11111 10000 11110 00001 00001 10001 01110",
        "6": "01110 10000 10000 11110 10001 10001 01110", "7": "11111 00001 00010 00100 01000 01000 01000",
        "8": "01110 10001 10001 01110 10001 10001 01110", "9": "01110 10001 10001 01111 00001 00001 01110",
        "<": "00010 00110 01110 11110 01110 00110 00010", ">": "01000 01100 01110 01111 01110 01100 01000",
        "*": "00000 00000 01110 01110 01110 00000 00000", ".": "00000 00000 00000 00000 00000 01100 01100",
        ",": "00000 00000 00000 00000 01100 00100 01000", "!": "00100 00100 00100 00100 00100 00000 00100",
        "?": "01110 10001 00001 00110 00100 00000 00100", "'": "00100 00100 01000 00000 00000 00000 00000",
        "-": "00000 00000 00000 01110 00000 00000 00000", ":": "00000 01100 01100 00000 01100 01100 00000"}
SIGNS = "".join(FONT)[36:]          # what follows A-Z and 0-9

def font():
    """Every character as an 8 x 16 sprite, one above the other."""
    a = np.zeros((16 * len(FONT), 8), np.uint8)
    for n, rows in enumerate(FONT.values()):
        g = np.zeros((16, 8), np.uint8)
        for y, row in enumerate(rows.split()):
            for x, b in enumerate(row): g[y + 1, x + 1] = 2 * (b == "1")
        a[n * 16:n * 16 + 16] = outline(g)
    return a

hud = np.zeros((32, 64), np.uint8)
hud[2:15, 2:42] = 1                 # health and mana bar frames; the game fills them in

def cloud(blobs):
    a = np.zeros((32, 64), np.uint8)
    for x, y, w, h in blobs: a[y:y + h, x:x + w] = 7
    low = np.roll(a, -3, 0) == 0
    a[(a == 7) & low] = 8
    return a

def reticle():
    """Lock-on marker: a broken ring with four inward arrowheads. The game spins and scales it."""
    a = np.zeros((32, 32), np.uint8)
    for y in range(32):
        for x in range(32):
            dx, dy = x - 15.5, y - 15.5
            d, u, v = math.hypot(dx, dy), max(abs(dx), abs(dy)), min(abs(dx), abs(dy))
            if 12 <= d < 14 and v > 4.5: a[y, x] = 9 if d < 13 else 10       # ring, open at the arrows
            if 9 <= u < 15 and v <= (u - 9) * .6 + .5: a[y, x] = 11 if u < 12 else 10
    p = np.pad(a, 1)
    near = sum(np.roll(p, 1, ax) + np.roll(p, -1, ax) for ax in (0, 1))[1:-1, 1:-1] > 0
    return np.where((a == 0) & near, 1, a).astype(np.uint8)

# chunky 7x11 digits built from two-pixel strokes, like a seven-segment display
SEG = dict(a=(0, 0, 7, 2), b=(5, 0, 2, 6), c=(5, 5, 2, 6), d=(0, 9, 7, 2), e=(0, 5, 2, 6), f=(0, 0, 2, 6), g=(0, 4, 7, 2))
DIGITS = "abcdef bc abged abgcd fgbc afgcd afgedc abc abcdefg abcdfg".split()

def outline(a):
    p = np.pad(a, 1) > 0
    near = sum(np.roll(np.roll(p, i, 0), j, 1) for i in (-1, 0, 1) for j in (-1, 0, 1))[1:-1, 1:-1] > 0
    return np.where((a == 0) & near, 1, a).astype(np.uint8)

def digit(n):
    a = np.zeros((16, 16), np.uint8)
    for s in DIGITS[n]:
        x, y, w, h = SEG[s]
        a[y + 1:y + 1 + h, x + 1:x + 1 + w] = 2
    return outline(a)

TINY = ["75557", "26227", "71747", "71717", "55711", "74717", "74757", "71122", "75757", "75717", "51245"]
def tiny(n):
    """3x5 digit or percent sign for the frame-rate counter."""
    a = np.zeros((8, 8), np.uint8)
    for y, row in enumerate(TINY[n]):
        for x in range(3):
            if int(row) >> (2 - x) & 1: a[y + 1, x + 1] = 2
    return outline(a)

def ammo_icon():
    a = np.zeros((16, 16), np.uint8)
    for y in range(16):
        for x in range(16):
            d = math.hypot(x - 6.5, y - 6.5)
            if d < 5.6: a[y, x] = 12 if d > 4.2 else 13 if d > 2.8 else 11
    return outline(a)

def hammer_icon():
    at = hammer(math.pi / 4, 6, 9)
    a = np.zeros((16, 16), np.uint8)
    for y in range(16):
        for x in range(16):
            k = at(x - 9, y - 6)
            if k is not None: a[y, x] = {1: 9, 2: 11, 3: 9, 4: 10, 5: 10, 6: 12}[k]
    return outline(a)

def box_parts():
    """Corner, side and top edge of the frame in the menus; the game flips them for the others."""
    line = [1, 9, 11, 1, 0, 0, 0, 0]                # from the outside in
    edge = np.array([line] * 32, np.uint8).T
    corner = np.zeros((8, 8), np.uint8)
    for y in range(8):
        for x in range(8):
            d = 5 - math.hypot(5 - x, 5 - y) if x < 5 and y < 5 else min(x, y)
            if d > -.6: corner[y, x] = line[max(0, round(d))]
    return corner, edge.T[:8], edge

def notice():
    a = np.zeros((16, 16), np.uint8)
    a[1:9, 6:9] = 9; a[1:9, 6] = 11; a[8, 6:9] = 0; a[7, 6] = 0; a[7, 8] = 0
    a[10:13, 6:9] = 9
    return outline(a)

oam = [("HUD", hud), ("FONT", font()), *zip(("BOX_CORNER", "BOX_SIDE", "BOX_EDGE"), box_parts()), ("RETICLE", reticle()), ("NOTICE", notice()), ("ICON0", ammo_icon()), ("ICON1", hammer_icon()),
       *[(f"DIGIT{n}", digit(n)) for n in range(10)], *[(f"TINY{n}", tiny(n)) for n in range(11)],
       ("BAR_AMMO", np.zeros((8, 32), np.uint8)), ("BAR_FOE", np.zeros((32, 32), np.uint8)),   # filled in by the game; four enemy bars
       ("CLOUD0", cloud([(2, 18, 58, 5), (8, 14, 44, 5), (16, 10, 28, 5), (24, 7, 14, 4)])),
       ("CLOUD1", cloud([(12, 18, 38, 4), (18, 15, 22, 4), (24, 12, 12, 4)]))]
objpal = [snap(rgb(h)) for h in "000000 101018 fff4dc 5cd652 a4f47c 2890f0 78c8ff f4f4ff c8dcfc ff9c20 f05818 fff0a0 8452fa ff89bd e83848 383848".split()]
tiles = bytearray()
for n, a in oam:
    defs.append((f"OBJ_{n}", 512 + len(tiles) // 32))
    for ty in range(0, a.shape[0], 8):
        for tx in range(0, a.shape[1], 8):
            t = a[ty:ty + 8, tx:tx + 8].reshape(-1, 2)
            tiles.extend((t[:, 0] | t[:, 1] << 4).astype(np.uint8).tobytes())

c15 = lambda c: c[0] >> 3 | c[1] >> 3 << 5 | c[2] >> 3 << 10
FOCAL = 200
recip = [0] + [min((FOCAL << 18) // z, 0x7fffffff) for z in range(1, 1024)]
sky = []
for y in range(160):
    t = min(y / 48, 1)
    sky.append(c15(tuple(int(a + (b - a) * t) for a, b in zip((20, 92, 240), (80, 176, 255)))))

def arr(f, ty, name, vals, attr=""):
    f.write(f"{attr}const {ty} {name}[{len(vals)}] = {{\n")
    for i in range(0, len(vals), 24): f.write(",".join(map(str, vals[i:i + 24])) + ",\n")
    f.write("};\n")

open(f"{out}/sprites.bin", "wb").write(blob)
open(f"{out}/objtiles.bin", "wb").write(tiles)
with open(f"{out}/gfx.h", "w") as f:
    f.write("#pragma once\n#include \"../src/gba.h\"\n"
            "typedef struct { u32 off; s16 w, h, ox, oy; } Frame;\n"
            "extern const Frame frames[]; extern const u8 sprite_data[]; extern const u16 obj_tiles[], obj_tiles_end[];\n"
            "extern const u16 bg_pal[256], obj_pal[], sky_grad[160]; extern const s16 sin_tab[4096];\n"
            "extern const s32 recip_z[1024], recip_dy[512];   /* in IWRAM */\n")
    f.write(f"#define OBJ_PAL_LEN {len(objpal)}\n#define FOCAL {FOCAL}\n")
    for n, v in defs: f.write(f"#define {n} {v}\n")
    f.write(f"#define FONT_SIGNS \"{SIGNS}\"\n")
    for i, (n, _) in enumerate(WORLD): f.write(f"#define C_{n} {i + 1}\n")
with open(f"{out}/gfx.c", "w") as f:
    f.write('#include "gfx.h"\n')
    f.write(f"const Frame frames[{len(frames)}] = {{\n" + ",\n".join("{%d,%d,%d,%d,%d}" % t for t in frames) + "};\n")
    arr(f, "u16", "bg_pal", [c15(c) for c in pal]); arr(f, "u16", "obj_pal", [c15(c) for c in objpal])
    arr(f, "u16", "sky_grad", sky)
    arr(f, "s16", "sin_tab", [round(math.sin(i * math.tau / 4096) * 16384) for i in range(4096)])
    fast = '__attribute__((section(".iwram.tables"))) '
    arr(f, "s32", "recip_z", recip, fast)
    arr(f, "s32", "recip_dy", [0] + [(1 << 20) // i for i in range(1, 512)], fast)
print(f"{len(frames)} frames, {len(blob) // 1024} KB sprites, {len(tiles)} B OBJ tiles")
