#pragma once
#include "game.h"

enum { FOE_IDLE, FOE_NOTICE, FOE_STRAFE, FOE_COVER, FOE_PEEK, FOE_AIM, FOE_THROW, FOE_RETURN };

typedef struct { s32 x, z; u8 ok; } Spot;
typedef struct {
    s32 x, z, floor;              /* x, z in Q16; floor in Q8 */
    s16 health, respawn;
    u8 flash, dying, state;
    u8 timer, cooldown, knives;   /* knives left in this volley */
    s8 side;                      /* strafing direction */
    u8 turn, stuck, retreat, detour;
    u8 open;                      /* clear line to the player, looked up every 4th tick */
    /* current walk: up to one corner to go round, then the goal */
    Spot via, goal;
    /* spot search, one candidate per tick */
    Spot cover, peek, best_cover, best_peek;
    s32 cover_cost, peek_cost;
    u8 plan_box, plan_point;
} Foe;

extern Foe foes[MAX_BB];
extern Billboard enemies[MAX_BB];

static inline int foe_max(int i) { return spawns[i].kind == KIND_DUMMY ? DUMMY_HEALTH : FOE_HEALTH; }
void foes_init(void);
void foes_update(s32 px, s32 py, s32 pz);          /* player's feet, Q8 */
void foe_hurt(int i, int damage);
int foe_at(s32 x, s32 y, s32 z);
int knives_draw(Billboard *out);
int knives_flying(void);

int player_struck(s32 x, s32 y, s32 z, int damage); /* in main.c: true if it hit her */
