#include "foe.h"
#include "gfx.h"
#include "menu.h"

/* ---- tuning (per 60 Hz tick) ---- */
#define RUN_SPEED Q(0.12)
#define GRAVITY Q(0.0092)
#define JUMP_SPEED Q(0.178)       /* peak about 1.65 units: clears the short platforms (up to 1.5) only */
#define RELEASE_GRAVITY 4        /* gravity multiplier while rising with B released */
#define MAX_FALL Q(0.32)
#define TURN_SPEED 420            /* 65536 = full turn */
#define FLIP_TICKS 16
#define CHORD_TICKS 12           /* L and R this close together count as pressed at once */
#define COYOTE 6
#define JUMP_BUFFER 6
#define LOCK_RANGE U(24)
#define LOCK_BREAK U(29)          /* lock drops beyond this */
#define LOCK_TIE 16               /* pixels: enemies this similarly centred are ranked by distance */
#define LOCK_SIDE U(1.4)          /* over-the-shoulder camera shift */
#define LOCK_MIN U(1.1)           /* she stops running at the target here */
#define RELEASE_HOLD 24           /* hold Select this long to let go */
#define AIM_HEIGHT U(0.6)
#define CAST_RELEASE 10
#define CAST_LENGTH 30
#define DASH_TICKS 16
#define DASH_SPEED Q(0.32)
#define DASH_EASE 6               /* slows to a run over the last ticks */
#define DASH_SAFE 6               /* nothing can hit her this long from the start: 3 frames on screen */
#define DASH_TAP 16               /* most ticks between the two presses */
#define DASH_BUFFER 10            /* a double tap this early still counts */
#define MAX_MANA 600              /* refills one point a tick: 10 seconds */
#define DASH_MANA 300
#define MAX_HEALTH 50
#define HURT_TICKS 20
#define DROWN_TICKS 40            /* from the splash until she is back on the bank */
#define DROWN_DAMAGE 13           /* about a quarter: four falls are too many */
#define SAFE_TICKS 60             /* blinking and untouchable after that */
#define DEATH_TICKS 90            /* fade out, then restart the area */
#define MAX_SHOTS 5
#define BAR_TICKS 180             /* health bar stays up this long after a hit */

typedef struct {
    u8 damage, clip, interval, reload;   /* interval: ticks between shots; reload: ticks */
    u8 life;                             /* projectile range = speed * life */
    s32 speed;
    s16 reach;                           /* melee: hits everything this close (Q8) in a cone... */
    u16 cone;                            /* ...this far to either side; reach 0 = shoots instead */
} Weapon;
static const Weapon weapons[NUM_WEAPONS] = {        /* names and order: menu.h, menu.c */
    { 4, 20, 40, 75, 35, Q(0.30), 0, 0 },       /* Magic Missile: 1.5 shots a second, 10.5 units range */
    { 8, 3, 30, 75, 0, 0, U(2.6), 0x2AAB },     /* Star Hammer: 2 swings a second, 60 degrees either side */
};
#define IDLE_RELOAD 180           /* this long without attacking tops up the weapon */
#define SWING_HIT 8               /* ticks from the press to the blow */
#define SWING_LENGTH 20

typedef struct { s32 x, y, z, vx, vy, vz; u16 yaw; u8 life, boom, damage; } Shot;   /* a boom without damage is a hammer blow */
#define POP_TICKS 16

static struct {
    s32 x, y, z, vy;              /* Q16 */
    u16 facing;
    u8 grounded, coyote, buffer, moving, land, cast, swing, aim, hurt, dead;
    u8 dash, dash_buffer, dash_keys;   /* dash: ticks into it, 0 = not dashing */
    u16 dash_yaw;
    u8 drown, safe, swing_left;       /* drown: ticks since she fell in; safe: ticks left */
    s32 bank_x, bank_y, bank_z;       /* where she last stood well clear of the water */
    s16 health, mana;
    s8 support;
    s32 shadow_y;
    u32 anim;
} pl;
static Shot shots[MAX_SHOTS];
static const Weapon *weapon = weapons;
static u8 ammo, reload, cooldown, trigger;    /* trigger: buffered press of A */
static u8 idle;                   /* ticks since the last attack */
static u8 bar_ticks[MAX_BB];      /* how much longer each enemy's health bar shows */
static Camera cam;
static s32 cam_base, turn_vel, flip_left;
static u16 turn_from;             /* camera angle when the current turn began */
static u8 paused, flip, turn_ticks, chord;
static u32 tick;

static s8 lock = -1;              /* index into enemies, -1 = none */
static u8 lock_ticks, sel_ticks;
static u16 lock_seen, lock_pool;  /* bit masks: visited this round / were on screen while locking */
static s32 lock_dist, cam_side;   /* Q8 */
static s16 lock_dir;              /* which shoulder: +1 puts her on the left */
static u16 lock_yaw;              /* direction from the player to the target */

/* Read by tools/playtest.py */
typedef struct { u32 magic, ticks, frames, paused, grounded; s32 x, y, z; u32 yaw, facing, shots; s32 lock, ret_x, ret_y, ammo, reload, health, hp, foe_state, foe_x, foe_z, knives, mana, dash, weapon, pick, swing, h1, h2, h3, fps, load, boxes, drown, left, page, show_fps; } Debug;
__attribute__((section(".ewram.first"))) Debug dbg;        /* always at 0x02000000 */

/* Frame-rate counter, switched on in the settings. Works on the console too:
   frames really shown in the last second, and the busiest frame as a share of 1/30 s. */
#define TIMER_FRAME 8778          /* two screen refreshes in timer steps of 64 cycles */
static u8 fps, fps_frames;
static u16 load, load_max, waited;
static u32 fps_from;

