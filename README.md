# Doorknob DS (beta)

Doorknob DS is a fan-made, dual-screen version of MOTHER 3 for Android handhelds, made for the AYN Thor. The game plays on the top screen, while the bottom screen shows maps, your party and your items. It also has an optional rhythm combo guide and clearer music that stays true to the original.

**The game is not included.** You build the app on your own Windows PC from your own copy of the game. Please don't share the app you build, because it contains code made from your game file.

This is an early beta, so expect bugs, save in the game often and export your save.

## Download

Get `DoorknobDS-Beta-Kit.zip` from [Releases](https://github.com/FlairfulHQ/Doorknob-DS/releases).

## What you need

- A PC with 64-bit Windows 10 or 11, an internet connection and 1.5 GB of free space while it works
- Your own MOTHER 3 ROM. It can be the English fan translation v1.3, or another translation with its patch already applied. Other translations are experimental.
- Your own GBA BIOS (`gba_bios.bin`)
- An Android handheld. With one screen, the second screen opens from a small tab at the top edge.

## Install

1. Unzip the kit to a folder that is not in OneDrive, such as `C:\DoorknobDS-Kit`.
2. Double-click `Build Doorknob DS.bat` and choose your ROM and BIOS when it asks.
3. Type `1` if this is your first app, then accept Google's license for the compiler by typing `y`. It downloads about 75 MB. Then leave it running.
4. Copy `DoorknobDS.apk` to your handheld and open it. Android will ask you to allow installing apps from that source.
5. Copy your ROM and BIOS to the handheld too. The app asks for them on first start.

**Keep `signing-key.keystore`** from the kit's folder. The next version needs it. Without it, you would have to remove the app to update, and that deletes its saves.

`START HERE.txt` in the kit has more detail.

## Report a problem

Open an [issue](https://github.com/FlairfulHQ/Doorknob-DS/issues) and say which handheld you have, where in the game it happened, and what happened.

- **The build stopped:** start it again first, because it continues where it can. If it stops again, add `problem-report.txt` from the kit's folder.
- **A problem while playing:** go back to the app's first page, press **Copy diagnostics** and paste the text.

Issues are public, so look through the text for anything private before you post it. Never attach a ROM, a BIOS, the app you built or your signing key.

## Credits and licenses

Made by FlairfulHQ with Claude. Doorknob DS is a fork of [Mother3Recomp](https://github.com/josiahg2502-glitch/Mother3Recomp) by Josiah and contributors, with its Android port by YlPorts. It runs on [gbarecomp](https://github.com/mstan/gbarecomp) by Matthew Stanley. See the [full credits](licenses/CREDITS.txt) and [what is in the kit, and under which license](licenses/THIRD-PARTY.txt).

Doorknob DS is free and noncommercial, under the [PolyForm Noncommercial License 1.0.0](LICENSE). Other parts have their own licenses, in the [licenses](licenses) folder.

For programmers: the code of the second screen is in [second-screen](second-screen), for use in other noncommercial projects. [Its license](second-screen/LICENSE) covers that folder only.

Not affiliated with or endorsed by Nintendo or anyone else who made MOTHER 3.
