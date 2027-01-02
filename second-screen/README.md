# Doorknob DS second screen

The code behind the bottom screen of Doorknob DS, for use in other free projects. It reads a running
copy of MOTHER 3 (English v1.3 fan translation) and draws a 320x240 touch screen: party, map, items, equipment and a
guide for the rhythm combos.

This is code for programmers, not the game and not an app. To play, go to the
[main page](https://github.com/FlairfulHQ/Doorknob-DS).

**No game is included.** Names, letters, maps and pictures are read from the player's own ROM while it runs.
Please do not ask for or share ROMs or BIOS files, or finished apps that contain the game.

## Using it
Plain C99 with only the standard library, no heap and no threads. Your emulator or port supplies:
- a function that reads the game's memory (`m3ds_read_fn` in `m3ds_core.h`),
- one call per game frame, at vblank,
- a place to show 320x240 RGB565 pixels, and the touches on it.

[examples/minimal.c](examples/minimal.c) shows the calls in order. Each header explains its part.

| Files | What they do |
| --- | --- |
| `m3ds_core`, `m3ds_map`, `m3ds_story` | Follow the game: party, story progress, scenes |
| `m3ds_view` | Draws the screen and handles touch |
| `m3ds_items`, `m3ds_sign`, `m3ds_sprite`, `m3ds_town` | Read item data, pictures and town maps from the ROM |
| `m3ds_rhythm`, `m3ds_adjust`, `m3ds_timing`, `m3ds_record` | Combo guide, its calibration, and recordings for testing |
| `m3ds_actions`, `m3ds_battle`, `m3ds_sound` | Optional: manage items from the screen |

Everything only reads the game, except `m3ds_actions` and `m3ds_sound`, which write to its memory, `m3ds_timing`,
which changes when a combo press is judged if you connect it, and `m3ds_battle`, which presses buttons. Leave them
unconnected if you do not need them. Back up the save before you try `m3ds_actions`.

## Tests
They use made-up memory and need no game. In this folder:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build --output-on-failure

## License
[PolyForm Noncommercial 1.0.0](LICENSE), for the files in this folder only. You may use, change and share this code for noncommercial purposes. Keep the license
and its `Required Notice` line with it. It comes as is, without any warranty. Your project is your own responsibility.

Made by FlairfulHQ with Claude; most of the code was written by Claude, an AI. The places in the game's memory come from public
research: the [mother3 decompilation](https://github.com/Kurausukun/mother3) and [Data Crystal](https://datacrystal.tcrf.net).
No code was copied from them.

This is an unofficial fan project, not affiliated with or endorsed by Nintendo or the makers of the fan translation.
