#include "game.h"
#include "gfx.h"

/* ---- tuning (per 60 Hz tick) ---- */
#define RUN_SPEED Q(0.12)
#define GRAVITY Q(0.0092)
#define JUMP_SPEED Q(0.205)
#define RELEASE_GRAVITY 4        /* gravity multiplier while rising with B released */
#define MAX_FALL Q(0.32)
#define TURN_SPEED 420            /* 65536 = full turn */
#define FLIP_TICKS 16
#define CHORD_TICKS 12           /* L and R this close together count as pressed at once */
#define COYOTE 6
#define JUMP_BUFFER 6
#define SHOT_SPEED Q(0.30)
#define SHOT_LIFE 70
#define CAST_RELEASE 10
#define CAST_LENGTH 30
#define HALF U(0.35)
#define TALL U(1.6)
#define MAX_SHOTS 4

typedef struct { s32 x, y, z, vx, vz; u16 yaw; u8 life, boom; } Shot;

static struct {
    s32 x, y, z, vy;              /* Q16 */
    u16 facing;
    u8 grounded, coyote, buffer, moving, land, cast;
    s8 support;
    s32 shadow_y;
    u32 anim;
} pl;
static Shot shots[MAX_SHOTS];
static Camera cam;
static s32 cam_base, turn_vel, flip_left;
static u16 turn_from;             /* camera angle when the current turn began */
static u8 paused, flip, turn_ticks, chord;
static u32 tick;
static Billboard enemies[MAX_BB];

/* Read by tools/playtest.py */
typedef struct { u32 magic, ticks, frames, paused, grounded; s32 x, y, z; u32 yaw, facing, shots; } Debug;
EWRAM_BSS Debug dbg;

static volatile u32 vblanks, keys_seen;   /* keys_seen: held at any VBlank since last read */
static volatile u8 flip_ready;
static u16 dispcnt = 4 | 1 << 6 | 1 << 10 | 1 << 12;   /* mode 4, 1D OBJ, BG2, OBJ */
static u16 oam_buf[8 * 4];
static u16 sky[160];                /* DMA0 cannot read the cartridge, so keep a copy in RAM */

IWRAM_CODE static void irq(void) {
    DMA0CNT = 0;
    DMA0SAD = (u32)(sky + 1); DMA0DAD = 0x05000000;
    BG_PAL[0] = sky[0];
    DMA0CNT = 1 | 2u << 21 | 1u << 25 | 2u << 28 | 1u << 31;   /* one colour per HBlank */
    if (flip_ready) {
        dispcnt ^= 1 << 4;
        DISPCNT = dispcnt;
        for (int i = 0; i < 32; i++) OAM[i] = oam_buf[i];
        flip_ready = 0;
    }
    vblanks++; keys_seen |= ~KEYINPUT & 0x3ff;
    IF = 1; BIOS_IF |= 1;
}

/* ---- collision ---- */
static inline s32 lean(const Box *b) { return b->taper >> 1; }

static int overlaps(const Box *b, s32 x, s32 z, s32 half) {
    s32 t = lean(b);
    return x + half > b->x0 + t && x - half < b->x1 - t && z + half > b->z0 + t && z - half < b->z1 - t;
}
static int blocked(s32 x, s32 y, s32 z) {
    if (x > ARENA || x < -ARENA || z > ARENA || z < -ARENA) return 1;
    for (int i = 0; i < num_boxes; i++)
        if (y < boxes[i].y1 && y + TALL > boxes[i].y0 && overlaps(&boxes[i], x, z, HALF)) return 1;
    return 0;
}
/* Highest surface at or below y. */
static s32 floor_below(s32 x, s32 y, s32 z, s32 half, s8 *box) {
    s32 best = 0; *box = -1;
    for (int i = 0; i < num_boxes; i++)
        if (boxes[i].y1 <= y && boxes[i].y1 > best && overlaps(&boxes[i], x, z, half)) { best = boxes[i].y1; *box = i; }
    return best;
}

static void walk(s32 dx, s32 dz) {
    s32 y = pl.y >> 8;
    if (!blocked((pl.x + dx) >> 8, y, pl.z >> 8)) pl.x += dx;
    if (!blocked(pl.x >> 8, y, (pl.z + dz) >> 8)) pl.z += dz;
}

