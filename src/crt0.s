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

@ void fill_spans(u16 *row, Spans *s): one flat-coloured stretch of a polygon.
@ Spans = { s32 left, left_step, right, right_step (all 16.16); int rows; u32 colour x4 }
    .global fill_spans
fill_spans:
    push {r4-r11, lr}
    ldmia r1, {r1-r6}           @ left, step, right, step, rows, colour
    mov r7, r6
    mov r8, r6
    mov r9, r6
1:  movs lr, r1, asr #16
    movmi lr, #0                @ clamp to the screen
    mov r11, r3, asr #16
    cmp r11, #240
    movgt r11, #240
    add r1, r1, r2
    add r3, r3, r4
    cmp lr, r11
    bge 9f
    add r10, r0, lr
    add r11, r0, r11
    tst r10, #1                 @ VRAM takes no byte writes: merge odd ends
    beq 2f
    ldrb r12, [r10, #-1]
    orr r12, r12, r6, lsl #8
    strh r12, [r10, #-1]
    add r10, r10, #1
2:  tst r11, #1
    beq 3f
    ldrb r12, [r11], #-1
    and lr, r6, #255
    orr r12, lr, r12, lsl #8
    strh r12, [r11]
3:  cmp r10, r11
    bhs 9f
    tst r10, #2
    strneh r6, [r10], #2
    sub r11, r11, r10
    subs r11, r11, #32
    blt 5f
4:  stmia r10!, {r6-r9}
    stmia r10!, {r6-r9}
    subs r11, r11, #32
    bge 4b
5:  movs r12, r11, lsl #28       @ carry = 16 left, negative = 8 left
    stmcsia r10!, {r6-r9}
    stmmiia r10!, {r6, r7}
    movs r12, r11, lsl #30       @ carry = 4 left, negative = 2 left
    strcs r6, [r10], #4
    strmih r6, [r10]
9:  add r0, r0, #240
    subs r5, r5, #1
    bgt 1b
    pop {r4-r11, lr}
    bx lr

    .section .rodata
    .global sprite_data, obj_tiles, obj_tiles_end
    .balign 4
sprite_data: .incbin "build/sprites.bin"
    .balign 4
obj_tiles: .incbin "build/objtiles.bin"
obj_tiles_end:
