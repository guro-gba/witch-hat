"""Colour reduction to GBA 15-colour palettes."""
import numpy as np

def snap(c):
    """Round an 8-bit RGB triple to the nearest GBA 15-bit colour."""
    q = [min((int(v) + 4) >> 3, 31) for v in c]
    return tuple(v << 3 | v >> 2 for v in q)

# Lunelle uses 28 colours. Merged by hand so her outline, hat folds and hair survive.
# The first colour in each row represents the row.
_LUNELLE = """211934
392946 313053
56415b 451f36
525381 5c548c
796079
a78a97
9c9cde b6b8ec 797fc0 9c84c3
995050 9b543e 732e43
b85164 ea4956
e88986 ff9190 ca7762
eda951
f8afa2 edb4d0
ffd3bd
fff0d9 fffbe9 fff8bf
ffe187"""

def _hex(s):
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))

LUNELLE = {_hex(x): snap(_hex(row.split()[0]))
           for row in _LUNELLE.split("\n") for x in row.split()}

def _lab(c):
    c = np.asarray(c, float) / 255
    c = np.where(c > .04045, ((c + .055) / 1.055) ** 2.4, c / 12.92)
    m = np.array([[.4124, .2126, .0193], [.3576, .7152, .1192], [.1805, .0722, .9505]])
    x = c @ m / [.9505, 1, 1.089]
    f = np.where(x > .008856, np.cbrt(x), 7.787 * x + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]),
                     200 * (f[..., 1] - f[..., 2])], -1)

def auto_map(pixels, n=15):
    """k-means in Lab space. Returns {source rgb: palette rgb}, deterministic."""
    u, c = np.unique(pixels, axis=0, return_counts=True)
    L, w = _lab(u), c ** .5      # softened weights keep small accents such as eyes
    best = None
    for seed in range(60):
        r = np.random.default_rng(seed)
        C = [L[np.argmin(L[:, 0])]]
        while len(C) < n:
            d = ((L[:, None] - np.array(C)) ** 2).sum(2).min(1) * w
            C.append(L[r.choice(len(L), p=d / d.sum())])
        C = np.array(C)
        for _ in range(40):
            k = ((L[:, None] - C) ** 2).sum(2).argmin(1)
            for i in range(n):
                if (k == i).any():
                    C[i] = np.average(L[k == i], axis=0, weights=w[k == i])
        e = (((L - C[k]) ** 2).sum(1) * w).sum()
        if best is None or e < best[0]:
            best = (e, k.copy())
    k = best[1]
    pal = [snap(np.average(u[k == i], axis=0, weights=w[k == i]).round())
           if (k == i).any() else (0, 0, 0) for i in range(n)]
    return {tuple(int(v) for v in s): pal[i] for s, i in zip(u, k)}
