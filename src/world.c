/* Collision, line of sight and small maths helpers shared by the player and enemies.
   Runs from fast RAM, like the renderer: enemies use these many times a tick. */
#include "game.h"
#include "gfx.h"

#define NEAR_BOX U(56)            /* how far away platforms and cliffs are loaded, and so drawn */
#define NEAR_CLIFF U(80)

Box boxes[MAX_ACTIVE];
int num_boxes;                    /* places in use, counting empty ones between them */
static EWRAM_BSS u8 loaded[MAX_LEVEL];      /* place + 1, or 0 */
static EWRAM_BSS s16 owner[MAX_ACTIVE];     /* which box of the level each place holds */

static s32 river_lo, river_hi;
static s32 gap(s32 v, s32 lo, s32 hi) { return v < lo ? lo - v : v > hi ? v - hi : 0; }

static s32 away(const Box *b, s32 x, s32 z) {
    s32 dx = gap(x, b->x0, b->x1), dz = gap(z, b->z0, b->z1);
    return dx > dz ? dx : dz;
}

void world_load(s32 x, s32 z, int all) {
    static int next;
    static const Box empty = { 32767, -32768, -32768, -32768, 32767, -32768, 0, 0 };
    if (all) {
        for (int i = 0; i < MAX_ACTIVE; i++) boxes[i] = empty;
        for (int i = 0; i < num_level_boxes; i++) loaded[i] = 0;
        num_boxes = next = 0;
        river_lo = 32767; river_hi = -32768;
        for (int i = 0; i < num_river; i++) {
            const RiverSeg *r = &river[i];
            s32 l = (r->z0 < r->z1 ? r->z0 : r->z1) - r->w, h = (r->z0 > r->z1 ? r->z0 : r->z1) + r->w;
            if (l < river_lo) river_lo = l;
            if (h > river_hi) river_hi = h;
        }
    }
    for (int k = all || num_level_boxes < 8 ? num_level_boxes : 8; k > 0; k--) {
        int i = next;
        if (++next >= num_level_boxes) next = 0;
        const Box *b = &level_boxes[i];
        s32 d = away(b, x, z), range = b->scenery ? NEAR_CLIFF : NEAR_BOX;
        if (loaded[i] && d > range + U(4)) {
            boxes[loaded[i] - 1] = empty;
            loaded[i] = 0;
            while (num_boxes && boxes[num_boxes - 1].x1 < boxes[num_boxes - 1].x0) num_boxes--;
        } else if (!loaded[i] && d < range) {
            int p = 0;
            while (p < MAX_ACTIVE && boxes[p].x1 >= boxes[p].x0) p++;
            if (p == MAX_ACTIVE) {                 /* full: the nearest ones matter most */
                s32 worst = d + U(2);
                for (int j = 0; j < MAX_ACTIVE; j++) {
                    s32 e = away(&boxes[j], x, z);
                    if (e > worst) { worst = e; p = j; }
                }
                if (p == MAX_ACTIVE) continue;
                loaded[owner[p]] = 0;
            }
            owner[p] = i;
            boxes[p] = *b;
            loaded[i] = p + 1;
            if (p >= num_boxes) num_boxes = p + 1;
        }
    }
}

/* Cliffs collide at their full base so there are no gaps to slip into where two meet. */
static inline s32 lean(const Box *b) { return b->scenery ? 0 : b->taper >> 1; }

int overlaps(const Box *b, s32 x, s32 z, s32 half) {
    s32 t = lean(b);
    return x + half > b->x0 + t && x - half < b->x1 - t && z + half > b->z0 + t && z - half < b->z1 - t;
}
int blocked(s32 x, s32 y, s32 z) {
    if (x > arena || x < -arena || z > arena || z < -arena) return 1;
    for (int i = 0; i < num_boxes; i++)
        if (y < boxes[i].y1 && y + TALL > boxes[i].y0 && overlaps(&boxes[i], x, z, HALF)) return 1;
    return 0;
}
static s32 river_lo, river_hi;                  /* furthest it reaches south and north */
static const RiverSeg *stretch(s32 x) {
    for (int i = 0; i < num_river; i++) if (x >= river[i].x0 && x < river[i].x1) return &river[i];
    return 0;
}
static inline s32 middle(const RiverSeg *r, s32 x) {      /* the slope is worked out in 1/256 */
    return r->z0 + ((x - r->x0) * (((r->z1 - r->z0) * recip_dy[(r->x1 - r->x0) >> 6]) >> 18) >> 8);
}
s32 river_mid(s32 x) { const RiverSeg *r = stretch(x); return r ? middle(r, x) : 0; }
int in_river(s32 x, s32 z, s32 margin) {
    if (z < river_lo - margin || z > river_hi + margin) return 0;
    const RiverSeg *r = stretch(x);
    if (!r) return 0;
    s32 d = z - middle(r, x), dx = x - bridge_x;
    if (d >= r->w + margin || -d >= r->w + margin) return 0;
    return dx >= bridge_w - margin || -dx >= bridge_w - margin;
}
int on_bridge(s32 x, s32 z) {
    const RiverSeg *r = stretch(x);
    if (!r || x > bridge_x + bridge_w || x < bridge_x - bridge_w) return 0;
    s32 d = z - middle(r, x);
    return d < r->w + HALF && -d < r->w + HALF;
}
int wades(s32 ax, s32 az, s32 bx, s32 bz) {
    if (!num_river || (az > river_hi + U(.3) && bz > river_hi + U(.3)) || (az < river_lo - U(.3) && bz < river_lo - U(.3))) return 0;
    /* staying on one side, only the river's bends can get in the way */
    if ((az > river_mid(ax)) == (bz > river_mid(bx)) && !on_bridge(ax, az) && !on_bridge(bx, bz)) {
        for (int i = 1; i < num_river; i++) {
            s32 x = river[i].x0;
            if ((x > ax) != (x > bx) && in_river(x, az + (bz - az) * (x - ax) / (bx - ax), HALF)) return 1;
        }
        return in_river(bx, bz, U(.3));
    }
    for (int k = 0; k <= 12; k++) if (in_river(ax + ((bx - ax) * k * 85 >> 10), az + ((bz - az) * k * 85 >> 10), U(.3))) return 1;
    return 0;
}
/* Highest surface at or below y. */
s32 floor_below(s32 x, s32 y, s32 z, s32 half, s8 *box) {
    s32 best = in_river(x, z, -U(.15)) ? WATER : 0; *box = -1;
    for (int i = 0; i < num_boxes; i++)
        if (boxes[i].y1 <= y && boxes[i].y1 > best && overlaps(&boxes[i], x, z, half)) { best = boxes[i].y1; *box = i; }
    return best;
}

int stands_at(s32 x, s32 floor, s32 z) {
    if (x > arena || x < -arena || z > arena || z < -arena) return 0;
    if (floor == 0 && in_river(x, z, HALF)) return 0;
    int found = floor == 0;
    for (int i = 0; i < num_boxes; i++) {
        const Box *b = &boxes[i];
        if (x + HALF <= b->x0 || x - HALF >= b->x1 || z + HALF <= b->z0 || z - HALF >= b->z1) continue;
        if (floor < b->y1 && floor + TALL > b->y0 && overlaps(b, x, z, HALF)) return 0;
        if (b->y1 <= floor + 2 && b->y1 >= floor && overlaps(b, x, z, 0)) {
            if (b->y1 > floor) return 0;
            found = 1;
        }
    }
    return found;
}
s32 spawn_floor(s32 x, s32 z) {
    s32 best = 0;
    for (int i = 0; i < num_level_boxes; i++)
        if (level_boxes[i].y1 > best && overlaps(&level_boxes[i], x, z, 0)) best = level_boxes[i].y1;
    return best;
}

static inline s32 mag(s32 v) { return v < 0 ? -v : v; }

/* Does a line on the map cross the box's footprint, grown by pad? Separating axes, no division. */
static int crosses(const Box *b, s32 ax, s32 az, s32 bx, s32 bz, s32 pad) {
    s32 t = lean(b) - pad;
    s32 x0 = b->x0 + t, x1 = b->x1 - t, z0 = b->z0 + t, z1 = b->z1 - t;
    if ((ax <= x0 && bx <= x0) || (ax >= x1 && bx >= x1) || (az <= z0 && bz <= z0) || (az >= z1 && bz >= z1)) return 0;
    s32 dx = (bx - ax) >> 2, dz = (bz - az) >> 2;
    s32 cx = ((x0 + x1) >> 1) - ax, cz = ((z0 + z1) >> 1) - az;
    return mag((cx * dz - cz * dx) >> 1) <= (((x1 - x0) >> 2) * mag(dz)) + (((z1 - z0) >> 2) * mag(dx));
}
/* The box nearest to a that stops someone walking straight from a to b at height y, or 0. */
const Box *walk_blocker(s32 ax, s32 az, s32 bx, s32 bz, s32 y) {
    const Box *found = 0;
    s32 best = 0;
    for (int i = 0; i < num_boxes; i++) {
        const Box *b = &boxes[i];
        if (y >= b->y1 || y + TALL <= b->y0 || !crosses(b, ax, az, bx, bz, HALF)) continue;
        s32 d = mag(((b->x0 + b->x1) >> 1) - ax) + mag(((b->z0 + b->z1) >> 1) - az);
        if (!found || d < best) { found = b; best = d; }
    }
    return found;
}
/* Is the line from a to b free of terrain, with pad to spare on either side? */
int sees(s32 ax, s32 ay, s32 az, s32 bx, s32 by, s32 bz, s32 pad) {
    for (int i = 0; i < num_boxes; i++) {
        const Box *b = &boxes[i];
        if ((ay >= b->y1 && by >= b->y1) || (ay <= b->y0 && by <= b->y0)) continue;
        if (!crosses(b, ax, az, bx, bz, pad)) continue;
        for (int k = 0; k <= 32; k++) {            /* the footprint is crossed: check the height there */
            s32 y = ay + ((by - ay) * k >> 5);
            if (y > b->y0 && y < b->y1 && overlaps(b, ax + ((bx - ax) * k >> 5), az + ((bz - az) * k >> 5), pad)) return 0;
        }
    }
    return 1;
}

u32 isqrt(u32 v) {
    u32 r = 0;
    for (u32 b = 1u << 30; b; b >>= 2) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1;
    }
    return r;
}
u16 bearing(s32 dx, s32 dz) {                      /* angle whose (sin, cos) points along (dx, dz) */
    u16 a = 0;
    for (int step = 0x4000; step >= 8; step >>= 1)
        a += dx * (icos(a) >> 4) - dz * (isin(a) >> 4) > 0 ? step : -step;
    return a;
}
