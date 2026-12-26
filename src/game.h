#pragma once
#include "gba.h"
/* World units: 1.0 = 256 (Q8). Game positions carry 8 more bits (Q16).
   Angles: 65536 = full turn, 0 = +z, increasing clockwise seen from above. */
#define U(x) ((s32)((x) * 256))
#define Q(x) ((s32)((x) * 65536))

typedef struct {
    s16 x0, x1, y0, y1, z0, z1;  /* extents at the base */
    s16 taper;                   /* how far each side leans in at the top */
    u8 scenery;
} Box;

typedef struct {
    s32 x, y, z;       /* feet, Q8 */
    s32 shadow_y;
    s16 frame;
    s16 radius;        /* depth extent for sorting */
    s16 height;
    s16 scale;         /* 256 = drawn 1:1 at the player's distance */
    s8 support;        /* box it stands on or hovers over, -1 = ground */
    u8 shadow;         /* shadow radius, 1/64 unit */
    u8 flash;          /* draw as a white silhouette */
} Billboard;

typedef struct { s32 x, y, z; u16 yaw; } Camera;

extern const Box boxes[];
extern const int num_boxes;
typedef struct { s16 x0, z0, x1, z1, w; } PathSeg;
extern const PathSeg paths[];
extern const int num_paths;
typedef struct { s16 x, z; u8 kind; } EnemySpawn;
enum { KIND_MUSHROOM, KIND_GNOME, KIND_DUMMY };   /* dummies stand still and never attack */
extern const EnemySpawn spawns[];
extern const int num_spawns;

#define HORIZON 46
#define CAM_DIST U(6.3)
#define CAM_HEIGHT U(3.2)
#define ARENA U(29)
#define MAX_BB 16
#define HALF U(0.35)              /* half width and height of anyone who walks */
#define TALL U(1.6)
#define FOE_HEALTH 24
#define DUMMY_HEALTH 48
extern const s32 start_x, start_z;  /* where the player begins */
extern const u8 foes_passive;     /* test builds: enemies stand still */

int overlaps(const Box *b, s32 x, s32 z, s32 half);
int blocked(s32 x, s32 y, s32 z);
s32 floor_below(s32 x, s32 y, s32 z, s32 half, s8 *box);
const Box *walk_blocker(s32 ax, s32 az, s32 bx, s32 bz, s32 y);
#define clear_walk(...) (!walk_blocker(__VA_ARGS__))
int sees(s32 ax, s32 ay, s32 az, s32 bx, s32 by, s32 bz, s32 pad);
u32 isqrt(u32 v);
u16 bearing(s32 dx, s32 dz);

s32 isin(u32 a);
s32 icos(u32 a);
s32 project(const Camera *cam, s32 x, s32 y, s32 z, int *sx, int *sy);
void render_scene(u16 *page, const Camera *cam, const Billboard *bb, int nbb, const Billboard *player);
void fill_words(void *dst, u32 value, u32 bytes);   /* bytes: multiple of 32 */
