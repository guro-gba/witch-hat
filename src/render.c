/* Flat-shaded polygon renderer for mode 4. This whole file is built as ARM code and runs
   from IWRAM. Verticals stay vertical: the camera only yaws, and looks down by shifting the
   horizon. Depth order comes from sorting boxes and sprites, so there is no z-buffer. */
#include "game.h"
#include "gfx.h"

typedef struct { s32 x, y, z; } Vec;      /* view space, Q8, y down */
#define NEAR U(0.4)
#define W 240
#define H 160

static u16 *page;
static s32 cs, sn;
static const Camera *cam;
static int bottom = H;                    /* sprites are cut off below this line */
static int mesh_fill;                     /* draw every other line (see-through) */
typedef struct { s32 lx, ls, rx, rs; int rows; u32 color; } Spans;
void fill_spans(u16 *row, const Spans *s);          /* crt0.s */

s32 isin(u32 a) { return sin_tab[(a >> 4) & 4095]; }
s32 icos(u32 a) { return sin_tab[((a >> 4) + 1024) & 4095]; }

static inline s32 persp(s32 z) {
    return z < 1024 ? recip_z[z] : z < 2048 ? recip_z[z >> 1] >> 1 : z < 4096 ? recip_z[z >> 2] >> 2 :
           z < 8192 ? recip_z[z >> 3] >> 3 : recip_z[(z >> 5) & 1023] >> 5;
}
static inline int proj_x(const Vec *v) { return 120 + ((v->x * persp(v->z) + (1 << 17)) >> 18); }
static inline int proj_y(const Vec *v) { return HORIZON + ((v->y * persp(v->z) + (1 << 17)) >> 18); }

/* For the game code: screen position of a world point. Returns its depth, Q8 (0 = behind). */
s32 project(const Camera *c, s32 x, s32 y, s32 z, int *sx, int *sy) {
    s32 co = icos(c->yaw), si = isin(c->yaw);
    x -= c->x; z -= c->z;
    Vec v = { (x * co - z * si) >> 14, c->y - y, (x * si + z * co) >> 14 };
    if (v.z < NEAR || v.x > v.z || -v.x > v.z || v.y > 2 * v.z || -v.y > 2 * v.z) return 0;
    *sx = proj_x(&v); *sy = proj_y(&v);
    return v.z;
}

static inline Vec to_view(s32 x, s32 y, s32 z) {
    x -= cam->x; z -= cam->z;
    return (Vec){ (x * cs - z * sn) >> 14, cam->y - y, (x * sn + z * cs) >> 14 };
}

/* Clip against near, |x| <= BAND z and |y| <= z. The guard band keeps 32-bit maths safe, and a
   wide one saves most of the clipping: drawing past the sides of the screen costs little. */
#define BAND 3
static inline s32 plane(const Vec *v, int p) {
    switch (p) {
    case 0: return v->z - NEAR;
    case 1: return v->z * BAND + v->x;
    case 2: return v->z * BAND - v->x;
    case 3: return v->z + v->y;
    default: return v->z - v->y;
    }
}
static inline int outcode(const Vec *v) {
    s32 x = v->x, y = v->y, z = v->z;
    return (z < NEAR) | (z < -x) << 1 | (z < x) << 2 | (z < -y) << 3 | (z < y) << 4;
}

static inline int clipcode(const Vec *v) {
    s32 x = v->x, y = v->y, z = v->z, w = z * BAND;
    return (z < NEAR) | (w < -x) << 1 | (w < x) << 2 | (z < -y) << 3 | (z < y) << 4;
}
/* a / b in 1/4096, for 0 <= a < b. The compiler's own division is slow and sits in the cartridge. */
static inline s32 fraction(u32 a, u32 b) {
    u32 q = 0;
#pragma GCC unroll 12
    for (int i = 0; i < 12; i++) { a <<= 1; q <<= 1; if (a >= b) { a -= b; q |= 1; } }
    return q;
}

