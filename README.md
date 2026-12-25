# Witch Hat

A 3D action platformer for the Game Boy Advance: 2D sprites in a low-poly 3D world.
The visual target is in [docs/key-art](docs/key-art).

This is an early demo: movement, lock-on and basic combat against one gnome that does not
move or fight back. It returns a few seconds after being defeated.

## Controls

| Button | Action |
|---|---|
| D-pad | Run in 8 directions, relative to the camera |
| L / R | Rotate the camera left / right |
| L + R | Flip the camera 180° |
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

- `src/main.c`: input, movement, collision, shots, camera, HUD. Tuning values and the weapon table are at the top.
- `src/level.c`: platforms, path and enemy positions.
- `src/render.c`: the polygon renderer. It runs from fast RAM in mode 4, at 30 fps.
- `tools/convert.py`: turns the sprite packs into 15-colour GBA data.