static volatile u32 vblanks, keys_seen;   /* keys_seen: held at any VBlank since last read */
static volatile u8 flip_ready, oam_ready;  /* new picture; new sprites */
static u16 dispcnt = 4 | 1 << 6 | 1 << 10 | 1 << 12;   /* mode 4, 1D OBJ, BG2, OBJ */
static EWRAM_BSS __attribute__((aligned(4))) u16 oam_buf[NUM_OBJ * 4];
static u16 sky[160];                /* DMA0 cannot read the cartridge, so keep a copy in RAM */

IWRAM_CODE static void irq(void) {
    DMA0CNT = 0;
    DMA0SAD = (u32)(sky + 1); DMA0DAD = 0x05000000;
    BG_PAL[0] = sky[0];
    DMA0CNT = 1 | 2u << 21 | 1u << 25 | 2u << 28 | 1u << 31;   /* one colour per HBlank */
    if (flip_ready) {
        dispcnt ^= 1 << 4;
        DISPCNT = dispcnt;
        flip_ready = 0;
    }
    if (oam_ready) {
        DMA3SAD = (u32)oam_buf; DMA3DAD = (u32)OAM;
        DMA3CNT = NUM_OBJ * 2 | 1u << 26 | 1u << 31;
        oam_ready = 0;
    }
    vblanks++; keys_seen |= ~KEYINPUT & 0x3ff;
    IF = 1; BIOS_IF |= 1;
}

/* ---- player movement ---- */
static void walk(s32 dx, s32 dz) {
    s32 y = pl.y >> 8;
    int low = y < -U(.12);                         /* too deep in the channel to get over the bank */
#define WALL(x, z) (blocked((x) >> 8, y, (z) >> 8) || (low && !in_river((x) >> 8, (z) >> 8, -U(.15))))
    if (!WALL(pl.x + dx, pl.z)) pl.x += dx;
    if (!WALL(pl.x, pl.z + dz)) pl.z += dz;
}

/* In the river: she goes under, and comes back where she was before, unless that was too much for her. */
static void sink(void) {
    if (pl.drown < 255) pl.drown++;
    if (pl.y > -Q(2.2)) pl.y -= Q(0.05);
    if (pl.dead || pl.drown <= DROWN_TICKS) return;
    pl.x = pl.bank_x; pl.y = pl.bank_y; pl.z = pl.bank_z;
    pl.drown = pl.vy = 0; pl.grounded = 1;
    pl.hurt = HURT_TICKS; pl.safe = SAFE_TICKS;
    cam_base = pl.y >> 8;
}
static void fall_in(void) {
    pl.drown = 1; pl.vy = 0;
    pl.dash = pl.dash_buffer = pl.cast = pl.swing = pl.aim = pl.land = pl.buffer = pl.coyote = trigger = 0;
    if (!no_harm) pl.health -= DROWN_DAMAGE;
    if (pl.health <= 0) { pl.health = 0; pl.dead = DEATH_TICKS; }
}

static void fall(void) {
    s32 old = pl.y, x = pl.x >> 8, z = pl.z >> 8;
    s8 box;
    if (pl.dash) pl.vy = 0;                        /* a dash stays level, also over a drop */
    else pl.vy -= GRAVITY;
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
    if (!pl.grounded) return;
    if (pl.y <= WATER * 256) fall_in();
    else if ((pl.y >> 8) > 0 || !in_river(x, z, U(.4))) { pl.bank_x = pl.x; pl.bank_y = pl.y; pl.bank_z = pl.z; }
}

/* ---- shots ---- */
static void fire(void) {
    u16 yaw = lock >= 0 ? lock_yaw : pl.facing;
    s32 vy = 0;
    if (lock >= 0) {                               /* aim up or down at the target too */
        s32 d = lock_dist < U(1) ? U(1) : lock_dist;
        vy = (enemies[lock].y + AIM_HEIGHT - (pl.y >> 8) - U(.8)) * (weapon->speed >> 4) / d << 4;
        pl.facing = yaw; pl.aim = weapon->interval + 4;   /* outlasts the gap, so held fire keeps her aimed */
    }
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &shots[i];
        if (s->life || s->boom) continue;
        s32 sx = isin(yaw), cz = icos(yaw);
        *s = (Shot){ pl.x + sx * 2, pl.y + Q(0.8), pl.z + cz * 2, (weapon->speed >> 8) * sx >> 6, vy, (weapon->speed >> 8) * cz >> 6,
                     yaw, weapon->life, 0, weapon->damage };
        cooldown = weapon->interval; idle = 0;
        reload = 0;                                /* firing breaks off a top-up */
        if (!--ammo) reload = weapon->reload;
        return;
    }
}
static void hurt(int i, int damage);
static void update_shots(void) {
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &shots[i];
        if (s->boom) { if (++s->boom >= (s->damage ? 40 : POP_TICKS)) s->boom = 0; continue; }
        if (!s->life) continue;
        s->x += s->vx; s->y += s->vy; s->z += s->vz;
        s32 x = s->x >> 8, y = s->y >> 8, z = s->z >> 8;
        int hit = --s->life == 0 || y < U(.1);
        for (int b = 0; b < num_boxes; b++)
            hit |= y > boxes[b].y0 && y < boxes[b].y1 && overlaps(&boxes[b], x, z, U(.15));
        int foe = foe_at(x, y, z);
        if (foe >= 0) { hurt(foe, s->damage); s->life = 0; s->boom = 1; continue; }
        if (hit) { s->x -= s->vx * 2; s->y -= s->vy * 2; s->z -= s->vz * 2; s->life = 0; s->boom = 1; }
    }
}

