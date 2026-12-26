ENTRY(_start)
MEMORY {
  rom   (rx)  : ORIGIN = 0x08000000, LENGTH = 32M
  iwram (rwx) : ORIGIN = 0x03000000, LENGTH = 0x7800   /* the rest is stack */
  ewram (rw)  : ORIGIN = 0x02000000, LENGTH = 256K
}
SECTIONS {
  .header : { KEEP(*(.crt0)) . = ALIGN(4); } > rom
  .iwram : {
    __iwram_start = .;
    *(.iwram .iwram.*)
    *render.o(.text .text.*)
    *world.o(.text .text.*)
    . = ALIGN(4);
    *(.data .data.*)
    . = ALIGN(4);
    __iwram_end = .;
  } > iwram AT > rom
  __iwram_lma = LOADADDR(.iwram);
  .text : { *(.text .text.*) *(.rom_code) *(.rodata .rodata.*) *(.glue*) . = ALIGN(4); } > rom
  .bss (NOLOAD) : { __bss_start = .; *(.bss .bss.*) *(COMMON) . = ALIGN(4); __bss_end = .; } > iwram
  .ewram (NOLOAD) : { *(.ewram.first) *(.ewram) . = ALIGN(4); __ewram_end = .; } > ewram
  /DISCARD/ : { *(.ARM.*) *(.comment) *(.init_array*) *(.fini_array*) }
}
