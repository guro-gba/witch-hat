#pragma once
#include "gba.h"
/* The pause menu: L and R turn the pages. */
enum { PAGE_WEAPONS, PAGE_INVENTORY, PAGE_DIARY, PAGE_SETTINGS, NUM_PAGES };
enum { MISSILE, HAMMER, NUM_WEAPONS };

typedef struct { u8 page, pick; } Menu;
extern Menu menu;                         /* pick: the weapon in the box */
extern u8 show_fps;                       /* setting: frame-rate counter */

void menu_open(int weapon);
int menu_update(u32 pressed);             /* once a frame; returns 1 to close */
void menu_draw(int open);

/* Hardware sprites, in main.c. The menu uses number OBJ_MENU and up. */
#define NUM_OBJ 128
#define OBJ_MENU 33
enum { BANK_NORMAL, BANK_PAUSED, BANK_RED, BANK_DIM, BANK_GOLD };
#define FLIP_X (1 << 12)
#define FLIP_Y (1 << 13)
void put_obj(int i, int x, int y, int w, int h, int shape, int size, int tile, int prio, int palbank);
void turn_obj(int i, int bits);           /* FLIP_X, FLIP_Y, or an affine setting << 9 */