static void fall(void) {
    s32 old = pl.y, x = pl.x >> 8, z = pl.z >> 8;
    s8 box;
    pl.vy -= GRAVITY;
    if (pl.vy < -MAX_FALL) pl.vy = -MAX_FALL;
    pl.y += pl.vy;
    if (pl.vy > 0) {
        for (int i = 0; i < num_boxes; i++) {      /* bump head on a slab */
            const Box *b = &boxes[i];
            if ((old >> 8) + TALL <= b->y0 && (pl.y >> 8) + TALL > b->y0 && overlaps(b, x, z, HALF)) {
                pl.y = (b->y0 - TALL) << 8; pl.vy = 0;
            }
        }
        pl.grounded = 0;
    } else {
        s32 f = floor_below(x, old >> 8, z, HALF, &box) << 8;
        if (pl.y <= f) {
            if (!pl.grounded && pl.vy < -Q(0.08)) pl.land = 10;
            pl.y = f; pl.vy = 0; pl.grounded = 1; pl.coyote = COYOTE;
        } else pl.grounded = 0;
    }
    pl.shadow_y = floor_below(x, (pl.y >> 8) + 2, z, 0, &pl.support);
}

/* ---- shots ---- */
static void fire(void) {
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &shots[i];
        if (s->life || s->boom) continue;
        s32 sx = isin(pl.facing), cz = icos(pl.facing);
        *s = (Shot){ pl.x + sx * 2, pl.y + Q(0.8), pl.z + cz * 2, (SHOT_SPEED >> 8) * sx >> 6, (SHOT_SPEED >> 8) * cz >> 6,
                     pl.facing, SHOT_LIFE, 0 };
        return;
    }
}
static void update_shots(void) {
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &shots[i];
        if (s->boom) { if (++s->boom >= 40) s->boom = 0; continue; }
        if (!s->life) continue;
        s->x += s->vx; s->z += s->vz;
        s32 x = s->x >> 8, y = s->y >> 8, z = s->z >> 8;
        int hit = --s->life == 0;
        for (int b = 0; b < num_boxes; b++)
            hit |= y > boxes[b].y0 && y < boxes[b].y1 && overlaps(&boxes[b], x, z, U(.15));
        if (hit) { s->x -= s->vx * 2; s->z -= s->vz * 2; s->life = 0; s->boom = 1; }
    }
}

/* ---- one 60 Hz step ---- */
static void update(u32 held, u32 hit) {
    tick++;
    /* camera: L and R rotate, both together flip it around */
    int l = !!(held & KEY_L), r = !!(held & KEY_R);
    if (!l && !r) chord = 0;
    if (!chord && (held | hit) & KEY_L && (held | hit) & KEY_R) {
        chord = 1;                                 /* ignore L and R until both are released */
        s32 drift = turn_ticks && turn_ticks <= CHORD_TICKS ? (s16)(cam.yaw - turn_from) : 0;
        if (!flip) { flip = FLIP_TICKS; flip_left = 0x8000 - drift; }
        turn_vel = 0;
    }
    if (flip) {
        s32 step = flip_left / flip--;
        cam.yaw += step; flip_left -= step;
    } else {
        s32 want = chord ? 0 : (r - l) * TURN_SPEED;
        if (!want) turn_ticks = 0;
        else if (!turn_ticks) { turn_ticks = 1; turn_from = cam.yaw; }
        else if (turn_ticks < 255) turn_ticks++;
        turn_vel += (want - turn_vel) >> 2;
        if (!want && turn_vel < 8 && turn_vel > -8) turn_vel = 0;
        cam.yaw += turn_vel;
    }

    /* movement is relative to the camera, or to where it will end up during a flip */
    s32 dx, dz;
    int mx = !!(held & KEY_RIGHT) - !!(held & KEY_LEFT), mz = !!(held & KEY_UP) - !!(held & KEY_DOWN);
    pl.moving = mx || mz;
    if (pl.moving) {
        static const u8 oct[3][3] = { { 5, 4, 3 }, { 6, 0, 2 }, { 7, 0, 1 } };   /* [mz+1][mx+1] */
        pl.facing = cam.yaw + (flip ? flip_left : 0) + (oct[mz + 1][mx + 1] << 13);
    }
    if (pl.moving) {
        dx = (RUN_SPEED >> 4) * isin(pl.facing) >> 10;
        dz = (RUN_SPEED >> 4) * icos(pl.facing) >> 10;
        walk(dx, dz);
    }
    if (hit & KEY_B) pl.buffer = JUMP_BUFFER;
    if (pl.buffer && pl.coyote) { pl.vy = JUMP_SPEED; pl.buffer = pl.coyote = pl.land = 0; pl.grounded = 0; }
    if (pl.buffer) pl.buffer--;
    if (pl.coyote) pl.coyote--;
    if (pl.vy > 0 && !(held & KEY_B)) pl.vy -= GRAVITY * (RELEASE_GRAVITY - 1);   /* let go early, jump lower */
    fall();
    if (pl.land) pl.land--;

    if (pl.cast) {
        if (++pl.cast == CAST_RELEASE) fire();
        if (pl.cast > CAST_LENGTH) pl.cast = 0;
    }
    if ((hit & KEY_A) && (!pl.cast || pl.cast > CAST_RELEASE + 4)) {
        if (pl.moving || !pl.grounded) { fire(); pl.cast = 0; }     /* on the move: instant */
        else pl.cast = 1;
    }
    update_shots();
    pl.anim++;

    s32 want = pl.y >> 8;
    if (!pl.grounded) {
        want = cam_base;
        if ((pl.y >> 8) < want) want = pl.y >> 8;
        if ((pl.y >> 8) > want + U(2.3)) want = (pl.y >> 8) - U(2.3);
    }
    s32 d = want - cam_base;
    cam_base += (d < 0 && !pl.grounded ? d / 2 : d / 8) + (d > 0) - (d < 0);   /* keep up with falls */
}

