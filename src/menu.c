#include "menu.h"
#include "gfx.h"

#define ROW 22                    /* pixels between weapon names */
#define BOX_X 84                  /* the box: 112 x 24, around whatever is at BOX_Y */
#define BOX_W 112
#define BOX_Y 82

Menu menu;
u8 show_fps;
static const char *const pages[NUM_PAGES] = { "WEAPONS", "INVENTORY", "DIARY", "SETTINGS" };
static const char *const weapon_names[NUM_WEAPONS] = { "MAGIC MISSILE", "STAR HAMMER" };
static s32 scroll;                /* list position, 256 = one name; runs after menu.pick */
static u8 used, next;             /* sprites */

/* ---- text: one sprite per character, 6 pixels apart */
static int glyph(char c) {
    static const char signs[] = FONT_SIGNS;       /* follow A-Z and 0-9 */
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= '0' && c <= '9') return c - '0' + 26;
    for (int i = 0; signs[i]; i++) if (signs[i] == c) return 36 + i;
    return -1;
}
static int width(const char *s) { int n = 0; while (s[n]) n++; return n * 6 - 1; }
static void print(int x, int y, const char *s, int bank) {      /* x, y: top left of the letters */
    for (; *s; s++, x += 6) {
        int g = glyph(*s);
        if (g >= 0 && next < NUM_OBJ) put_obj(next++, x - 1, y - 1, 8, 16, 2, 0, OBJ_FONT + g * 2, 0, bank);
    }
}
static void print_mid(int x, int y, const char *s, int bank) { print(x - width(s) / 2, y, s, bank); }

static void box(int x, int y, int w) {             /* 24 high; w: 16 + a multiple of 32 */
    for (int k = 0; k < 4; k++) {                  /* corners */
        put_obj(next, k & 1 ? x + w - 8 : x, k & 2 ? y + 16 : y, 8, 8, 0, 0, OBJ_BOX_CORNER, 0, 0);
        turn_obj(next++, (k & 1 ? FLIP_X : 0) | (k & 2 ? FLIP_Y : 0));
    }
    for (int k = 0; k < 2; k++) {
        put_obj(next, k ? x + w - 8 : x, y + 8, 8, 8, 0, 0, OBJ_BOX_SIDE, 0, 0);
        turn_obj(next++, k ? FLIP_X : 0);
        for (int i = x + 8; i < x + w - 8; i += 32) {
            put_obj(next, i, k ? y + 16 : y, 32, 8, 1, 1, OBJ_BOX_EDGE, 0, 0);
            turn_obj(next++, k ? FLIP_Y : 0);
        }
    }
}

/* ---- pages */
static void draw_weapons(void) {
    box(BOX_X, BOX_Y - 12, BOX_W);
    put_obj(next, BOX_X - 42, BOX_Y - 17, 32, 32, 0, 1, OBJ_ICON0 + menu.pick * 4, 0, 0);
    turn_obj(next++, 1 << 9);                      /* twice the size */
    for (int i = 0; i < NUM_WEAPONS; i++) {
        int off = ((i * 256 - scroll) * ROW) >> 8;
        if (off > -ROW * 5 / 2 && off < ROW * 5 / 2)
            print_mid(BOX_X + BOX_W / 2, BOX_Y - 4 + off, weapon_names[i], off > -ROW / 2 && off < ROW / 2 ? BANK_NORMAL : BANK_DIM);
    }
}
static void draw_settings(void) {
    print(48, 60, "FPS COUNTER", BANK_NORMAL);
    print(150, 60, "<", BANK_GOLD);
    print_mid(171, 60, show_fps ? "ON" : "OFF", show_fps ? BANK_GOLD : BANK_DIM);
    print(186, 60, ">", BANK_GOLD);
}

void menu_open(int weapon) { menu.page = PAGE_WEAPONS; menu.pick = weapon; scroll = weapon * 256; }

int menu_update(u32 pressed) {
    int turn = !!(pressed & KEY_R) - !!(pressed & KEY_L), move = !!(pressed & KEY_DOWN) - !!(pressed & KEY_UP);
    if (pressed & (KEY_START | KEY_B)) return 1;
    menu.page = (menu.page + NUM_PAGES + turn) % NUM_PAGES;
    if (turn) return 0;
    if (menu.page == PAGE_WEAPONS) {
        if (pressed & KEY_A) return 1;
        menu.pick = (menu.pick + NUM_WEAPONS + move) % NUM_WEAPONS;
    }
    if (menu.page == PAGE_SETTINGS && pressed & (KEY_A | KEY_LEFT | KEY_RIGHT)) show_fps ^= 1;
    s32 d = menu.pick * 256 - scroll;
    scroll += d / 3 + (d > 0) - (d < 0);
    return 0;
}

void menu_draw(int open) {
    next = OBJ_MENU;
    if (open) {
        print(58, 14, "L", BANK_GOLD); print(66, 14, "<", BANK_GOLD);
        print_mid(120, 14, pages[menu.page], BANK_NORMAL);
        print(169, 14, ">", BANK_GOLD); print(177, 14, "R", BANK_GOLD);
        for (int i = 0; i < NUM_PAGES; i++) print(100 + i * 12, 27, "*", i == menu.page ? BANK_GOLD : BANK_DIM);
        if (menu.page == PAGE_WEAPONS) draw_weapons();
        if (menu.page == PAGE_SETTINGS) draw_settings();
    }
    int end = next;
    for (; next < used; next++) put_obj(next, 240, 0, 8, 8, 0, 0, 0, 0, 0);
    used = end;
}
