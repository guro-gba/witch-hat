#pragma once
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32;
typedef volatile u16 vu16; typedef volatile u32 vu32;

#define REG16(a) (*(vu16 *)(0x04000000 + (a)))
#define REG32(a) (*(vu32 *)(0x04000000 + (a)))
#define DISPCNT REG16(0x000)
#define DISPSTAT REG16(0x004)
#define VCOUNT REG16(0x006)
#define BG2CNT REG16(0x00C)
#define BLDCNT REG16(0x050)
#define BLDY REG16(0x054)
#define DMA0SAD REG32(0x0B0)
#define DMA0DAD REG32(0x0B4)
#define DMA0CNT REG32(0x0B8)
#define DMA3SAD REG32(0x0D4)
#define DMA3DAD REG32(0x0D8)
#define DMA3CNT REG32(0x0DC)
#define TM3COUNT REG16(0x10C)
#define TM3CNT REG16(0x10E)
#define KEYINPUT REG16(0x130)
#define IE REG16(0x200)
#define IF REG16(0x202)
#define IME REG16(0x208)
#define BIOS_IF (*(vu16 *)0x03007FF8)
#define IRQ_VECTOR (*(void (*volatile *)(void))0x03007FFC)
#define BG_PAL ((vu16 *)0x05000000)
#define OBJ_PAL ((vu16 *)0x05000200)
#define OAM ((vu16 *)0x07000000)

enum { KEY_A = 1, KEY_B = 2, KEY_SELECT = 4, KEY_START = 8, KEY_RIGHT = 16, KEY_LEFT = 32,
       KEY_UP = 64, KEY_DOWN = 128, KEY_R = 256, KEY_L = 512 };

#define IWRAM_CODE __attribute__((section(".iwram"), target("arm"), noinline))
#define ROM_CODE __attribute__((section(".rom_code"), target("thumb"), noinline))   /* for set-up work in files that run from IWRAM */
#define EWRAM_BSS __attribute__((section(".ewram")))