static __attribute__((noinline)) void poly(const Vec *v, int n, int color) {
    Vec buf[2][12];
    int any = 0, all = 31;
    for (int i = 0; i < n; i++) { int o = outcode(&v[i]); all &= o; any |= o; }
    if (all) return;
    if (any) { any = 0; for (int i = 0; i < n; i++) any |= clipcode(&v[i]); }
    for (int p = 0, b = 0; any >> p; p++) {
        if (!(any >> p & 1)) continue;
        Vec *d = buf[b]; int m = 0;
        for (int i = 0; i < n; i++) {
            const Vec *a = &v[i], *c = &v[i + 1 == n ? 0 : i + 1];
            s32 da = plane(a, p), dc = plane(c, p);
            if (da >= 0) d[m++] = *a;
            if ((da ^ dc) < 0) {
                /* always interpolate from the inside vertex so shared edges match */
                if (da < 0) { const Vec *t = a; a = c; c = t; s32 k = da; da = dc; dc = k; }
                s32 t = fraction(da, da - dc);
                d[m++] = (Vec){ a->x + (((c->x - a->x) * t) >> 12), a->y + (((c->y - a->y) * t) >> 12),
                                a->z + (((c->z - a->z) * t) >> 12) };
            }
        }
        if (m < 3) return;
        v = d; n = m; b ^= 1;
    }
    int sx[12], sy[12], x0 = 9999, x1 = -9999, y0 = 9999, y1 = -9999;
    for (int i = 0; i < n; i++) {
        s32 z = v[i].z < NEAR ? NEAR : v[i].z, r = persp(z);
        int x = sx[i] = 120 + ((v[i].x * r + (1 << 17)) >> 18);
        int y = sy[i] = HORIZON + ((v[i].y * r + (1 << 17)) >> 18);
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    if (x1 <= 0 || x0 >= W || y1 <= 0 || y0 >= H || y0 == y1) return;
    s32 area = 0;
    for (int i = 1; i + 1 < n; i++)
        area += (sx[i] - sx[0]) * (sy[i + 1] - sy[0]) - (sx[i + 1] - sx[0]) * (sy[i] - sy[0]);
    if (!area) return;
    /* Walk down both sides at once from the top corner. Positive area = clockwise on screen,
       so the right side follows the corners in order and the left side goes backwards. */
    int top = 0;
    while (sy[top] != y0) top++;
    int li = top, ri = top, l_end = -9999, r_end = -9999, left = 2 * n;
    int ld = area > 0 ? n - 1 : 1, rd = n - ld;
    if (y1 > H) y1 = H;
    int y = y0 < 0 ? 0 : y0;
    Spans e = { .color = color * 0x01010101u };
    while (y < y1) {
        while (l_end <= y) {
            if (!left--) return;
            int a = li; li += ld; if (li >= n) li -= n;
            l_end = sy[li];
            if (l_end <= y) continue;
            e.ls = l_end == sy[a] ? 0 : ((sx[li] - sx[a]) * recip_dy[l_end - sy[a]]) >> 4;
            e.lx = (sx[a] << 16) + 0x8000 + e.ls * (y - sy[a]);
        }
        while (r_end <= y) {
            if (!left--) return;
            int a = ri; ri += rd; if (ri >= n) ri -= n;
            r_end = sy[ri];
            if (r_end <= y) continue;
            e.rs = r_end == sy[a] ? 0 : ((sx[ri] - sx[a]) * recip_dy[r_end - sy[a]]) >> 4;
            e.rx = (sx[a] << 16) + 0x8000 + e.rs * (y - sy[a]);
        }
        int end = l_end < r_end ? l_end : r_end;
        if (end > y1) end = y1;
        u16 *row = page + y * (W / 2);
        if (mesh_fill) {
            e.rows = 1;
            for (int k = y; k < end; k++, row += W / 2, e.lx += e.ls, e.rx += e.rs) if (!(k & 1)) fill_spans(row, &e);
        } else {
            e.rows = end - y;
            fill_spans(row, &e);
            e.lx += e.ls * e.rows; e.rx += e.rs * e.rows;
        }
        y = end;
    }
}

static inline Vec lerp(const Vec *a, const Vec *b, s32 t) {   /* t: 0..256 */
    return (Vec){ a->x + (((b->x - a->x) * t) >> 8), a->y + (((b->y - a->y) * t) >> 8),
                  a->z + (((b->z - a->z) * t) >> 8) };
}

/* One rock face: base colour, slanted dark strips, grass lip. Order: bottom l/r, top l/r. */
static void rock_face(const Vec *bl, const Vec *br, const Vec *tl, const Vec *tr,
                      int strips, s32 lip, int side) {
    Vec q[4] = { *tl, *tr, *br, *bl };
    int o = 31;
    for (int i = 0; i < 4; i++) o &= outcode(&q[i]);
    if (o) return;
    poly(q, 4, side ? C_ROCK2_L : C_ROCK_L);
    int d = 256 / strips;
    Vec top = { tr->x - tl->x, tr->y - tl->y, tr->z - tl->z }, bot = { br->x - bl->x, br->y - bl->y, br->z - bl->z };
    for (int i = 0; i < strips; i++) {
        s32 a = i * d + (i & 1 ? d / 4 : 0), w = d * 7 / 16, sk = d * 5 / 16;
        s32 b1 = a + w, t0 = a + sk, t1 = b1 + sk;
        if (t1 > 256) t1 = 256;
#define AT(p, e, t) (Vec){ p->x + (e.x * (t) >> 8), p->y + (e.y * (t) >> 8), p->z + (e.z * (t) >> 8) }
        Vec s[4];
        s[0] = AT(tl, top, t0);
        s[3] = AT(bl, bot, a);
        s[1] = AT(tl, top, t1);
        s[2] = AT(bl, bot, b1);
        poly(s, 4, side ? C_ROCK2_D : C_ROCK_D);
    }
    Vec g[4] = { *tl, *tr, lerp(tr, br, lip), lerp(tl, bl, lip) };
    poly(g, 4, C_LIP);
}

static void shadow(const Billboard *b, const Box *on) {
    static const s8 ox[8] = { 100, 71, 0, -71, -100, -71, 0, 71 }, oz[8] = { 0, 71, 100, 71, 0, -71, -100, -71 };
    Vec v[8];
    for (int i = 0; i < 8; i++) {
        s32 x = b->x + ((ox[i] * b->shadow) >> 5), z = b->z + ((oz[i] * b->shadow) >> 5);
        if (on) {
            s32 t = on->taper;
            if (x < on->x0 + t) x = on->x0 + t;
            if (x > on->x1 - t) x = on->x1 - t;
            if (z < on->z0 + t) z = on->z0 + t;
            if (z > on->z1 - t) z = on->z1 - t;
        }
        v[i] = to_view(x, b->shadow_y, z);
    }
    poly(v, 8, on ? C_SHADOW_TOP : C_SHADOW);
}

static void draw_box(const Box *b, s32 dist) {
    s32 t = b->taper, h = b->y1 - b->y0;
    Vec lo[4], hi[4];
    const s32 bx[4] = { b->x0, b->x1, b->x1, b->x0 }, bz[4] = { b->z0, b->z0, b->z1, b->z1 };
    const s32 tx[4] = { b->x0 + t, b->x1 - t, b->x1 - t, b->x0 + t };
    const s32 tz[4] = { b->z0 + t, b->z0 + t, b->z1 - t, b->z1 - t };
    for (int i = 0; i < 4; i++) { lo[i] = to_view(bx[i], b->y0, bz[i]); hi[i] = to_view(tx[i], b->y1, tz[i]); }
    /* the sides lean, so compare the camera with the side at the camera's own height */
    s32 in = t ? t * (cam->y - b->y0) / h : 0;
    int vis[4] = { cam->z < b->z0 + in, cam->x > b->x1 - in, cam->z > b->z1 - in, cam->x < b->x0 + in };
    s32 lip = (h > U(1) ? U(0.22) * 256 : U(0.15) * 256) / h;
    for (int i = 0; i < 4; i++) {
        if (!vis[i]) continue;
        int j = (i + 1) & 3;
        s32 len = i & 1 ? b->z1 - b->z0 : b->x1 - b->x0;
        int strips = b->scenery ? len >> 10 : (len + U(.8)) / U(1.6);   /* 1 per 4 or 1.6 units */
        if (dist > U(16)) strips = (strips + 1) >> 1;          /* fewer stripes far away */
        if (strips < 1) strips = 1;
        rock_face(&lo[i], &lo[j], &hi[i], &hi[j], strips, lip, i & 1);
    }
    if (cam->y > b->y1) poly(hi, 4, C_TOP);
    else if (cam->y < b->y0) poly(lo, 4, C_ROCK_BOT);
}

/* Scaled sprite drawn into the page, two pixels at a time (VRAM has no byte writes).
   Rows are fetched whole into fast RAM: the cartridge is slow to read byte by byte. */
static void blit(const Frame *f, int sx, int sy, s32 scale, int flash) {
    static u8 cols[W + 2] __attribute__((aligned(4)));
    static u32 line[34];
    if (!f->w) return;
    int dw = (f->w * scale + 128) >> 8, dh = (f->h * scale + 128) >> 8;
    if (dw < 1 || dh < 1 || dw > 500 || dh > 500) return;
    int x = sx + ((f->ox * scale) >> 8), y = sy + ((f->oy * scale) >> 8);
    int x0 = x < 0 ? 0 : x, x1 = x + dw > W ? W : x + dw, y0 = y < 0 ? 0 : y, y1 = y + dh > bottom ? bottom : y + dh;
    if (x0 >= x1 || y0 >= y1) return;
    s32 du = (f->w * recip_dy[dw]) >> 4, dv = (f->h * recip_dy[dh]) >> 4;
    s32 u = (x0 - x) * du + (du >> 1), v = (y0 - y) * dv + (dv >> 1);
    for (int i = x0; i < x1; i++, u += du) cols[i] = u >> 16;
    const u8 *src = sprite_data + f->off;
    u16 *row = page + y0 * (W / 2);
    u8 *s = 0;
    int any = 0, have = -1, l = x0, r = x1;
    for (int j = y0; j < y1; j++, row += W / 2, v += dv) {
        if (v >> 16 != have) {
            have = v >> 16;
            const u8 *from = src + have * f->w;
            const u32 *w = (const u32 *)((u32)from & ~3);
            s = (u8 *)line + ((u32)from & 3);
            int n = (((u32)from & 3) + f->w + 3) >> 2;
            int first = n, last = -1;
            for (int k = 0; k < n; k++) if ((line[k] = w[k])) { last = k; if (first == n) first = k; }
            any = last >= 0;
            /* only the columns between the first and last filled pixels, give or take one */
            int skew = (u32)from & 3;
            l = x + (((first * 4 - skew) * scale) >> 8) - 1; r = x + (((last * 4 + 4 - skew) * scale) >> 8) + 2;
            if (l < x0) l = x0;
            if (r > x1) r = x1;
            if (flash) for (int k = 0; k < f->w; k++) if (s[k]) s[k] = C_WHITE;
        }
        if (!any) continue;
        int i = l;
        if (i & 1 && i < r) { u32 c = s[cols[i]]; if (c) row[i >> 1] = (row[i >> 1] & 0xff) | c << 8; i++; }
        u16 *d = row + (i >> 1);
        const u16 *c2 = (const u16 *)(cols + i);
        for (int pairs = (r - i) >> 1; pairs > 0; pairs--, d++) {
            u32 c = *c2++, a = s[c & 255], b = s[c >> 8];
            if (a) *d = b ? a | b << 8 : (*d & 0xff00) | a;
            else if (b) *d = (*d & 0xff) | b << 8;
        }
        if (r > i) i += (r - i) & ~1;
        if (i < r) { u32 c = s[cols[i]]; if (c) row[i >> 1] = (row[i >> 1] & 0xff00) | c; }
    }
}

/* The player is always drawn 1:1 on an even column, and frames start on a word: no scaling needed. */
static int blit_plain(const Frame *f, int sx, int sy, int flash) {
    int x = sx + f->ox, y = sy + f->oy, y0 = y < 0 ? 0 : y, y1 = y + f->h > bottom ? bottom : y + f->h;
    if (x < 0 || x + f->w > W || x & 1) return 0;
    const u32 *s = (const u32 *)(sprite_data + f->off + (y0 - y) * f->w);
    int words = f->w >> 2;
    for (int j = y0; j < y1; j++) {
        u16 *d = page + j * (W / 2) + (x >> 1);
        for (int k = words; k > 0; k--, d += 2) {
            u32 c = *s++;
            if (!c) continue;
            if (flash) c = (c & 0xff ? C_WHITE : 0) | (c & 0xff00 ? C_WHITE << 8 : 0) | (c & 0xff0000 ? C_WHITE << 16 : 0) | (c >> 24 ? (u32)C_WHITE << 24 : 0);
            u32 a = c & 0xff, b = c & 0xff00;
            if (a && b) d[0] = c;
            else if (a) d[0] = (d[0] & 0xff00) | a;
            else if (b) d[0] = (d[0] & 0xff) | b;
            c >>= 16; a = c & 0xff; b = c & 0xff00;
            if (a && b) d[1] = c;
            else if (a) d[1] = (d[1] & 0xff00) | a;
            else if (b) d[1] = (d[1] & 0xff) | b;
        }
    }
    return 1;
}

static void draw_billboard(const Billboard *b, int is_player) {
    Vec v = to_view(b->x, b->y, b->z);
    if (is_player) {                       /* fixed distance: always 1:1 and pixel steady */
        if (b->dip == 2) return;
        if (b->dip) { Vec s = to_view(b->x, WATER, b->z); bottom = proj_y(&s); if (bottom > H) bottom = H; }
        const Frame *f = &frames[b->frame];
        int x = proj_x(&v) & ~1, y = proj_y(&v);
        if (!blit_plain(f, x, y, b->flash)) blit(f, x, y, 256, b->flash);
        bottom = H;
        return;
    }
    if (v.z < (b->shadow ? U(3.8) : U(1.5)) ||   /* skip enemies crowding the camera */
         v.x > v.z || -v.x > v.z || v.y > 2 * v.z || -v.y > v.z) return;
    /* CAM_DIST / z, reusing the perspective table (FOCAL << 18) / z */
    s32 k = (persp(v.z) >> 8) * (CAM_DIST * 256 / FOCAL) >> 10;
    blit(&frames[b->frame], proj_x(&v), proj_y(&v), (k * b->scale) >> 8, b->flash);
}

static void backdrop(void) {
    /* peaks: bearing (1/256 turn), half width, height; drawn at infinity */
    static const u8 peak[][3] = { {4,20,24}, {24,16,17}, {40,22,27}, {62,18,18}, {82,22,25}, {104,17,16},
        {122,21,24}, {144,18,17}, {162,22,27}, {184,16,16}, {202,21,23}, {222,19,18}, {240,18,20} };
    for (u32 i = 0; i < sizeof peak / 3; i++) {
        u16 a = (peak[i][0] << 8) - cam->yaw;
        s32 c = icos(a), s = isin(a);
        if (c < 4000) continue;
        s32 z = c >> 1, x = s >> 1, wx = (peak[i][1] * c) >> 9, wz = -(peak[i][1] * s) >> 9, h = peak[i][2] * 40;
        Vec l = { x - wx * 2, 0, z - wz * 2 }, r = { x + wx * 2, 0, z + wz * 2 }, t = { x, -h, z };
        Vec m = { x + wx / 2, 0, z + wz / 2 };
        Vec tri[3] = { l, t, r }, lit[3] = { t, r, m };
        poly(tri, 3, C_MOUNT_D);
        poly(lit, 3, C_MOUNT_L);
    }
}

static void ground(void) {
    static const s8 shape[4][12] = {       /* six points in 1/64 of a cell */
        { -28,-10, -8,-24, 22,-18, 30,6, 6,22, -20,14 }, { -20,-20, 10,-28, 28,-4, 16,20, -8,26, -30,8 },
        { -30,-4, -12,-16, 16,-14, 28,0, 12,12, -16,10 }, { -14,-26, 8,-22, 20,2, 12,26, -10,24, -22,0 } };
    s32 cx = (cam->x + ((sn * 13) >> 6)) / U(4), cz = (cam->z + ((cs * 13) >> 6)) / U(4);
    for (int j = cz - 5; j <= cz + 5; j++)
        for (int i = cx - 5; i <= cx + 5; i++) {
            u32 k = (u32)(i * 73856093) ^ (u32)(j * 19349663); k ^= k >> 13; k *= 0x5bd1e995; k ^= k >> 15;
            if ((k & 7) > 4) continue;
            s32 px = i * U(4) + ((k >> 8) & 511), pz = j * U(4) + ((k >> 17) & 511);
            Vec c = to_view(px, 0, pz);
            if (c.z < -U(2) || c.z > U(26) || c.x > c.z + U(3) || -c.x > c.z + U(3)) continue;
            const s8 *s = shape[(k >> 4) & 3];
            Vec v[6];
            int far = c.z > U(11), count = far ? 4 : 6;     /* only a few pixels tall back there */
            for (int n = 0; n < count; n++, s += far && n != 2 ? 4 : 2) {
                s32 x = s[0] * 10, z = s[1] * 10;
                v[n] = (Vec){ c.x + ((x * cs - z * sn) >> 14), c.y, c.z + ((x * sn + z * cs) >> 14) };
            }
            poly(v, count, k & 8 ? C_GRASS_LIGHT : C_GRASS_DARK);
        }
    for (int i = 0; i < num_paths; i++) {
        const PathSeg *p = &paths[i];
        Vec v[4] = { to_view(p->x0 - p->w, 0, p->z0), to_view(p->x1 - p->w, 0, p->z1),
                     to_view(p->x1 + p->w, 0, p->z1), to_view(p->x0 + p->w, 0, p->z0) };
        poly(v, 4, i & 1 ? C_PATH_DARK : C_PATH);
    }
}

ROM_CODE static void quad(s32 x0, s32 z0, s32 x1, s32 z1, s32 x2, s32 z2, s32 x3, s32 z3, s32 low, int color) {
    Vec v[4] = { to_view(x0, 0, z0), to_view(x1, 0, z1), to_view(x2, low, z2), to_view(x3, low, z3) };
    poly(v, 4, color);
}
/* The channel is painted onto the ground: its outline in water, then the bank facing the camera. */
ROM_CODE static void draw_river(void) {
    if (!num_river) return;
    for (int i = 0; i < num_river * 2; i++) {      /* all the water first, then the banks */
        const RiverSeg *r = &river[i % num_river];
        s32 w = r->w;
        Vec v[4] = { to_view(r->x0, 0, r->z0 + w), to_view(r->x1, 0, r->z1 + w), to_view(r->x1, 0, r->z1 - w), to_view(r->x0, 0, r->z0 - w) };
        if (outcode(&v[0]) & outcode(&v[1]) & outcode(&v[2]) & outcode(&v[3])) continue;
        if (i < num_river) {
            poly(v, 4, C_WATER);
            s32 len = r->x1 - r->x0, dz = r->z1 - r->z0, q = recip_dy[len >> 6] >> 6;
            for (int k = 0; k < 3; k++) {              /* glints drifting east */
                s32 a = (k * len / 3 + (cam->time * 5 >> 1) + k * 90) % (len - U(1.6)), b = a + U(1.6);
                s32 off = (k - 1) * U(.8) - U(.1);
                s32 za = r->z0 + off + (((dz * (a >> 2)) >> 4) * q >> 14), zb = r->z0 + off + (((dz * (b >> 2)) >> 4) * q >> 14);
                Vec c = to_view(r->x0 + a, 0, za);
                if (c.z < -U(1) || c.z > U(15) || c.x > c.z + U(2) || -c.x > c.z + U(2)) continue;
                quad(r->x0 + a, za + 20, r->x0 + b, zb + 20, r->x0 + b, zb - 5, r->x0 + a, za - 5, 0, C_WATER_L);
            }
            continue;
        }
        s32 mid = cam->x < r->x0 ? r->z0 : cam->x > r->x1 ? r->z1 : river_mid(cam->x);
        if (cam->z < mid + w) {                    /* in the middle, both show */
            Vec b[4] = { v[0], v[1], v[1], v[0] }; b[2].y -= WATER; b[3].y -= WATER; poly(b, 4, C_BANK);
        }
        if (cam->z > mid - w) { Vec b[4] = { v[3], v[2], v[2], v[3] }; b[2].y -= WATER; b[3].y -= WATER; poly(b, 4, C_BANK); }
    }
    s32 z = river_mid(bridge_x), l = bridge_x - bridge_w, h = bridge_x + bridge_w, end = U(2);
    quad(l, z + end, h, z + end, h, z - end, l, z - end, 0, C_PLANK);
    if (cam->z < z - end) quad(l, z - end, h, z - end, h, z - end, l, z - end, -U(.15), C_PLANK_D);
    Vec near = to_view(bridge_x, 0, z);
    if (near.z > -U(3) && near.z < U(14)) for (s32 p = -end; p < end; p += U(.5)) quad(l, z + p + 20, h, z + p + 20, h, z + p, l, z + p, 0, C_PLANK_D);
}

/* ---- depth order ---- */
typedef struct { s16 x0, x1, y0, y1, z0, z1, l, r; s32 dist; s8 box, bb; } Item;

/* True if nothing in j can cover any part of k as seen from the camera. */
static inline int clear_of(const Item *k, const Item *j) {
    if (k->r <= j->l || j->r <= k->l) return 1;
    if (k->box < 0 && j->box < 0) return j->dist >= k->dist;      /* sprites: simply back to front */
    return (k->x1 <= j->x0 && cam->x <= j->x0) || (k->x0 >= j->x1 && cam->x >= j->x1) ||
           (k->z1 <= j->z0 && cam->z <= j->z0) || (k->z0 >= j->z1 && cam->z >= j->z1) ||
           (k->y1 <= j->y0 && cam->y <= j->y0) || (k->y0 >= j->y1 && cam->y >= j->y1);
}

/* Screen x range of a footprint; 0 if it is entirely off screen. */
static int extent(Item *it) {
    int l = 9999, r = -9999, front = 0, behind = 0;
    for (int i = 0; i < 4; i++) {
        Vec v = to_view(i & 1 ? it->x1 : it->x0, 0, i & 2 ? it->z1 : it->z0);
        if (v.z < NEAR) { behind = 1; continue; }
        front = 1;
        int x = v.x > v.z * 2 ? 520 : v.x < -v.z * 2 ? -280 : proj_x(&v);
        if (x < l) l = x;
        if (x > r) r = x;
    }
    if (!front) return 0;
    if (behind) { l = -9999; r = 9999; }
    it->l = l; it->r = r;
    return r > 0 && l < W;
}

static int hides_player(const Box *b, const Billboard *p) {
    for (int i = 1; i < 8; i++) {          /* walk from the player's chest to the camera */
        s32 x = p->x + ((cam->x - p->x) * i >> 3), z = p->z + ((cam->z - p->z) * i >> 3);
        s32 y = p->y + U(.6) + ((cam->y - p->y - U(.6)) * i >> 3);
        if (x > b->x0 - U(.4) && x < b->x1 + U(.4) && z > b->z0 - U(.4) && z < b->z1 + U(.4) &&
            y > b->y0 - U(.2) && y < b->y1) return 1;
    }
    return 0;
}

void render_scene(u16 *pg, const Camera *c, const Billboard *bb, int nbb, const Billboard *player) {
    static Item items[MAX_ACTIVE + MAX_DRAWN];
    static u8 order[MAX_ACTIVE + MAX_DRAWN];
    page = pg; cam = c; cs = icos(c->yaw); sn = isin(c->yaw); mesh_fill = 0;

    fill_words(page, 0, 240 * HORIZON);                          /* colour 0 = sky */
    backdrop();
    fill_words(page + HORIZON * 120, C_GRASS_FAR * 0x01010101u, 240 * 4);
    fill_words(page + (HORIZON + 4) * 120, C_GRASS * 0x01010101u, 240 * 110);
   
    ground();
    draw_river();
   

    int n = 0;
    for (int i = 0; i < num_boxes; i++) {
        const Box *b = &boxes[i];
        Item *it = &items[n];
        if (b->x1 < b->x0) continue;                             /* empty slot */
        *it = (Item){ b->x0, b->x1, b->y0, b->y1, b->z0, b->z1, 0, 0, 0, i, -1 };
        if (extent(it)) n++;
    }
    for (int i = 0; i < nbb; i++) {
        const Billboard *b = &bb[i];
        s32 r = b->radius;
        Item *it = &items[n];
        *it = (Item){ b->x - r, b->x + r, b->y, b->y + b->height, b->z - r, b->z + r, 0, 0, 0, -1, i };
        if (!extent(it)) continue;
        it->l -= 12; it->r += 12;          /* art is a little wider than its footprint */
        n++;
        if (b->shadow && b->support < 0) shadow(b, 0);
    }
    for (int i = 0; i < n; i++) {
        Item *it = &items[i];
        s32 dx = ((it->x0 + it->x1) >> 1) - cam->x, dz = ((it->z0 + it->z1) >> 1) - cam->z;
        it->dist = (dx * sn + dz * cs) >> 14;
        int j = i;
        while (j && items[order[j - 1]].dist < it->dist) { order[j] = order[j - 1]; j--; }
        order[j] = i;
    }
   
    for (int i = 0; i < n; i++) {
        int pick = i;
        for (int j = i; j < n; j++) {
            int ok = 1;
            for (int k = i; k < n && ok; k++) ok = k == j || clear_of(&items[order[k]], &items[order[j]]);
            if (ok) { pick = j; break; }
        }
        u8 o = order[pick];
        for (; pick > i; pick--) order[pick] = order[pick - 1];
        order[i] = o;
        const Item *it = &items[o];
        if (it->box >= 0) {
            mesh_fill = hides_player(&boxes[it->box], player);
            draw_box(&boxes[it->box], it->dist);
            for (int k = 0; k < nbb; k++)
                if (bb[k].shadow && bb[k].support == it->box && cam->y > boxes[it->box].y1) shadow(&bb[k], &boxes[it->box]);
            mesh_fill = 0;
        } else draw_billboard(&bb[it->bb], &bb[it->bb] == player);
    }
   
}
