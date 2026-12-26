"""Minimal mGBA (libretro) driver for scripted play-tests."""
import ctypes as C, glob, os, struct
from PIL import Image
CORE = os.environ.get("MGBA_CORE") or (glob.glob("/usr/lib/*/libretro/mgba_libretro.so") + [""])[0]
KEYS = dict(B=0, SELECT=2, START=3, UP=4, DOWN=5, LEFT=6, RIGHT=7, A=8, L=10, R=11)

class _Desc(C.Structure):
    _fields_ = [("flags", C.c_uint64), ("ptr", C.c_void_p), ("offset", C.c_size_t), ("start", C.c_size_t),
                ("select", C.c_size_t), ("disconnect", C.c_size_t), ("len", C.c_size_t), ("space", C.c_char_p)]
class _Map(C.Structure): _fields_ = [("d", C.POINTER(_Desc)), ("n", C.c_uint)]
class _Game(C.Structure):
    _fields_ = [("path", C.c_char_p), ("data", C.c_void_p), ("size", C.c_size_t), ("meta", C.c_char_p)]

class Emu:
    FIELDS = "magic ticks frames paused grounded x y z yaw facing shots lock ret_x ret_y ammo reload health hp foe_state foe_x foe_z knives mana dash weapon pick swing h1 h2 h3 fps load boxes drown left page show_fps".split()
    def __init__(self, rom):
        self.lib = L = C.CDLL(CORE); self.keys = set(); self.mem = {}; self.fmt = 0; self.img = None; self.n = 0
        T = C.CFUNCTYPE
        self.cb = [T(C.c_bool, C.c_uint, C.c_void_p)(self._env), T(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)(self._video),
                   T(None, C.c_int16, C.c_int16)(lambda *a: None), T(C.c_size_t, C.c_void_p, C.c_size_t)(lambda d, n: n),
                   T(None)(lambda: None), T(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)(self._input)]
        for n, c in zip(("environment", "video_refresh", "audio_sample", "audio_sample_batch", "input_poll", "input_state"), self.cb):
            getattr(L, "retro_set_" + n)(c)
        L.retro_init()
        self.rom = open(rom, "rb").read(); self.buf = C.create_string_buffer(self.rom, len(self.rom))
        g = _Game(rom.encode(), C.cast(self.buf, C.c_void_p), len(self.rom), None)
        L.retro_load_game.restype = C.c_bool
        assert L.retro_load_game(C.byref(g)), "ROM did not load"
    def _env(self, cmd, data):
        cmd &= 0xffff
        if cmd == 10: self.fmt = C.cast(data, C.POINTER(C.c_int))[0]; return True
        if cmd == 36:
            m = C.cast(data, C.POINTER(_Map))[0]
            self.mem = {m.d[i].start: m.d[i].ptr for i in range(m.n)}; return True
        return False
    def _video(self, d, w, h, pitch):
        if d: self.img = (C.string_at(d, pitch * h), w, h, pitch)
    def _input(self, port, dev, idx, i):
        if port or dev != 1: return 0
        if i == 256: return sum(1 << KEYS[k] for k in self.keys)
        return int(any(KEYS[k] == i for k in self.keys))
    def run(self, frames, *keys):
        self.keys = set(keys)
        for _ in range(frames): self.lib.retro_run(); self.n += 1
        self.keys = set()
    def tap(self, *keys, after=0): self.run(3, *keys); self.run(after) if after else None
    def state(self):
        v = struct.unpack("<5I3i3I26i", C.string_at(self.mem[0x02000000], 148))
        s = dict(zip(self.FIELDS, v))
        for k in ("x", "y", "z", "foe_x", "foe_z"): s[k] = round(s[k] / 65536, 2)
        return s
    def shot(self, scale=1):
        d, w, h, p = self.img
        im = Image.frombuffer("RGB", (w, h), d, "raw", {0: "BGR;15", 1: "BGRX", 2: "BGR;16"}[self.fmt], p, 1)
        return im.resize((w * scale, h * scale), 0)
def sheet(ims, cols, path):
    w, h = ims[0].size; o = Image.new("RGB", (w * cols, h * (-(-len(ims) // cols))))
    for i, m in enumerate(ims): o.paste(m, (i % cols * w, i // cols * h))
    o.save(path)
