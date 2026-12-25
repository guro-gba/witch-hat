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
| D-pad, tapped twice | Dash that way: fast, briefly untouchable, no shooting. Costs half the mana, which refills in 10 seconds |
| B | Jump (the longer you hold, the higher she goes) |
| A | Fire, hold to keep firing (20 rounds, then an automatic reload; ammo is endless) |
| Select | Lock on to the most centred enemy; press again for the next one |
| Select (hold) | Let go of the target |
| Start | Pause |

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
- `src/world.c`: collision and line of sight, shared by the player and enemies.
- `src/level.c`: platforms, path and enemy positions.
- `src/render.c`: the polygon renderer. It runs from fast RAM in mode 4, at 30 fps.
- `tools/convert.py`: turns the sprite packs into 15-colour GBA data.
