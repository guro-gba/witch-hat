/* Gnome behaviour. Once he notices the player he repeats:
     cooldown: duck behind cover if some is close enough, otherwise strafe side to side
     peek:     walk to where he has a clear line within range
     aim:      stand still for a moment
     return:   once she is too far from where he started, walk back there and forget her
     throw:    two knives in quick succession, both aimed at where
               the player is heading, then the cooldown starts again */
#include "foe.h"
#include "gfx.h"

#define NOTICE_RANGE U(14)         /* further than the wand can hit him from (about 11) */
#define FORGET_RANGE U(33)        /* from him */
#define LEASH_RANGE U(30)         /* from his starting point: beyond this he goes home */
#define REJOIN_RANGE U(25)        /* she has to come back this close to interrupt that */
#define THROW_RANGE U(9.5)
#define NOTICE_TICKS 26
#define AIM_TICKS 24
#define KNIVES 2
#define KNIFE_GAP 20              /* 3 a second */
#define KNIFE_COOLDOWN 90
#define PACE 12                   /* ticks per sample when judging how she moves */
#define KNIFE_DAMAGE 5
#define KNIFE_SPEED Q(0.44)
#define KNIFE_LIFE 24             /* 10.5 units, like the default wand */
#define WALK_SPEED Q(0.07)
#define STRAFE_SPEED Q(0.06)
#define COVER_REACH U(5)
#define HAND U(0.7)               /* throwing height; also where cover has to protect him */
#define CHEST U(0.8)
#define TUCKED (-U(0.25))         /* sight-line padding that means his whole body is hidden */
#define SPOT_GAP U(0.6)           /* how far spots stand off from walls */
#define FLASH_TICKS 6
#define DYING_TICKS 24
#define RESPAWN_TICKS 300         /* so there is always something to test on; 0 = never */
#define SLEEP_RANGE U(48)         /* from the player: nothing to see, so no thinking */
#define PLANS 2                   /* gnomes that may look for cover each tick */
#define MAX_KNIVES 6

Foe foes[MAX_BB];
Billboard enemies[MAX_BB];
static struct { s32 x, y, z, vx, vy, vz; u8 life; } knives[MAX_KNIVES];
static struct { s16 x, z; } trail[32];             /* where the player was, by tick */
static u32 clock, seed = 0x2545F491;

static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed >> 8; }
static s32 dist(s32 dx, s32 dz) { return isqrt(dx * dx + dz * dz); }

static void place(int i) {
    Foe *f = &foes[i];
    *f = (Foe){ .x = spawns[i].x << 8, .z = spawns[i].z << 8, .health = foe_max(i), .side = 1 };
    f->floor = spawn_floor(spawns[i].x, spawns[i].z);
    static const s16 looks[] = { SPR_MUSHROOM, SPR_GNOME, SPR_DUMMY };
    enemies[i] = (Billboard){ spawns[i].x, f->floor, spawns[i].z, f->floor, looks[spawns[i].kind],
                              U(.4), U(1.2), 336, -1, 32, 0, 0 };
}
void foes_init(void) {
    for (int i = 0; i < num_spawns; i++) place(i);
    for (int i = 0; i < MAX_KNIVES; i++) knives[i].life = 0;
    for (int i = 0; i < 32; i++) { trail[i].x = start_x; trail[i].z = start_z; }
}

/* ---- walking ---- */
static int stands(const Foe *f, s32 x, s32 z) {    /* free, and still on the same level */
    return stands_at(x, f->floor, z);
}
static int step(Foe *f, s32 dx, s32 dz) {          /* Q16; slides along walls */
    int moved = 0;
    if (dx && stands(f, (f->x + dx) >> 8, f->z >> 8)) { f->x += dx; moved = 1; }
    if (dz && stands(f, f->x >> 8, (f->z + dz) >> 8)) { f->z += dz; moved = 1; }
    return moved;
}
static int walk_dir(Foe *f, s32 dx, s32 dz, s32 speed) {
    s32 d = dist(dx, dz);
    if (d < 4) return 0;
    return step(f, (speed >> 4) * dx / d << 4, (speed >> 4) * dz / d << 4);
}
/* Plan a walk to p, straight or round one corner of a box. Returns its length, or -1. */
static s32 route(const Foe *f, const Spot *p, const Box *b, Spot *via) {
    s32 x = f->x >> 8, z = f->z >> 8, best = -1;
    via->ok = 0;
    if (clear_walk(x, z, p->x, p->z, f->floor)) return dist(p->x - x, p->z - z);
    if (!b) return -1;
    for (int k = 0; k < 4; k++) {
        s32 cx = k & 1 ? b->x1 + SPOT_GAP : b->x0 - SPOT_GAP, cz = k & 2 ? b->z1 + SPOT_GAP : b->z0 - SPOT_GAP;
        if (!clear_walk(x, z, cx, cz, f->floor) || !clear_walk(cx, cz, p->x, p->z, f->floor)) continue;
        s32 d = dist(cx - x, cz - z) + dist(p->x - cx, p->z - cz);
        if (best < 0 || d < best) { best = d; *via = (Spot){ cx, cz, 1 }; }
    }
    return best;
}
static const Box *box_near(const Spot *p) {
    for (int i = 0; i < num_boxes; i++)
        if (!boxes[i].scenery && p->x > boxes[i].x0 - U(1) && p->x < boxes[i].x1 + U(1) &&
            p->z > boxes[i].z0 - U(1) && p->z < boxes[i].z1 + U(1)) return &boxes[i];
    return 0;
}
static s32 set_goal(Foe *f, const Spot *p) {
    s32 d = p->ok ? route(f, p, box_near(p), &f->via) : -1;
    f->goal = *p;
    f->goal.ok = d >= 0;
    f->stuck = 0;
    return d;
}
/* Follow the current route. Returns 1 on arrival or when stuck. */
static int follow(Foe *f) {
    Spot *t = f->via.ok ? &f->via : &f->goal;
    if (!t->ok) return 1;
    s32 dx = t->x - (f->x >> 8), dz = t->z - (f->z >> 8);
    if (dist(dx, dz) < U(.12)) { t->ok = 0; return t == &f->goal; }
    if (!walk_dir(f, dx, dz, WALK_SPEED) && ++f->stuck > 10) { f->goal.ok = f->via.ok = 0; return 1; }
    return 0;
}

/* Head for a corner of whatever stands between him and the player. */
static int detour(Foe *f, s32 px, s32 pz) {
    s32 x = f->x >> 8, z = f->z >> 8, best = -1;
    int on = on_bridge(x, z);
    if (num_river && f->floor == 0 && (z > river_mid(x)) != (pz > river_mid(px)) ? 1 : on && wades(x, z, px, pz)) {
        s32 mid = river_mid(bridge_x), end = pz > river_mid(px) ? U(2.6) : -U(2.6);     /* first his end of it, then hers */
        s32 mine = z > river_mid(x) ? U(2.6) : -U(2.6);
        if (!on && dist(x - bridge_x, z - mid - mine) > U(.4)) end = mine;
        px = bridge_x; pz = mid + end;
        if (clear_walk(x, z, px, pz, f->floor)) {
            f->goal = (Spot){ px, pz, 1 }; f->via.ok = f->stuck = 0;
            return 1;
        }
        s32 far = dist(px - x, pz - z);            /* round the river's bends, as far along as he can go directly */
        Spot bend = { 0, 0, 0 };
        for (int i = 1; i < num_river; i++) {
            s32 bx = river[i].x0, bz = river[i].z0 + (mine > 0 ? river[i].w + U(.9) : -river[i].w - U(.9));
            s32 left = dist(px - bx, pz - bz);
            if (left + U(.3) > far || !stands(f, bx, bz) || !clear_walk(x, z, bx, bz, f->floor)) continue;
            far = left; bend = (Spot){ bx, bz, 1 };
        }
        if (bend.ok) { f->goal = bend; f->via.ok = f->stuck = 0; return 1; }
    }
    const Box *b = walk_blocker(x, z, px, pz, f->floor);
    if (!b) return 0;
    for (int k = 0; k < 4; k++) {
        Spot c = { k & 1 ? b->x1 + SPOT_GAP : b->x0 - SPOT_GAP, k & 2 ? b->z1 + SPOT_GAP : b->z0 - SPOT_GAP, 1 };
        s32 there = dist(c.x - x, c.z - z), d = there + dist(px - c.x, pz - c.z);
        if (there < U(.3) || !stands(f, c.x, c.z) || !clear_walk(x, z, c.x, c.z, f->floor)) continue;
        if (best < 0 || d < best) { best = d; f->goal = c; }
    }
    f->via.ok = f->stuck = 0;
    return best >= 0;
}

/* ---- finding places to hide and to throw from ---- */
/* Tests one spot beside a nearby box each tick, and publishes the best two after a full pass. */
static void plan(Foe *f, s32 px, s32 py, s32 pz) {
    s32 x = f->x >> 8, z = f->z >> 8;
    if (f->plan_point == 0)
        while (f->plan_box < num_boxes) {
            const Box *b = &boxes[f->plan_box];
            if (!b->scenery && b->y0 <= f->floor && b->y1 > f->floor && x > b->x0 - U(5) && x < b->x1 + U(5) &&
                z > b->z0 - U(5) && z < b->z1 + U(5)) break;
            f->plan_box++;
        }
    if (f->plan_box >= num_boxes) {
        f->cover = f->best_cover; f->peek = f->best_peek;
        f->best_cover.ok = f->best_peek.ok = 0;
        f->plan_box = f->plan_point = 0;
        return;
    }
    const Box *b = &boxes[f->plan_box];
    int side = f->plan_point >> 2, along = f->plan_point & 3;
    if (++f->plan_point == 16) { f->plan_point = 0; f->plan_box++; }
    s32 w = (b->x1 - b->x0) * (2 * along + 1) >> 3, d = (b->z1 - b->z0) * (2 * along + 1) >> 3;
    Spot p = { side < 2 ? b->x0 + w : side == 2 ? b->x0 - SPOT_GAP : b->x1 + SPOT_GAP,
               side >= 2 ? b->z0 + d : side == 0 ? b->z0 - SPOT_GAP : b->z1 + SPOT_GAP, 1 }, via;
    if (!stands(f, p.x, p.z)) return;
    s32 away = dist(p.x - px, p.z - pz), least = dist(p.x - x, p.z - z);   /* no route is shorter */
    int seen = sees(px, py + CHEST, pz, p.x, f->floor + HAND, p.z, U(.2));
    if (seen && (away > THROW_RANGE || away < U(3))) return;
    if (seen ? f->best_peek.ok && least >= f->peek_cost : least > COVER_REACH || (f->best_cover.ok && least >= f->cover_cost)) return;
    if (!seen && sees(px, py + CHEST, pz, p.x, f->floor + HAND, p.z, TUCKED)) return;
    s32 cost = route(f, &p, b, &via);
    if (cost < 0) return;
    if (!seen && cost <= COVER_REACH && (!f->best_cover.ok || cost < f->cover_cost)) { f->best_cover = p; f->cover_cost = cost; }
    if (seen && (!f->best_peek.ok || cost < f->peek_cost)) { f->best_peek = p; f->peek_cost = cost; }
}