/* ---- lock-on ---- */
static s32 player_dist(const Billboard *t) {
    s32 dx = t->x - (pl.x >> 8), dz = t->z - (pl.z >> 8);
    return isqrt(dx * dx + dz * dz);
}
static int in_sight(const Billboard *t) {
    s32 ty = t->y + U(.9);                         /* boxes right by the camera are drawn see-through */
    return sees(cam.x + ((t->x - cam.x) >> 2), cam.y + ((ty - cam.y) >> 2), cam.z + ((t->z - cam.z) >> 2), t->x, ty, t->z, 0);
}
/* Most centred visible enemy that is not in `skip`; near-ties go to the one closest to the player.
   Enemies that were on screen earlier in this lock stay eligible after the camera turns away. */
static int find_target(u32 skip) {
    s16 off[MAX_BB];
    int best = 0x7fff, pick = -1;
    s32 near = 0;
    for (int i = 0; i < num_spawns; i++) {
        const Billboard *t = &enemies[i];
        int sx, sy;
        off[i] = -1;
        if (skip >> i & 1 || foes[i].health <= 0 || player_dist(t) > LOCK_RANGE) continue;
        s32 z = project(&cam, t->x, t->y + AIM_HEIGHT, t->z, &sx, &sy);
        int shown = z >= U(3.8) && sx >= 4 && sx <= 236 && sy >= 4 && sy <= 156 && in_sight(t);
        if (shown) {
            off[i] = isqrt((sx - 120) * (sx - 120) + (sy - 80) * (sy - 80));
            lock_pool |= 1 << i;
        } else if (lock_pool >> i & 1) {
            s32 turn = (s16)(bearing(t->x - cam.x, t->z - cam.z) - cam.yaw);
            off[i] = 200 + ((turn < 0 ? -turn : turn) >> 6);
        } else continue;
        if (off[i] < best) best = off[i];
    }
    for (int i = 0; i < num_spawns; i++) {
        if (off[i] < 0 || off[i] > best + LOCK_TIE) continue;
        s32 d = player_dist(&enemies[i]);
        if (pick < 0 || d < near) { pick = i; near = d; }
    }
    return pick;
}
static void set_lock(int i) {
    lock = i; lock_ticks = 0;
    if (i < 0) { lock_seen = 0; return; }
    lock_seen |= 1 << i;
    flip = 0; turn_vel = 0;
    s32 dx = enemies[i].x - (pl.x >> 8), dz = enemies[i].z - (pl.z >> 8);
    lock_dir = (s16)(bearing(dx, dz) - cam.yaw) >= 0 ? 1 : -1;     /* shoulder that turns the camera least */
}
static void next_lock(void) {
    int i = find_target(lock_seen);
    if (i < 0) {                                   /* seen them all: start the round again */
        i = find_target(1 << lock);
        if (i < 0) return;
        lock_seen = 1 << lock;
    }
    set_lock(i);
}
static void hurt(int i, int damage) {
    foe_hurt(i, damage);
    bar_ticks[i] = BAR_TICKS;
    if (foes[i].health > 0) return;
    bar_ticks[i] = 30;
    if (lock == i) set_lock(find_target(1 << i));  /* on to the next one, if any */
}
int player_struck(s32 x, s32 y, s32 z, int damage) {
    s32 dx = x - (pl.x >> 8), dy = y - (pl.y >> 8), dz = z - (pl.z >> 8);
    if (pl.dead || pl.drown || pl.safe || (pl.dash && pl.dash <= DASH_SAFE) || dy < 0 || dy > TALL || dx > U(1) || dx < -U(1) || dz > U(1) || dz < -U(1) ||
        dx * dx + dz * dz > U(.45) * U(.45)) return 0;
    pl.hurt = HURT_TICKS;
    if (!no_harm) pl.health -= damage;
    if (pl.health <= 0) { pl.health = 0; pl.dead = DEATH_TICKS; }
    return 1;
}
/* Star Hammer: hit everything in the cone at once, but not through walls. */
static void strike(void) {
    s32 x = pl.x >> 8, y = pl.y >> 8, z = pl.z >> 8;
    if (lock >= 0) pl.facing = lock_yaw;
    for (int i = 0; i < num_spawns; i++) {
        const Billboard *t = &enemies[i];
        s32 dx = t->x - x, dz = t->z - z, dy = t->y - y;
        if (foes[i].health <= 0 || dy > U(1.5) || dy < -U(1.5) || dx > weapon->reach || dx < -weapon->reach ||
            dz > weapon->reach || dz < -weapon->reach) continue;
        s32 d = isqrt(dx * dx + dz * dz);
        s16 off = bearing(dx, dz) - pl.facing;
        if (d > weapon->reach || (d > U(.7) && (off > weapon->cone || off < -weapon->cone))) continue;
        if (!sees(x, y + U(.8), z, t->x, t->y + U(.7), t->z, 0)) continue;
        Shot *burst = 0;                           /* a free slot, or the oldest burst */
        for (int k = 0; k < MAX_SHOTS; k++) {
            Shot *s = &shots[k];
            if (s->life) continue;
            if (!burst || !s->boom || (burst->boom && s->boom > burst->boom)) burst = s;
        }
        if (burst) *burst = (Shot){ .x = t->x << 8, .y = (t->y + U(.8)) << 8, .z = t->z << 8, .boom = 1 };
        hurt(i, weapon->damage);
    }
}
static void switch_weapon(int i) {
    if (weapon == &weapons[i]) return;
    weapon = &weapons[i];
    ammo = 0; reload = weapon->reload;             /* swapping always costs a full reload */
    cooldown = trigger = idle = pl.cast = pl.swing = 0;
}
static void update_weapon(u32 held, u32 hit) {
    if (cooldown) cooldown--;
    if (idle < IDLE_RELOAD) idle++;
    if (reload && !--reload) ammo = weapon->clip;
    if (!reload && !pl.swing && (!ammo || (ammo < weapon->clip && idle == IDLE_RELOAD))) reload = weapon->reload;
    if (hit & KEY_A) trigger = 10;
    int ready = (trigger || held & KEY_A) && ammo && !pl.dash;
    if (trigger) trigger--;
    if (weapon->reach) {
        if (pl.swing) {
            if (++pl.swing == SWING_HIT) strike();
            if (pl.swing > SWING_LENGTH) pl.swing = 0;
        }
        if (!ready || cooldown) return;
        pl.swing = 1; pl.swing_left ^= 1; cooldown = weapon->interval; idle = trigger = reload = 0;
        ammo--;
        if (lock >= 0) { pl.facing = lock_yaw; pl.aim = weapon->interval + 4; }
        return;
    }
    /* standing shots have a wind-up that is hidden inside the cooldown */
    ready = ready && !(pl.cast && pl.cast < CAST_RELEASE);
    int still = !pl.moving && pl.grounded;
    if (pl.cast) {
        if (++pl.cast == CAST_RELEASE && ammo) fire();
        if (pl.cast > CAST_LENGTH || (pl.cast > CAST_RELEASE && !still)) pl.cast = 0;
    }
    if (ready && still && cooldown < CAST_RELEASE) { pl.cast = 1; trigger = 0; }
    else if (ready && !still && !cooldown) { fire(); pl.cast = 0; trigger = 0; }
}
static void update_lock(u32 held, u32 hit) {
    if (lock < 0) {
        if (hit & KEY_SELECT) { lock_seen = lock_pool = 0; set_lock(find_target(0)); }
    } else {
        if (hit & KEY_SELECT) sel_ticks = 1;
        if (sel_ticks) {
            if (!(held & KEY_SELECT)) { sel_ticks = 0; next_lock(); }
            else if (++sel_ticks > RELEASE_HOLD) { sel_ticks = 0; set_lock(-1); }
        }
        if ((held | hit) & (KEY_L | KEY_R)) set_lock(-1);          /* taking over the camera lets go */
    }
    if (lock >= 0) {
        const Billboard *t = &enemies[lock];
        lock_dist = player_dist(t);
        if (lock_dist > LOCK_BREAK) set_lock(-1);
        else if (lock_dist > U(.5)) lock_yaw = bearing(t->x - (pl.x >> 8), t->z - (pl.z >> 8));
        if (lock_ticks < 255) lock_ticks++;
    }
    if (lock < 0) sel_ticks = 0;
}
/* Shift sideways and turn so the target sits mid-screen with the player beside it. */
static void lock_camera(void) {
    s32 want = 0;
    if (lock >= 0) {
        want = lock_dist / 2 < LOCK_SIDE ? lock_dist / 2 : LOCK_SIDE;
        u16 off = bearing(want, isqrt(lock_dist * lock_dist - want * want));
        s32 d = (s16)(lock_yaw - lock_dir * off - cam.yaw);
        s32 step = d / 6;
        if (step > 1500) step = 1500;
        if (step < -1500) step = -1500;
        cam.yaw += step ? step : d;
        want *= lock_dir;
    }
    s32 d = want - cam_side;
    cam_side += d / 8 + (d > 0) - (d < 0);
}