/* ---- presentation ---- */
static int player_frame(void) {
    static u8 last = 255; static u32 start;
    int state, f, dir = ((u16)(pl.facing - cam.yaw + 0x1000)) >> 13;
    if (!pl.grounded && !pl.coyote) state = 2;
    else if (pl.cast) state = 3;
    else if (pl.moving) state = 1;
    else if (pl.land) state = 4;
    else state = 0;
    if (state != last) { last = state; start = pl.anim; }
    u32 t = pl.anim - start;
    switch (state) {
    case 1: return SPR_MOVE + dir * 12 + (t * 19 / 60) % 12;
    case 2: f = pl.vy > Q(.14) ? 3 : pl.vy > Q(.06) ? 4 : pl.vy > 0 ? 5 : pl.vy > -Q(.06) ? 6 : pl.vy > -Q(.14) ? 7 : 8;
            return SPR_JUMP + dir * 12 + f;
    case 3: f = pl.cast * 18 / 54; return SPR_ATTACK + dir * 10 + (f > 9 ? 9 : f);
    case 4: return SPR_JUMP + dir * 12 + 11 - (pl.land - 1) / 4;
    default: return SPR_IDLE + dir * 16 + (t * 8 / 60) % 16;
    }
}

static void put_obj(int i, int x, int y, int w, int h, int shape, int size, int tile, int prio, int palbank) {
    u16 *o = oam_buf + i * 4;
    if (x >= 240 || y >= 160 || x <= -w || y <= -h) { o[0] = 2 << 8; return; }
    o[0] = (y & 255) | shape << 14;
    o[1] = (x & 511) | size << 14;
    o[2] = tile | prio << 10 | palbank << 12;
}

static void hud(void) {
    put_obj(0, 0, 0, 64, 32, 1, 3, OBJ_HUD, 0, 0);
    put_obj(1, paused ? 88 : 240, 64, 64, 32, 1, 3, OBJ_PAUSED, 0, 0);
    static const u8 pos[4][2] = { { 12, 4 }, { 85, 0 }, { 140, 6 }, { 214, 1 } };
    for (int i = 0; i < 4; i++) {                  /* clouds sit behind the landscape */
        s32 a = (s16)((pos[i][0] << 8) - cam.yaw);
        put_obj(2 + i, a > -9000 && a < 9000 ? 88 + a / 52 : 240, pos[i][1], 64, 32, 1, 3,
                i & 1 ? OBJ_CLOUD1 : OBJ_CLOUD0, 3, 1);
    }
}

