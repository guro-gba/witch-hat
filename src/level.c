#include "game.h"
#define B(x0,x1,z0,z1,y0,y1,t,s) {U(x0),U(x1),U(y0),U(y1),U(z0),U(z1),U(t),s}
const Box level_boxes[] = {
    /* right-hand route, each step within one jump */
    B(4, 8, 10, 14, 0, 1.3, .2, 0),
    B(10, 13.5, 13, 16.5, 0, 2.6, .25, 0),
    B(9, 12.5, 19, 22.5, 0, 3.9, .3, 0),
    B(4.2, 7.2, 16.4, 19.4, 4.6, 5.2, 0, 0),        /* floating slab */
    B(2, 6.5, 21.5, 25, 0, 2.6, .25, 0),
    /* left-hand pair */
    B(-10, -6, 9, 12.5, 0, 1.2, .2, 0),
    B(-15.5, -11.5, 11, 15, 0, 2.4, .25, 0),
    /* behind the start */
    B(-5, -1, -14, -10, 0, 1.5, .2, 0),
    B(.5, 4.5, -17, -13, 0, 2.8, .25, 0),
    /* boulders to hide behind */
    B(1.2, 3, 8.2, 9.4, 0, 1.4, .2, 0),
    B(8.2, 10, 3.6, 4.8, 0, 1.4, .2, 0),
#ifdef BIG_LEVEL         /* only for `make test`: some 250 more platforms, right out to the edge of the map */
#define R4(z) B(-118, -114, z, z+4, 0, 1.3, .2, 0), B(-106, -102, z+2, z+6, 0, 2.6, .25, 0), B(-94, -90, z, z+4, 0, 1.3, .2, 0), \
    B(-82, -78, z+2, z+6, 0, 2.6, .25, 0), B(-70, -66, z, z+4, 0, 1.3, .2, 0), B(-58, -54, z+2, z+6, 0, 2.6, .25, 0), \
    B(54, 58, z, z+4, 0, 1.3, .2, 0), B(66, 70, z+2, z+6, 0, 2.6, .25, 0), B(78, 82, z, z+4, 0, 1.3, .2, 0), \
    B(90, 94, z+2, z+6, 0, 2.6, .25, 0), B(102, 106, z, z+4, 0, 1.3, .2, 0), B(114, 118, z+2, z+6, 0, 2.6, .25, 0)
    R4(-120), R4(-108), R4(-96), R4(-84), R4(-72), R4(-60), R4(-48), R4(-36), R4(-24), R4(-12), R4(0),
    R4(12), R4(24), R4(36), R4(48), R4(60), R4(72), R4(84), R4(96), R4(108),
#else
    /* cliffs around the field; low ones show their grass tops */
    B(-36, -10, 26, 40, 0, 2.6, 1.2, 1),
    B(-10, 9, 29, 40, 0, 1.8, 1, 1),
    B(9, 38, 27, 40, 0, 4.6, 2, 1),
    B(27, 40, 2, 27, 0, 2.7, 1.2, 1),
    B(28, 40, -28, 2, 0, 5, 2, 1),
    B(4, 40, -42, -28, 0, 2.5, 1.2, 1),
    B(-38, 4, -42, -27, 0, 4.4, 2, 1),
    B(-42, -28, -27, -4, 0, 2.4, 1.2, 1),
    B(-42, -27, -4, 26, 0, 4.2, 1.8, 1),
#endif
};
const int num_level_boxes = sizeof level_boxes / sizeof *level_boxes;
#ifdef BIG_LEVEL
const s32 arena = U(124);
#else
const s32 arena = U(29);
#endif
#define P(a,b,c,d,w) {U(a),U(b),U(c),U(d),U(w)}
const PathSeg paths[] = {
    P(0, -8, 0, -3, .9), P(0, -3, 0, 2, .9), P(0, 2, .5, 7, .9), P(.5, 7, 0, 12, .9),
    P(0, 12, -1.5, 17, .9), P(-1.5, 17, -2, 22, .9), P(-2, 22, -2, 28, .9),
};
const int num_paths = sizeof paths / sizeof *paths;
#define R(a,b,c,d,w) {U(a),U(b),U(c),U(d),U(w)}
const RiverSeg river[] = {
    R(-32, -.5, -22, -1.5, 1.7), R(-22, -1.5, -13, -4, 1.7), R(-13, -4, -4, -2.5, 1.7), R(-4, -2.5, 4, -2.5, 1.7),
    R(4, -2.5, 12, -4.5, 1.7), R(12, -4.5, 21, -2, 1.7), R(21, -2, 32, -3, 1.7),
};
#if defined PASSIVE || defined BIG_LEVEL || defined NO_RIVER      /* tests that need open ground */
const int num_river = 0;
#else
const int num_river = sizeof river / sizeof *river;
#endif
const s16 bridge_x = 0, bridge_w = U(1.2);
#define E(x,z,k) {U(x),U(z),k}
const EnemySpawn spawns[] = {
    E(4, 7, KIND_GNOME),
#ifdef CROWD             /* only for `make test`: a fight with five at once */
    E(1, 5, KIND_GNOME), E(7, 6, KIND_GNOME), E(-2, 6, KIND_GNOME), E(-4, 8, KIND_GNOME),
#elif !defined PASSIVE
    /* training dummies, close enough together for one swing */
    E(-14.3, -20.4, KIND_DUMMY), E(-13, -21, KIND_DUMMY), E(-11.7, -20.4, KIND_DUMMY),
#endif
#ifdef MANY_ENEMIES      /* only for the lock-on cycling test: see `make test` */
    E(-3.5, 4.5, 0), E(-3, 14, 0), E(11.7, 15, 1), E(-13.5, 13, 0),
    E(16, 6, 0), E(-8, -5, 1), E(-3, -12, 0), E(9, -9, 1), E(4, 23, 1),
#endif
};
#ifdef PASSIVE
const u8 foes_passive = 1;
const s32 start_x = 0, start_z = 0;
#else
const s32 start_x = 0, start_z = U(-8);
const u8 foes_passive = 0;
#endif
#ifdef CROWD
const u8 no_harm = 1;
#else
const u8 no_harm = 0;
#endif
const int num_spawns = sizeof spawns / sizeof *spawns;
