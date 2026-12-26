# Needs arm-none-eabi-gcc, newlib, and Python 3 with Pillow and NumPy.
CROSS ?= arm-none-eabi-
CFLAGS := -mcpu=arm7tdmi -mthumb-interwork -O2 -ffreestanding -fno-strict-aliasing -Wall -Wextra -Isrc -Ibuild
OBJ := build/crt0.o build/main.o build/menu.o build/world.o build/foe.o build/render.o build/level.o build/gfx.o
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

build/render.o build/world.o: build/%.o: src/%.c src/game.h src/foe.h src/menu.h src/gba.h build/gfx.h
	$(CROSS)gcc $(CFLAGS) -marm -c $< -o $@
build/%.o: src/%.c src/game.h src/foe.h src/menu.h src/gba.h build/gfx.h
	$(CROSS)gcc $(CFLAGS) -mthumb -c $< -o $@
build/gfx.o: build/gfx.c
	$(CROSS)gcc $(CFLAGS) -mthumb -c $< -o $@
build/crt0.o: src/crt0.s build/gfx.h
	$(CROSS)gcc -mcpu=arm7tdmi -c $< -o $@

# Test variants: one gnome that stands still; the old crowd of enemies, also standing still;
# a fight with five gnomes; a much bigger level; and the normal one without its river.
TESTS := build/passive.gba build/many.gba build/crowd.gba build/big.gba build/dry.gba
build/passive.gba: VARIANT = -DPASSIVE
build/many.gba: VARIANT = -DPASSIVE -DMANY_ENEMIES
build/crowd.gba: VARIANT = -DCROWD
build/big.gba: VARIANT = -DBIG_LEVEL
build/dry.gba: VARIANT = -DNO_RIVER
$(TESTS): build/game.elf src/level.c
	$(CROSS)gcc $(CFLAGS) -mthumb $(VARIANT) -c src/level.c -o $(@:.gba=-level.o)
	$(CROSS)gcc -mcpu=arm7tdmi -mthumb -mthumb-interwork -nostartfiles -T gba.ld -o $(@:.gba=.elf) $(OBJ:build/level.o=$(@:.gba=-level.o)) -lgcc
	$(CROSS)objcopy -O binary $(@:.gba=.elf) $@
	python3 tools/gbafix.py $@

test: witch-hat.gba $(TESTS)
	python3 tools/playtest.py witch-hat.gba $(TESTS) build/screens.png

.PHONY: clean test
clean:
	rm -rf build witch-hat.gba