static void set_paused(int p) {
    paused = p;
    BLDCNT = p ? (3 << 6 | 1 << 2 | 1 << 5) : 0;   /* darken landscape and sky */
    BLDY = p ? 7 : 0;
    for (int i = 0; i < OBJ_PAL_LEN; i++) OBJ_PAL[16 + i] = p ? (obj_pal[i] >> 1) & 0x3def : obj_pal[i];
}

static void draw(void) {
    static Billboard bb[MAX_BB + 1 + MAX_SHOTS];
    int n = 0;
    cam.x = (pl.x >> 8) - (CAM_DIST * isin(cam.yaw) >> 14);
    cam.z = (pl.z >> 8) - (CAM_DIST * icos(cam.yaw) >> 14);
    cam.y = cam_base + CAM_HEIGHT;
    for (; n < num_spawns; n++) bb[n] = enemies[n];
    Billboard *me = &bb[n++];
    *me = (Billboard){ pl.x >> 8, pl.y >> 8, pl.z >> 8, pl.shadow_y, player_frame(), U(.3), U(1.7), 256, pl.support, 38 };
    for (int i = 0; i < MAX_SHOTS; i++) {
        const Shot *s = &shots[i];
        if (!s->life && !s->boom) continue;
        int dir = ((u16)(s->yaw - cam.yaw + 0x1000)) >> 13, f;
        f = s->boom ? SPR_IMPACT + (s->boom * 18 / 60) % 12 : SPR_COMET + dir * 8 + (s->life * 18 / 60) % 8;
        bb[n++] = (Billboard){ s->x >> 8, s->y >> 8, s->z >> 8, 0, f, U(.2), U(.4), 256, -1, 0 };
    }
    while (flip_ready) ;                           /* previous frame not on screen yet */
    hud();
    render_scene((u16 *)(dispcnt & 1 << 4 ? 0x06000000 : 0x0600A000), &cam, bb, n, me);
    flip_ready = 1;
    dbg.frames++;
}

int main(void) {
    DISPCNT = 1 << 7;
    for (int i = 0; i < 256; i++) BG_PAL[i] = bg_pal[i];
    for (int i = 0; i < OBJ_PAL_LEN; i++) OBJ_PAL[i] = OBJ_PAL[16 + i] = obj_pal[i];
    for (int i = 0; i < 512; i++) OAM[i] = i & 3 ? 0 : 2 << 8;
    for (int i = 0; i < 32; i++) oam_buf[i] = i & 3 ? 0 : 2 << 8;
    vu16 *t = (vu16 *)0x06014000;
    for (const u16 *s = obj_tiles; s < obj_tiles_end; ) *t++ = *s++;
    for (int i = 0; i < 160; i++) sky[i] = sky_grad[i];
    BG2CNT = 2;

    for (int i = 0; i < num_spawns; i++) {
        s8 on; s32 y = floor_below(spawns[i].x, U(4), spawns[i].z, 0, &on);
        enemies[i] = (Billboard){ spawns[i].x, y, spawns[i].z, y, spawns[i].kind ? SPR_GNOME : SPR_MUSHROOM,
                                  U(.4), U(1.2), 336, on, 32 };
    }
    pl.grounded = 1; pl.support = -1;
    dbg.magic = 0x57495443;

    IRQ_VECTOR = irq;
    DISPSTAT = 1 << 3; IE = 1; IME = 1;
    draw();

    u32 seen = vblanks, prev = 0, pressed = 0;
    for (;;) {
        u32 now;
        while ((now = vblanks) - seen < 2) ;          /* steady 30 fps; logic still steps at 60 Hz */
        int steps = now - seen; seen = now;
        if (steps > 4) steps = 4;
        u32 held = ~KEYINPUT & 0x3ff; pressed = (held | keys_seen) & ~prev; keys_seen = 0; prev = held;
        if (pressed & KEY_START) { set_paused(!paused); draw(); }
        if (!paused) {
            for (int i = 0; i < steps; i++) { update(held, pressed); pressed = 0; }
            draw();
        }
        dbg.ticks = tick; dbg.paused = paused; dbg.grounded = pl.grounded;
        dbg.x = pl.x; dbg.y = pl.y; dbg.z = pl.z; dbg.yaw = cam.yaw; dbg.facing = pl.facing;
        dbg.shots = 0;
        for (int i = 0; i < MAX_SHOTS; i++) dbg.shots += shots[i].life != 0;
    }
}
