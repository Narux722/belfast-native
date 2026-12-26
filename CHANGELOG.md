# Changelog

## v2026.12.0 (2026-12-26)

The first version. For the game 9.4.3 (EN) with its files 9.4.88.

- **The game opens in Windows on its own**, without an emulator: battles, events, the island, the rooms, Operation Siren and the mini-games, with sound and video.
- **`setup`** puts it together on your PC, from the game's own files and the packages of Unity and Live2D that you download: it downloads the rest of the game, converts it, builds it and checks it. It can be stopped and gone on with.
- **It plays on a server of its own or on the one you already have**, with its save: `setup --server <folder>`. An open one is used and left open.
- **`Azur Lane.exe`** opens that server and no other, brings the game up to date with its rotation and opens it.
- **Mouse, keyboard and Xbox controller**, with keys that can be changed, and a page of graphics settings.
- **Smoother than on an emulator** on the same PC: a heavy battle at x8 holds 60 frames a second where the emulator gave 48, and going back to the main screen takes a fifth of the time.
- **The game can only reach this PC**, and keeps to its folder: nothing of its own in the registry or in AppData.