/* ---- dash ---- */
/* World direction of some d-pad keys, relative to the camera or the target. Returns 0 if they cancel out. */
static int pad_yaw(u32 keys, u16 *yaw) {
    static const u8 oct[3][3] = { { 5, 4, 3 }, { 6, 0, 2 }, { 7, 0, 1 } };   /* [mz+1][mx+1] */
    int mx = !!(keys & KEY_RIGHT) - !!(keys & KEY_LEFT), mz = !!(keys & KEY_UP) - !!(keys & KEY_DOWN);
    if (lock >= 0 && mz > 0 && lock_dist < LOCK_MIN) mz = 0;
    if (!mx && !mz) return 0;
    *yaw = (lock >= 0 ? lock_yaw : cam.yaw + (flip ? flip_left : 0)) + (oct[mz + 1][mx + 1] << 13);
    return 1;
}
/* Keys of a double tap finished on this tick, or 0. Any other direction held at the time counts too,
   and so does one that was tapped together with the first press, as thumbs rarely hit diagonals evenly. */
static u32 double_tap(u32 held, u32 hit) {
    static const u16 keys[4] = { KEY_RIGHT, KEY_LEFT, KEY_UP, KEY_DOWN };   /* opposites side by side */
    static u32 at[4];                              /* when each was last pressed */
    u32 found = 0, before[4];
    static u8 ground;
    if (ground != pl.grounded) {                   /* both taps on the ground, or both in the air: a tap */
        for (int i = 0; i < 4; i++) at[i] = 0;     /* to line up before a jump must not turn it into a dash */
        ground = pl.grounded;
    }
    for (int i = 0; i < 4; i++) before[i] = at[i];
    for (int i = 0; i < 4; i++) {
        if (!(hit & keys[i])) continue;
        at[i] = tick; at[i ^ 1] = 0;               /* wiggling back and forth is not a double tap */
        if (!before[i] || tick - before[i] > DASH_TAP) continue;
        found |= keys[i];
        for (int k = 0; k < 4; k++)
            if ((held | hit) & keys[k] || (before[k] && before[k] - before[i] + 3 <= 6)) found |= keys[k];
    }
    if (found) for (int i = 0; i < 4; i++) at[i] = 0;
    return found;
}
static void update_dash(u32 held, u32 hit) {
    u32 keys = double_tap(held, hit);
    if (keys) { pl.dash_keys = keys; pl.dash_buffer = DASH_BUFFER; }
    if (pl.mana < MAX_MANA) pl.mana++;
    if (pl.dash && ++pl.dash > DASH_TICKS) pl.dash = 0;
    if (((hit & KEY_B) || pl.buffer) && pl.coyote) pl.dash_buffer = 0;            /* a jump at the same moment wins */
    if (!pl.dash_buffer) return;
    pl.dash_buffer--;
    if (pl.dash || pl.mana < DASH_MANA || !pad_yaw(pl.dash_keys, &pl.dash_yaw)) return;
    pl.dash = 1; pl.mana -= DASH_MANA;
    pl.dash_buffer = pl.cast = pl.swing = pl.aim = pl.land = 0;
}