/* Note how the player is moving: her last PACE ticks, and how much that turned from the PACE before. */
static s32 seen_x, seen_z, move_x, move_z, turn_cos, turn_sin;
static void read_player(void) {
    int now = clock & 31, mid = (clock - PACE) & 31, old = (clock - 2 * PACE) & 31;
    s32 ax = trail[mid].x - trail[old].x, az = trail[mid].z - trail[old].z;
    s32 bx = trail[now].x - trail[mid].x, bz = trail[now].z - trail[mid].z;
    s32 len = dist(ax, az) * dist(bx, bz) >> 6;
    seen_x = trail[now].x; seen_z = trail[now].z;
    move_x = bx; move_z = bz;
    if (len > 0) {
        turn_cos = ((ax * bx + az * bz) << 6) / len;
        turn_sin = ((ax * bz - az * bx) << 6) / len;
    }
    if (len == 0 || turn_cos < 3400) { turn_cos = 4096; turn_sin = 0; }   /* a sharp turn is not a curve */
}
/* Where she will be some ticks after that if she carries on, curve included. */
static void foresee(int ticks, s32 *x, s32 *z) {
    s32 mx = move_x, mz = move_z;
    *x = seen_x; *z = seen_z;
    while (ticks > 0) {
        s32 nx = (mx * turn_cos - mz * turn_sin) >> 12, nz = (mx * turn_sin + mz * turn_cos) >> 12;
        int part = ticks < PACE ? ticks : PACE;
        mx = nx; mz = nz;
        *x += mx * part / PACE; *z += mz * part / PACE;
        ticks -= PACE;
    }
}

/* Each knife goes where she is heading as it is thrown, so it takes a change of direction
   after each throw to dodge both. */
static void throw_knife(const Foe *f, s32 px, s32 py, s32 pz) {
    read_player();
    for (int i = 0; i < 3; i++)                    /* settle on the flight time */
        foresee(dist(px - (f->x >> 8), pz - (f->z >> 8)) / (KNIFE_SPEED >> 8), &px, &pz);
    for (int i = 0; i < MAX_KNIVES; i++) {
        if (knives[i].life) continue;
        s32 dx = px - (f->x >> 8), dz = pz - (f->z >> 8), dy = py + CHEST - f->floor - HAND;
        s32 d = dist(dx, dz);
        if (d < U(1)) d = U(1);
        knives[i].x = f->x; knives[i].z = f->z; knives[i].y = (f->floor + HAND) << 8;
        knives[i].vx = (KNIFE_SPEED >> 4) * dx / d << 4;
        knives[i].vz = (KNIFE_SPEED >> 4) * dz / d << 4;
        knives[i].vy = (KNIFE_SPEED >> 4) * dy / d << 4;
        knives[i].life = KNIFE_LIFE;
        return;
    }
}
static void start_cooldown(Foe *f) {
    f->state = FOE_STRAFE; f->cooldown = KNIFE_COOLDOWN;
    f->side = rnd() & 1 ? 1 : -1; f->turn = 25 + rnd() % 20;
}

static void start_peek(Foe *f) {
    f->state = FOE_PEEK; f->goal.ok = f->via.ok = f->detour = 0; f->timer = 90;
}

/* How far is she from where he started? */
static s32 from_home(const Foe *f, s32 px, s32 pz) {
    const EnemySpawn *s = &spawns[f - foes];
    return dist(px - s->x, pz - s->z);
}
static void go_home(Foe *f) {
    const EnemySpawn *s = &spawns[f - foes];
    if (f->goal.ok) {
        if (!follow(f)) return;
        if (dist(s->x - (f->x >> 8), s->z - (f->z >> 8)) < U(.2)) {
            f->x = s->x << 8; f->z = s->z << 8; f->state = FOE_IDLE;
            return;
        }
    }
    f->via.ok = 0; f->stuck = 0;
    if (clear_walk(f->x >> 8, f->z >> 8, s->x, s->z, f->floor)) f->goal = (Spot){ s->x, s->z, 1 };
    else if (!detour(f, s->x, s->z)) walk_dir(f, s->x - (f->x >> 8), s->z - (f->z >> 8), WALK_SPEED);
}

