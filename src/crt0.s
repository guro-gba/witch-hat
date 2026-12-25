    .section .crt0, "ax"
    .arm
    .global _start
_start:
    b reset
    .space 188                  @ header, filled in by tools/gbafix.py
reset:
    mov r0, #0x12               @ IRQ stack
    msr cpsr_c, r0
    ldr sp, =0x03007fa0
    mov r0, #0x1f               @ system stack
    msr cpsr_c, r0
    ldr sp, =0x03007f00
    ldr r0, =0x04000204         @ fast cartridge access, prefetch on
    ldr r1, =0x4317
    strh r1, [r0]
    ldr r0, =__iwram_lma
    ldr r1, =__iwram_start
    ldr r2, =__iwram_end
1:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 1b
    mov r3, #0
    ldr r1, =__bss_start
    ldr r2, =__bss_end
2:  cmp r1, r2
    strlo r3, [r1], #4
    blo 2b
    mov r1, #0x02000000
    ldr r2, =__ewram_end
3:  cmp r1, r2
    strlo r3, [r1], #4
    blo 3b
    ldr r0, =main
    mov lr, pc
    bx r0
4:  b 4b
    .pool

    .section .iwram, "ax"
    .arm
    .global fill_words
fill_words:                     @ r0 dst, r1 value, r2 bytes (multiple of 32)
    push {r4-r9}
    mov r3, r1
    mov r4, r1
    mov r5, r1
    mov r6, r1
    mov r7, r1
    mov r8, r1
    mov r9, r1
1:  stmia r0!, {r1, r3-r9}
    subs r2, r2, #32
    bgt 1b
    pop {r4-r9}
    bx lr

    .section .rodata
    .global sprite_data, obj_tiles, obj_tiles_end
    .balign 4
sprite_data: .incbin "build/sprites.bin"
    .balign 4
obj_tiles: .incbin "build/objtiles.bin"
obj_tiles_end:
