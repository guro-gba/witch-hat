# Needs arm-none-eabi-gcc, newlib, and Python 3 with Pillow and NumPy.
CROSS ?= arm-none-eabi-
CFLAGS := -mcpu=arm7tdmi -mthumb-interwork -O2 -ffreestanding -fno-strict-aliasing -Wall -Wextra -Isrc -Ibuild
OBJ := build/crt0.o build/main.o build/render.o build/level.o build/gfx.o
PACKS := $(wildcard assets/packs/*.zip)

witch-hat.gba: build/game.elf tools/gbafix.py
	$(CROSS)objcopy -O binary $< $@
	python3 tools/gbafix.py $@

build/game.elf: $(OBJ) gba.ld
	$(CROSS)gcc -mcpu=arm7tdmi -mthumb -mthumb-interwork -nostartfiles -T gba.ld -Wl,-Map,build/game.map -o $@ $(OBJ) -lgcc
	$(CROSS)size $@

build/gfx.h: tools/convert.py tools/palette.py $(PACKS)
	python3 tools/convert.py assets/packs build
build/gfx.c build/sprites.bin build/objtiles.bin: build/gfx.h ;

build/render.o: src/render.c src/game.h src/gba.h build/gfx.h
	$(CROSS)gcc $(CFLAGS) -marm -c $< -o $@
build/%.o: src/%.c src/game.h src/gba.h build/gfx.h
	$(CROSS)gcc $(CFLAGS) -mthumb -c $< -o $@
build/gfx.o: build/gfx.c
	$(CROSS)gcc $(CFLAGS) -mthumb -c $< -o $@
build/crt0.o: src/crt0.s build/gfx.h
	$(CROSS)gcc -mcpu=arm7tdmi -c $< -o $@

# Same game with the old crowd of enemies, for testing lock-on cycling.
build/many.gba: build/game.elf src/level.c
	$(CROSS)gcc $(CFLAGS) -mthumb -DMANY_ENEMIES -c src/level.c -o build/level-many.o
	$(CROSS)gcc -mcpu=arm7tdmi -mthumb -mthumb-interwork -nostartfiles -T gba.ld -o build/many.elf $(OBJ:build/level.o=build/level-many.o) -lgcc
	$(CROSS)objcopy -O binary build/many.elf $@
	python3 tools/gbafix.py $@

test: witch-hat.gba build/many.gba
	python3 tools/playtest.py witch-hat.gba build/many.gba build/screens.png

.PHONY: clean test
clean:
	rm -rf build witch-hat.gba