static u32 may_plan;                               /* bit mask: whose turn it is to look for cover */
static void think(Foe *f, s32 px, s32 py, s32 pz) {
    s32 dx = px - (f->x >> 8), dz = pz - (f->z >> 8), d = dist(dx, dz);
    s32 x = f->x >> 8, z = f->z >> 8;
    if (d > SLEEP_RANGE) {                         /* go straight home */
        if (f->state != FOE_IDLE) place(f - foes);
        return;
    }
    if (!((clock + (f - foes)) & 3))
        f->open = (f->state != FOE_IDLE || d < NOTICE_RANGE) && sees(px, py + CHEST, pz, x, f->floor + HAND, z, U(.2));
    int open = f->open;
    if (f->state == FOE_IDLE) {
        if (d < NOTICE_RANGE && open) { f->state = FOE_NOTICE; f->timer = NOTICE_TICKS; }
        return;
    }
    if (f->state == FOE_RETURN) {
        if (d < NOTICE_RANGE && open && from_home(f, px, pz) < REJOIN_RANGE) { f->state = FOE_NOTICE; f->timer = NOTICE_TICKS; }
        else go_home(f);
        return;
    }
    if (f->state != FOE_AIM && f->state != FOE_THROW &&            /* finishes a volley first */
        (d > FORGET_RANGE || from_home(f, px, pz) > LEASH_RANGE)) {
        f->state = FOE_RETURN; f->goal.ok = f->via.ok = 0;
        return;
    }
    if (may_plan >> (f - foes) & 1) plan(f, px, py, pz);
    if (f->cooldown) f->cooldown--;

    switch (f->state) {
    case FOE_NOTICE:
        if (!--f->timer) start_peek(f);
        break;
    case FOE_STRAFE: {
        if (!f->cooldown) { start_peek(f); break; }
        if (f->cover.ok) {                         /* somewhere to hide, with time to get there? */
            s32 cost = set_goal(f, &f->cover);
            f->cover.ok = 0;
            if (cost >= 0 && cost <= (f->cooldown - 10) * (WALK_SPEED >> 8) &&
                !sees(px, py + CHEST, pz, f->goal.x, f->floor + HAND, f->goal.z, TUCKED)) { f->state = FOE_COVER; break; }
        }
        if (!--f->turn) { f->side = -f->side; f->turn = 25 + rnd() % 20; }
        /* sideways, easing back to a comfortable distance */
        s32 near = d < U(4.5) ? -1 : d > U(8.5) ? 1 : 0;
        if (!walk_dir(f, f->side * dz + near * dx / 2, -f->side * dx + near * dz / 2, STRAFE_SPEED)) {
            f->side = -f->side; f->turn = 25 + rnd() % 20;
        }
        break;
    }
    case FOE_COVER:
        if (!f->cooldown) { start_peek(f); break; }
        if (follow(f) && open) { f->state = FOE_STRAFE; f->turn = 30; }   /* flanked */
        break;
    case FOE_PEEK:
        if (open && d <= THROW_RANGE) { f->state = FOE_AIM; f->timer = AIM_TICKS; f->knives = KNIVES; break; }
        if (!(clock & 15) && f->goal.ok && !f->detour &&       /* she moved: that spot is no use any more */
            !sees(px, py + CHEST, pz, f->goal.x, f->floor + HAND, f->goal.z, U(.2))) f->goal.ok = f->via.ok = 0;
        if (f->goal.ok || f->via.ok) { follow(f); break; }
        if (f->peek.ok) { s32 c = set_goal(f, &f->peek); f->peek.ok = f->detour = 0; if (c >= 0) break; }
        if (!f->retreat && detour(f, px, pz)) { f->detour = 1; break; }
        /* nothing better known: head for the player, or back off if she is out of view above */
        if (!--f->timer) { f->timer = 60; f->retreat = !open && !f->retreat; }
        if (f->retreat) { dx = -dx; dz = -dz; }
        if (!walk_dir(f, dx, dz, WALK_SPEED)) walk_dir(f, f->side * dz, -f->side * dx, WALK_SPEED);
        break;
    case FOE_AIM:
    case FOE_THROW:
        if (--f->timer) break;
        throw_knife(f, px, py, pz);
        f->state = FOE_THROW; f->timer = KNIFE_GAP; f->retreat = 0;
        if (!--f->knives) start_cooldown(f);
        break;
    }
}

static void update_knives(void) {
    for (int i = 0; i < MAX_KNIVES; i++) {
        if (!knives[i].life) continue;
        knives[i].x += knives[i].vx; knives[i].y += knives[i].vy; knives[i].z += knives[i].vz;
        s32 x = knives[i].x >> 8, y = knives[i].y >> 8, z = knives[i].z >> 8;
        knives[i].life--;
        if (y < 0 || player_struck(x, y, z, KNIFE_DAMAGE)) { knives[i].life = 0; continue; }
        for (int b = 0; b < num_boxes; b++)
            if (y > boxes[b].y0 && y < boxes[b].y1 && overlaps(&boxes[b], x, z, 0)) knives[i].life = 0;
    }
}

void foes_update(s32 px, s32 py, s32 pz) {
    clock++;
    trail[clock & 31].x = px; trail[clock & 31].z = pz;
    static u8 next;                                /* take turns among those in a fight */
    may_plan = 0;
    for (int n = num_spawns, left = PLANS; n > 0 && left; n--) {
        int i = next;
        if (++next >= num_spawns) next = 0;
        if (foes[i].health > 0 && foes[i].state != FOE_IDLE && foes[i].state != FOE_RETURN) { may_plan |= 1u << i; left--; }
    }
    int k = clock % num_spawns;                    /* the box under someone may have been reloaded */
    floor_below(enemies[k].x, foes[k].floor + 2, enemies[k].z, 0, &enemies[k].support);
    for (int i = 0; i < num_spawns; i++) {
        Foe *f = &foes[i];
        Billboard *b = &enemies[i];
        if (f->flash) f->flash--;
        if (f->health <= 0) {
            if (f->dying) f->dying--;
            else if (f->respawn && !--f->respawn) place(i);
            continue;
        }
        if (foes_passive || spawns[i].kind == KIND_DUMMY) continue;
        s32 ox = f->x, oz = f->z;
        think(f, px, py, pz);
        s32 hop = 0;
        if (f->state == FOE_NOTICE) { s32 t = NOTICE_TICKS - f->timer; hop = t * (NOTICE_TICKS - t) * U(.5) / (NOTICE_TICKS * NOTICE_TICKS / 4); }
        else if (f->x != ox || f->z != oz) { hop = isin(clock * 3277) >> 9; if (hop < 0) hop = -hop; }   /* waddle */
        b->x = f->x >> 8; b->z = f->z >> 8; b->y = f->floor + hop; b->shadow_y = f->floor;
        /* crouch while aiming, spring up on the throw */
        b->scale = f->state == FOE_AIM ? 336 - (AIM_TICKS - f->timer) * 2 : f->state == FOE_THROW && f->timer > 12 ? 360 : 336;
    }
    update_knives();
}

void foe_hurt(int i, int damage) {
    Foe *f = &foes[i];
    f->health -= damage;
    f->flash = FLASH_TICKS;
    if (f->health <= 0) { f->health = 0; f->dying = DYING_TICKS; f->respawn = RESPAWN_TICKS; }
    else if (spawns[i].kind == KIND_DUMMY) return;
    else if (f->state == FOE_IDLE || (f->state == FOE_RETURN &&
             from_home(f, trail[clock & 31].x, trail[clock & 31].z) < LEASH_RANGE)) { f->state = FOE_NOTICE; f->timer = NOTICE_TICKS; }
}
int foe_at(s32 x, s32 y, s32 z) {
    for (int i = 0; i < num_spawns; i++) {
        s32 dx = x - enemies[i].x, dz = z - enemies[i].z;
        if (foes[i].health > 0 && y > enemies[i].y && y < enemies[i].y + U(1.4) &&
            dx > -U(2) && dx < U(2) && dz > -U(2) && dz < U(2) && dx * dx + dz * dz < U(.6) * U(.6)) return i;
    }
    return -1;
}
int knives_flying(void) {
    int n = 0;
    for (int i = 0; i < MAX_KNIVES; i++) n += knives[i].life != 0;
    return n;
}
int knives_draw(Billboard *out) {
    int n = 0;
    for (int i = 0; i < MAX_KNIVES; i++)
        if (knives[i].life)
            out[n++] = (Billboard){ knives[i].x >> 8, knives[i].y >> 8, knives[i].z >> 8, 0,
                                    SPR_KNIFE + (knives[i].life >> 1 & 7), U(.2), U(.4), 340, -1, 0, 0, 0 };
    return n;
}
