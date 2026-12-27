# HudKit

Move and resize your HUD in **Minecraft Bedrock Edition on Android**. HudKit is a native mod for [LeviLauncher](https://github.com/LiteLDev/LeviLauncher-Android).

- Drag your hearts, hunger, XP bar and hotbar anywhere on the screen, and make them bigger or smaller
- Edit right on the screen while you play, with free placement or a grid
- The hotbar moves in one piece and every slot still works
- Optional: a finger on attack, interact, jump or sneak no longer turns the camera

Supports Minecraft **1.26.70.3** and **1.26.71.1** on arm64. It is tested on a tablet with 1.26.71.1, and not yet on 1.26.70.3. On any other game build it switches itself off.

The code for a classic D-pad is included, but it is unfinished and not in the menu.

## Install

1. Download HudKit from [projects.1mayer.com/minecraft/hudkit](https://projects.1mayer.com/minecraft/hudkit).
2. Import the file in LeviLauncher's mod manager and turn it on.

## Build

You need Android NDK r28c, CMake, Ninja and Python 3.

```sh
git clone --recursive https://github.com/M-yer/HudKit.git
cd HudKit
NDK=/path/to/android-ndk-r28c bash scripts/build.sh
```

The `.levipack` is written to `release/`. The first build downloads the preloader's CMake dependencies.

`bash scripts/test.sh` runs the tests on your computer, with no phone or NDK.

## Code

| File | What it does |
|---|---|
| `src/main.cpp` | Loading, settings and the mod menu |
| `src/editor.cpp` | The on-screen editor |
| `src/hud_core.hpp` | Layout maths and saved positions, no game code |
| `src/hud_hooks.cpp` | Hooks into the game's HUD and touch input |
| `src/game.hpp` | Byte signatures and offsets for the game |
| `tools/make_icon.py` | Draws the icon |
| `tools/sigscan.py` | Checks that every signature matches once in your own copy of `libminecraftpe.so` |

## Credits

- [preloader-android](https://github.com/LiteLDev/preloader-android) by LiteLDev: the mod loader API, included as a submodule and not covered by this repository's licence.
- [Monocraft](https://github.com/IdreesInc/Monocraft) by Idrees Hassan: the editor font, embedded in `src/font.hpp` under the [SIL Open Font License 1.1](art/OFL-Monocraft.txt).

## Licence

HudKit is licensed under the [GNU General Public License v3.0](LICENSE). You may use, change and share it, but anything you share that includes its code must also be GPL-3.0 with full source.

Not affiliated with Mojang, Microsoft or LiteLDev.