static void start_area(void) {
    for (u32 i = 0; i < sizeof pl; i++) ((u8 *)&pl)[i] = 0;
    for (int i = 0; i < MAX_SHOTS; i++) shots[i].life = shots[i].boom = 0;
    pl.x = pl.bank_x = start_x << 8; pl.z = pl.bank_z = start_z << 8;
    pl.grounded = 1; pl.support = -1; pl.health = MAX_HEALTH; pl.mana = MAX_MANA;
    ammo = weapon->clip; reload = cooldown = trigger = idle = 0;
    cam.yaw = 0; cam_base = cam_side = turn_vel = 0; flip = chord = turn_ticks = 0;
    lock = -1; lock_seen = lock_pool = sel_ticks = 0;
    for (int i = 0; i < MAX_BB; i++) bar_ticks[i] = 0;
    world_load(start_x, start_z, 1);
    foes_init();
}

/* ---- one 60 Hz step ---- */
static void update(u32 held, u32 hit) {
    tick++;
    if (pl.dead) {
        held = hit = 0;
        if (!--pl.dead) { start_area(); return; }
    }
    static u32 stale;                              /* directions held since before she fell in */
    if (pl.drown) { stale = held & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT); held &= KEY_L | KEY_R; hit = 0; }
    stale &= held | (pl.drown ? ~0u : 0); held &= ~stale;
    if (pl.safe) pl.safe--;
    update_lock(held, hit);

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

    lock_camera();

    /* movement is relative to the camera, or to where it will end up during a flip;
       locked on, up runs at the target and left/right circle it */
    s32 dx, dz;
    u16 run = pl.facing;
    pl.moving = pad_yaw(held, &run);
    pl.facing = run;
    if (pl.aim) pl.aim--;
    if (lock >= 0 && (pl.aim || pl.cast || !pl.moving)) pl.facing = lock_yaw;
    update_dash(held, hit);
    if (pl.dash) {
        s32 speed = DASH_SPEED;
        int late = pl.dash - (DASH_TICKS - DASH_EASE);
        if (late > 0) speed -= (DASH_SPEED - RUN_SPEED) / DASH_EASE * late;
        pl.facing = pl.dash_yaw;
        s16 off = pl.dash_yaw - lock_yaw;          /* like running, stop short of a target */
        if (lock < 0 || lock_dist >= LOCK_MIN || off > 0x2800 || off < -0x2800) {
            dx = (speed >> 4) * isin(pl.dash_yaw) >> 11;
            dz = (speed >> 4) * icos(pl.dash_yaw) >> 11;
            walk(dx, dz); walk(dx, dz);            /* two half steps, to end up close to walls */
        }
    } else if (pl.moving) {
        dx = (RUN_SPEED >> 4) * isin(run) >> 10;
        dz = (RUN_SPEED >> 4) * icos(run) >> 10;
        walk(dx, dz);
    }
    if (hit & KEY_B) pl.buffer = JUMP_BUFFER;
    if (pl.buffer && pl.coyote) { pl.vy = JUMP_SPEED; pl.buffer = pl.coyote = pl.land = pl.dash = 0; pl.grounded = 0; }
    if (pl.buffer) pl.buffer--;
    if (pl.coyote) pl.coyote--;
    if (pl.vy > 0 && !(held & KEY_B)) pl.vy -= GRAVITY * (RELEASE_GRAVITY - 1);   /* let go early, jump lower */
    if (pl.drown) sink(); else fall();
    if (pl.land) pl.land--;

    update_weapon(held, hit);
    for (int i = 0; i < num_spawns; i++) if (bar_ticks[i]) bar_ticks[i]--;
    if (pl.hurt) pl.hurt--;
    foes_update(pl.x >> 8, pl.y >> 8, pl.z >> 8);
    update_shots();
    world_load(pl.x >> 8, pl.z >> 8, 0);
    pl.anim++;

    s32 want = pl.drown ? cam_base : pl.y >> 8;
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
    if (pl.dash && !pl.dead) return SPR_DASH + dir * 9 + 2 + (pl.dash - 1) * 6 / DASH_TICKS;
    if (pl.swing && !pl.dead) return SPR_ATTACK + dir * 10 + 1 + pl.swing * 8 / (SWING_LENGTH + 1);
    if (pl.hurt || pl.dead || pl.drown) {
        f = pl.dead || pl.drown ? 3 : (HURT_TICKS - pl.hurt) * 7 / HURT_TICKS;
        return SPR_HURT + dir * 7 + (f > 6 ? 6 : f);
    }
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

void put_obj(int i, int x, int y, int w, int h, int shape, int size, int tile, int prio, int palbank) {
    u16 *o = oam_buf + i * 4;
    if (x >= 240 || y >= 160 || x <= -w || y <= -h) { o[0] = 2 << 8; return; }
    o[0] = (y & 255) | shape << 14;
    o[1] = (x & 511) | size << 14;
    o[2] = tile | prio << 10 | palbank << 12;
}

void turn_obj(int i, int bits) { if (oam_buf[i * 4] != 2 << 8) { if (bits >> 9 & 7) { oam_buf[i * 4] |= 3 << 8; } oam_buf[i * 4 + 1] |= bits; } }

