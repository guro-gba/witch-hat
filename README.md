# Witch Hat

A 3D action platformer for the Game Boy Advance: 2D sprites in a low-poly 3D world.
The visual target is in [docs/key-art](docs/key-art).

This is an early demo: movement, lock-on and combat against one knife-throwing gnome. He
goes back to his post if you lead him too far away, and returns a few seconds after being defeated. Losing all 50 health restarts the area.

## Controls

| Button | Action |
|---|---|
| D-pad | Run in 8 directions, relative to the camera |
| L / R | Rotate the camera left / right |
| L + R | Flip the camera 180° |
| D-pad, tapped twice | Dash that way, on the ground or in the air, without falling: fast, briefly untouchable, no shooting. Costs half the mana, which refills in 10 seconds |
| B | Jump (the longer you hold, the higher she goes) |
| A | Attack with the current weapon, hold to keep going |
| Select | Lock on to the most centred enemy; press again for the next one |
| Select (hold) | Let go of the target |
| Start | Pause menu: L and R turn the pages (weapons, inventory, diary, settings), Start or B closes it |

On the weapons page, up and down move the list; the weapon in the box is the one she uses.
Inventory and diary are still empty. The settings page has a frame-rate counter.

| Weapon | Damage | Uses before a reload | |
|---|---|---|---|
| Magic Missile | 4 | 20 | Long range, hits the first enemy in its path |
| Star Hammer | 8 | 3 | Short range, hits every enemy in a cone in front of her, swinging left and right in turn |

Reloads are automatic and ammo is endless. A weapon also reloads after 3 seconds without
attacking, and every time it is swapped in. Three wooden dummies near the south-west cliffs are
there to practise on.

A river crosses the map. It can be jumped or dashed over, or crossed by the bridge on the path. Falling in costs a
quarter of her health and puts her back where she last stood; without enough health left, she dies
and the area starts over. Gnomes only cross by the bridge.

While locked on, up runs at the target, left and right circle it, and shots aim at it.
Rotating the camera with L or R also lets go.

## Build

You need `arm-none-eabi-gcc`, Python 3 with Pillow and NumPy, and the sprite packs listed in
[assets/packs/README.md](assets/packs/README.md).

    sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi
    make                         # writes witch-hat.gba

Play-test with scripted button presses in mGBA:

    sudo apt install libretro-mgba
    make test                    # screenshots go to build/screens.png

## Code

- `src/main.c`: input, movement, shots, camera, HUD. Tuning values and the weapon table are at the top.
- `src/foe.c`: enemy behaviour and thrown knives. Tuning values are at the top.
- `src/menu.c`: the pause menu and its text.
- `src/world.c`: loads the platforms around the player into fast RAM; collision and line of sight.
- `src/level.c`: platforms, path, river and enemy positions.
- `src/render.c`: the polygon renderer. It runs from fast RAM in mode 4, at 30 fps.
- `tools/convert.py`: turns the sprite packs into 15-colour GBA data.

## Performance budget

The counter shows frames per second, and below it the busiest frame of the last second as a share
of the time available. Above 100% a frame is dropped. In mGBA a normal fight peaks at about 80%,
and `make test` checks that five gnomes at once still run at 30 fps.

- A level holds up to 1024 platforms and 16 enemies, and reaches 124 units from its centre.
- The nearest 40 platforms are loaded at a time: within 56 units, or 80 for cliffs.
