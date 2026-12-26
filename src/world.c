/* Collision, line of sight and small maths helpers shared by the player and enemies.
   Runs from fast RAM, like the renderer: enemies use these many times a tick. */
#include "game.h"

/* Cliffs collide at their full base so there are no gaps to slip into where two meet. */
static inline s32 lean(const Box *b) { return b->scenery ? 0 : b->taper >> 1; }

int overlaps(const Box *b, s32 x, s32 z, s32 half) {
    s32 t = lean(b);
    return x + half > b->x0 + t && x - half < b->x1 - t && z + half > b->z0 + t && z - half < b->z1 - t;
}
int blocked(s32 x, s32 y, s32 z) {
    if (x > ARENA || x < -ARENA || z > ARENA || z < -ARENA) return 1;
    for (int i = 0; i < num_boxes; i++)
        if (y < boxes[i].y1 && y + TALL > boxes[i].y0 && overlaps(&boxes[i], x, z, HALF)) return 1;
    return 0;
}
/* Highest surface at or below y. */
s32 floor_below(s32 x, s32 y, s32 z, s32 half, s8 *box) {
    s32 best = 0; *box = -1;
    for (int i = 0; i < num_boxes; i++)
        if (boxes[i].y1 <= y && boxes[i].y1 > best && overlaps(&boxes[i], x, z, half)) { best = boxes[i].y1; *box = i; }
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