/* Lock-on marker: spins, and snaps in from twice the size when a target is picked. */
static void reticle(void) {
    int sx, sy;
    s32 z = 0;
    if (lock >= 0) z = project(&cam, enemies[lock].x, enemies[lock].y + AIM_HEIGHT, enemies[lock].z, &sx, &sy);
    dbg.lock = lock; dbg.ret_x = z ? sx : -1; dbg.ret_y = z ? sy : -1;
    if (!z) { put_obj(6, 240, 0, 1, 1, 0, 0, 0, 0, 0); return; }
    s32 size = CAM_DIST * 540 / z;                 /* 256 = 32 pixels */
    if (size > 420) size = 420;
    if (size < 190) size = 190;
    if (lock_ticks < 12) size += size * (12 - lock_ticks) / 12;
    if (size > 500) size = 500;
    s32 inv = 65536 / size;
    u32 a = tick * 300 + (lock_ticks < 12 ? (12 - lock_ticks) * 1500 : 0);
    s32 c = icos(a) * inv >> 14, s = isin(a) * inv >> 14;
    oam_buf[3] = c; oam_buf[7] = s; oam_buf[11] = -s; oam_buf[15] = c;
    put_obj(6, sx - 32, sy - 32, 64, 64, 0, 2, OBJ_RETICLE, 0, 0);
    if (oam_buf[24] != 2 << 8) oam_buf[24] |= 3 << 8;              /* affine, double-size area */
}

/* Draw a 32x8 gauge straight into sprite memory. */
static void gauge(int tile, int fill, int color) {     /* fill: 0..30 */
    vu32 *t = (vu32 *)(0x06010000 + tile * 32);
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 32; x += 8) {
            u32 row = 0;
            for (int i = 7; i >= 0; i--) {
                int px = x + i, c = 0;
                if (y < 5) c = y == 0 || y == 4 || px == 0 || px == 31 ? 1 : px <= fill ? color : 15;
                row = row << 4 | c;
            }
            t[(x >> 3) * 8 + y] = row;
        }
}

/* Fill one of the player's bars, inside the frame drawn by the converter. top: its lighter first row. */
static void player_bar(int y0, int fill, int top, int color) {
    for (int y = y0; y < y0 + 5; y++)
        for (int x = 3; x < 41; x++) {
            int c = x - 3 >= fill ? 15 : y == y0 ? top : color;
            vu16 *p = (vu16 *)(0x06010000 + (OBJ_HUD + (y >> 3) * 8 + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 2) * 2);
            int s = (x & 3) * 4;
            *p = (*p & ~(15 << s)) | c << s;
        }
}
static void player_bars(void) {
    static s16 health = -1, mana = -1;
    int fill = (pl.health * 38 + MAX_HEALTH - 1) / MAX_HEALTH, low = pl.health * 10 <= MAX_HEALTH * 3;
    if (fill != health) player_bar(3, health = fill, low ? 14 : 4, low ? 14 : 3);
    fill = pl.mana * 38 / MAX_MANA;                /* loses its shine while too low to dash */
    if (fill != mana) player_bar(9, mana = fill, pl.mana >= DASH_MANA ? 6 : 5, 5);
}

static void combat_hud(void) {
    player_bars();
    int who = -1, nx, ny;
    for (int i = 0; i < num_spawns; i++) if (foes[i].health > 0 && foes[i].state == FOE_NOTICE) who = i;
    if (who >= 0 && project(&cam, enemies[who].x, enemies[who].y + U(1.9), enemies[who].z, &nx, &ny))
        put_obj(12, nx - 8, ny - 14, 16, 16, 0, 1, OBJ_NOTICE, 0, 0);
    else put_obj(12, 240, 0, 16, 16, 0, 1, 0, 0, 0);
    static s16 shown_reload = -1, shown_health[4] = { -1, -1, -1, -1 };
    int bank = reload && !ammo ? 2 : 0;                     /* red digits while reloading */
    put_obj(7, weapon->clip > 9 ? 194 : 204, 142, 16, 16, 0, 1, OBJ_ICON0 + (weapon - weapons) * 4, 0, 0);
    put_obj(8, weapon->clip > 9 ? 212 : 240, 142, 16, 16, 0, 1, OBJ_DIGIT0 + ammo / 10 * 4, 0, bank);
    put_obj(9, 222, 142, 16, 16, 0, 1, OBJ_DIGIT0 + ammo % 10 * 4, 0, bank);
    put_obj(10, reload ? 203 : 240, 135, 32, 8, 1, 1, OBJ_BAR_AMMO, 0, 0);
    int fill = reload ? (weapon->reload - reload) * 30 / weapon->reload : 0;
    if (fill != shown_reload) gauge(OBJ_BAR_AMMO, shown_reload = fill, 9);

    /* health bars over the target and whatever was hit lately, up to four */
    int n = 0;
    for (int k = -1; k < num_spawns && n < 4; k++) {
        int f = k < 0 ? lock : k, sx, sy;
        if (f < 0 || (k >= 0 && (k == lock || !bar_ticks[k]))) continue;
        if (!project(&cam, enemies[f].x, enemies[f].y + U(1.75), enemies[f].z, &sx, &sy)) continue;
        put_obj(n ? 23 + n : 11, sx - 16, sy - 6, 32, 8, 1, 1, OBJ_BAR_FOE + n * 4, 0, 0);
        fill = (foes[f].health * 30 + foe_max(f) - 1) / foe_max(f);
        if (fill != shown_health[n]) gauge(OBJ_BAR_FOE + n * 4, shown_health[n] = fill, 14);
        n++;
    }
    for (; n < 4; n++) put_obj(n ? 23 + n : 11, 240, 0, 32, 8, 1, 1, 0, 0, 0);
}

static void fps_draw(void) {
    int x = show_fps ? 222 : 240, l = load > 999 ? 999 : load;
    put_obj(27, x, 2, 8, 8, 0, 0, OBJ_TINY0 + fps / 10, 0, fps && fps < 29 ? BANK_RED : 0);
    put_obj(28, x + 4, 2, 8, 8, 0, 0, OBJ_TINY0 + fps % 10, 0, fps && fps < 29 ? BANK_RED : 0);
    put_obj(29, l > 99 ? x - 4 : 240, 9, 8, 8, 0, 0, OBJ_TINY0 + l / 100, 0, 2);
    put_obj(30, x, 9, 8, 8, 0, 0, OBJ_TINY0 + l / 10 % 10, 0, l > 99 ? 2 : 0);
    put_obj(31, x + 4, 9, 8, 8, 0, 0, OBJ_TINY0 + l % 10, 0, l > 99 ? 2 : 0);
    put_obj(32, x + 8, 9, 8, 8, 0, 0, OBJ_TINY10, 0, 0);
}
static void fps_count(u32 now, u16 busy) {
    fps_frames++;
    if (busy > load_max) load_max = busy;
    if (now - fps_from < 60) return;
    fps = (fps_frames * 60 + 30) / (now - fps_from);
    load = load_max * 100 / TIMER_FRAME;
    fps_from = now; fps_frames = load_max = 0;
}

static void hud(void) {
    fps_draw();
    menu_draw(paused);
    if (paused) {                                  /* leave the screen to the menu, but for her bars */
        for (int i = 6; i < 13; i++) put_obj(i, 240, 0, 8, 8, 0, 0, 0, 0, 0);
        for (int i = 24; i < 27; i++) put_obj(i, 240, 0, 8, 8, 0, 0, 0, 0, 0);
    } else { reticle(); combat_hud(); }
    put_obj(0, 0, 0, 64, 32, 1, 3, OBJ_HUD, 0, 0);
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
    BLDY = p ? 10 : 0;
    for (int i = 0; i < OBJ_PAL_LEN; i++) OBJ_PAL[16 + i] = p ? (obj_pal[i] >> 1) & 0x3def : obj_pal[i];
}

/* The hammer sweeps around her, one way and then the other, leaving sparks behind. */
static s32 sweep(int t) {
    t -= 4;
    s32 a = (t < 0 ? 0 : t > 8 ? 8 : t) * 0xE00 - 0x3800;
    return pl.swing_left ? -a : a;
}
static int hammer_draw(Billboard *out) {
    if (!pl.swing || pl.swing > 16) return 0;
    int n = 0, sx, sy, hx, hy;
    for (int i = 0; i < 4; i++) {
        int t = pl.swing - i * 2;
        if (i && (t < 4 || t > 12)) continue;
        u16 a = pl.facing + sweep(t);
        s32 r = U(1.7);
        Billboard *b = &out[n++];
        *b = (Billboard){ (pl.x >> 8) + (r * isin(a) >> 14), (pl.y >> 8) + U(1.1), (pl.z >> 8) + (r * icos(a) >> 14), 0,
                          SPR_SPARK + i - 1, U(.2), U(.4), 256, -1, 0, 0, 0 };
        if (i) continue;
        b->frame = SPR_HAMMER;
        if (project(&cam, b->x, b->y, b->z, &sx, &sy) && project(&cam, pl.x >> 8, (pl.y >> 8) + U(.8), pl.z >> 8, &hx, &hy))
            b->frame += (u16)(bearing(sx - hx, hy - sy) + 0x800) >> 12;
    }
    return n;
}

static void draw(void) {
    static EWRAM_BSS Billboard bb[MAX_DRAWN];
    int n = 0;
    cam.x = (pl.x >> 8) - ((CAM_DIST * isin(cam.yaw) - cam_side * icos(cam.yaw)) >> 14);
    cam.z = (pl.z >> 8) - ((CAM_DIST * icos(cam.yaw) + cam_side * isin(cam.yaw)) >> 14);
    cam.y = cam_base + CAM_HEIGHT; cam.time = tick;
    for (int i = 0; i < num_spawns; i++) {
        if (foes[i].health <= 0 && !(foes[i].dying & 2)) continue;
        bb[n] = enemies[i];
        bb[n++].flash = foes[i].flash || foes[i].dying;
    }
    Billboard *me = &bb[n++];
    *me = (Billboard){ pl.x >> 8, pl.y >> 8, pl.z >> 8, pl.shadow_y, player_frame(), U(.3), U(1.7), 256, pl.support, 38,
                        pl.hurt > HURT_TICKS - 5, pl.drown ? 1 : pl.safe & 4 ? 2 : 0 };
    if (pl.drown) me->shadow = 0;
    if (pl.drown && pl.drown <= 30)                /* in front of her */
        bb[n++] = (Billboard){ (pl.x >> 8) - (U(.4) * isin(cam.yaw) >> 14), WATER, (pl.z >> 8) - (U(.4) * icos(cam.yaw) >> 14), 0,
                               SPR_SPLASH + (pl.drown - 1) / 6, U(.1), U(.4), 256, -1, 0, 0, 0 };
    for (int i = 0; i < MAX_SHOTS; i++) {
        const Shot *s = &shots[i];
        if (!s->life && !s->boom) continue;
        int dir = ((u16)(s->yaw - cam.yaw + 0x1000)) >> 13, f;
        f = s->boom && !s->damage ? SPR_POP + s->boom * 4 / POP_TICKS : s->boom ? SPR_IMPACT + (s->boom * 18 / 60) % 12 : SPR_COMET + dir * 8 + (s->life * 18 / 60) % 8;
        s32 front = s->boom ? U(.3) : 0;           /* bursts show in front of what was hit */
        bb[n++] = (Billboard){ (s->x >> 8) - (front * isin(cam.yaw) >> 14), s->y >> 8, (s->z >> 8) - (front * icos(cam.yaw) >> 14), 0, f, U(.2), U(.4), s->boom && s->damage ? 150 : 256, -1, 0, 0, 0 };
    }
    n += hammer_draw(bb + n);
    n += knives_draw(bb + n);
    u16 from = TM3COUNT;
    while (flip_ready) ;                           /* previous frame not on screen yet */
    waited = TM3COUNT - from;
    hud();
    render_scene((u16 *)(dispcnt & 1 << 4 ? 0x06000000 : 0x0600A000), &cam, bb, n, me);
    if (!paused) {                                 /* fade out when defeated */
        BLDCNT = pl.dead ? 3 << 6 | 1 << 2 | 1 << 4 | 1 << 5 : 0;
        BLDY = pl.dead ? (DEATH_TICKS - pl.dead) * 16 / DEATH_TICKS : 0;
    }
    flip_ready = oam_ready = 1;
    dbg.frames++;
}

int main(void) {
    /* a flash cartridge's menu may have left things switched on */
    IME = 0; DISPCNT = 1 << 7;
    for (int i = 0; i < 4; i++) { REG16(0x0BA + i * 12) = 0; REG16(0x102 + i * 4) = 0; }      /* DMA, timers */
    for (int i = 0x010; i < 0x056; i += 2) REG16(i) = 0;                 /* scrolling, windows, blending */
    REG16(0x020) = REG16(0x026) = 256;                                   /* landscape layer drawn 1:1 */
    TM3CNT = 1 << 7 | 1;
    for (int i = 0; i < 256; i++) BG_PAL[i] = bg_pal[i];
    for (int i = 0; i < OBJ_PAL_LEN; i++) OBJ_PAL[i] = OBJ_PAL[16 + i] = OBJ_PAL[32 + i] = obj_pal[i];
    for (int i = 0; i < OBJ_PAL_LEN; i++) OBJ_PAL[BANK_DIM * 16 + i] = OBJ_PAL[BANK_GOLD * 16 + i] = obj_pal[i];
    OBJ_PAL[BANK_RED * 16 + 2] = obj_pal[14];
    OBJ_PAL[BANK_DIM * 16 + 2] = 17 | 17 << 5 | 20 << 10;
    OBJ_PAL[BANK_GOLD * 16 + 2] = 31 | 25 << 5 | 8 << 10;
    for (int i = 0; i < 512; i++) OAM[i] = i & 3 ? 0 : 2 << 8;
    for (int i = 0; i < NUM_OBJ * 4; i++) oam_buf[i] = i & 3 ? 0 : 2 << 8;
    oam_buf[19] = oam_buf[31] = 128;               /* affine setting 1: twice the size */
    vu16 *t = (vu16 *)0x06014000;
    for (const u16 *s = obj_tiles; s < obj_tiles_end; ) *t++ = *s++;
    for (int i = 0; i < 160; i++) sky[i] = sky_grad[i];
    BG2CNT = 2;

    start_area();
    dbg.magic = 0x57495443;

    IRQ_VECTOR = irq;
    DISPSTAT = 1 << 3; IE = 1; IME = 1;
    draw();

    u32 seen = vblanks, prev = 0, pressed = 0, mute = 0;
    for (;;) {
        u32 now;
        while ((now = vblanks) - seen < 2) ;          /* steady 30 fps; logic still steps at 60 Hz */
        int steps = now - seen; seen = now;
        u16 from = TM3COUNT;
        if (steps > 4) steps = 4;
        u32 held = ~KEYINPUT & 0x3ff; pressed = (held | keys_seen) & ~prev; keys_seen = 0; prev = held;
        if (paused) {
            if (menu_update(pressed)) {
                switch_weapon(menu.pick);          /* costs nothing if it is still the same one */
                set_paused(0);
                mute = held & ~(KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT); pressed = 0;     /* until let go */
            } else {                               /* the landscape stays as it is */
                while (flip_ready || oam_ready) ;
                hud();
                oam_ready = 1;
            }
            fps_from = now - 2; fps_frames = load_max = 0;
        } else if (pressed & KEY_START) { menu_open(weapon - weapons); set_paused(1); draw(); }
        mute &= held; held &= ~mute;
        if (!paused) {
            for (int i = 0; i < steps; i++) { update(held, pressed); pressed = 0; }
            draw();
            fps_count(now, TM3COUNT - from - waited);
        }
        dbg.ticks = tick; dbg.paused = paused; dbg.grounded = pl.grounded;
        dbg.x = pl.x; dbg.y = pl.y; dbg.z = pl.z; dbg.yaw = cam.yaw; dbg.facing = pl.facing;
        dbg.ammo = ammo; dbg.reload = reload; dbg.health = foes[0].health;
        dbg.hp = pl.health; dbg.foe_state = foes[0].state; dbg.foe_x = foes[0].x; dbg.foe_z = foes[0].z; dbg.knives = knives_flying();
        dbg.mana = pl.mana; dbg.dash = pl.dash;
        dbg.weapon = weapon - weapons; dbg.pick = menu.pick; dbg.page = menu.page; dbg.show_fps = show_fps; dbg.swing = pl.swing;
        dbg.h1 = foes[1].health; dbg.h2 = foes[2].health; dbg.h3 = foes[3].health;
        dbg.fps = fps; dbg.load = load; dbg.drown = pl.drown; dbg.left = pl.swing_left;
        dbg.boxes = 0;
        for (int i = 0; i < num_boxes; i++) dbg.boxes += boxes[i].x1 >= boxes[i].x0;
        dbg.shots = 0;
        for (int i = 0; i < MAX_SHOTS; i++) dbg.shots += shots[i].life != 0;
    }
}
