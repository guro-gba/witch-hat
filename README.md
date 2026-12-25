# Witch Hat

A 3D action platformer for the Game Boy Advance: 2D sprites in a low-poly 3D world.
The visual target is in [docs/key-art](docs/key-art).

This is an early movement demo. Enemies are only scenery for now.

## Controls

| Button | Action |
|---|---|
| L | Switch between turn and lock mode (shown top right) |
| B | Jump (hold for a higher jump) |
| A | Ranged attack |
| Start | Pause |

| D-pad | Turn mode | Lock mode |
|---|---|---|
| Up | Run forward | Run away from the camera |
| Left / Right | Turn the camera | Run left / right |
| Down | Flip the camera 180° | Run toward the camera |

In lock mode the camera keeps its direction, and diagonals work.

## Build

You need `arm-none-eabi-gcc`, Python 3 with Pillow and NumPy, and the sprite packs listed in
[assets/packs/README.md](assets/packs/README.md).

    sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi
    make                         # writes witch-hat.gba

Play-test with scripted button presses in mGBA:

    sudo apt install libretro-mgba
    python3 tools/playtest.py witch-hat.gba screenshots.png

## Code

- `src/main.c`: input, movement, collision, shots, camera, HUD. Tuning values are at the top.
- `src/level.c`: platforms, path and enemy positions.
- `src/render.c`: the polygon renderer. It runs from fast RAM in mode 4, at 30 fps.
- `tools/convert.py`: turns the sprite packs into 15-colour GBA data.
