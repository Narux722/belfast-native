# How it is made, and why

## The idea

**Neither the game nor Unity is made again: the original game runs on the original Unity, the one for Windows.** Ours are only the pieces that Android puts in a phone.

| Piece of the game | In Android | Here |
|---|---|---|
| Engine | `libunity.so` 2022.3.62f3 | `UnityPlayer.dll` 2022.3.62f3, from Unity's own package |
| C# | IL2CPP and HybridCLR | the same DLLs, which the OBB brings with their code, on Mono |
| Lua (47,000 scripts) | `libtolua.so` | the same bundles, and a `tolua.dll` of ours that reads their format |
| Shaders | Vulkan and GLES | the same ones, for Vulkan |
| Textures | ASTC and ETC2 | converted to BC7: a desktop card doesn't read the others |
| Scenes, prefabs, meshes, animations | bundles for Android | the same, with the number of the platform changed |
| Sound and video | CRIWARE | a library of our own |
| Live2D | Cubism Core for ARM | Cubism Core for Windows, Live2D's own |
| Touch, permissions, the store | Android | replacements of ours |

The other ways were left out for good reasons: an engine of our own would take years and never look the same; translating the ARM libraries saves nothing and has no mature tool; and there is no official client for PC.

## The pieces

```
  Azur Lane.exe ──► the launcher: prepares, opens, watches and closes
                      │
        ┌─────────────┼────────────────────────────────┐
        ▼             ▼                                ▼
   the server     build\bundles\                    game\
   Belfast, on    the whole client, converted,      AzurLane.exe and UnityPlayer.dll
   127.0.0.1      with the client pack's mods       ├─ Managed: the game's C#, patched,
        ▲             ▲                             │  and Native.dll, Sound.dll
        │             │ read from the disk          ├─ Plugins: tolua, sound, Live2D
        │             │                             ├─ PORT*.dll: registry, AppData, network
        └── tables ───┴─────────────────────────────┤  lua\: our changes to the game's Lua
                                                    └─ user\: settings, logs, pictures
```

- **`src\converter`** changes the platform and the textures of a bundle. It opens what it writes before keeping it: a broken input gives an error, never a broken bundle.
- **`src\patcher`** puts our methods in a copy of the game's DLLs. A patch is a method of ours with the original's signature, marked `[Patch]`. It keeps a fingerprint of the code each one replaces (`src\managed\fingerprints.json`): if a new version of the game changes it, the build stops and says which. It also opens the bundle of the game's scripts, by calling the game's own function from the copy of whoever installs this.
- **`src\managed`**: `Native.dll`, the platform (input, window, network, files); `Sound.dll`, the C# side of the sound; and the one the render pipeline looks for by its name.
- **`src\lua`**: changes to the game's own scripts, run in the order of their names.
- **`src\shims`**: the five `PORT*.dll`. They take the place of Windows' libraries for the registry, the folders and the network.
- **`src\audio`** and **`src\tolua`**: the sound and video, and the Lua machine.
- **`src\launcher`** and **`tools`**: putting it together, and opening it.

## Decisions

| Decision | Why |
|---|---|
| **Mono, not IL2CPP** | it runs the DLLs as they are, and methods can be replaced. IL2CPP would need a Unity project of the game, which nobody has |
| **Declared patches, no DLLs edited by hand** | what is changed can be read in the code, and a new version that breaks one doesn't go unnoticed |
| **Vulkan and nothing else** | the bundles have no shaders for Direct3D |
| **The game's own settings, out of its APK** | color space, layers, physics and lights stay the same as in a phone |
| **Convert once, not at each load** | the Windows player doesn't open ASTC, and doing it while playing would be slow. The whole client takes hours once; after that, only what changes |
| **BC7 for the big textures, uncompressed for the small icons** | BC7 takes the same memory and loses very little; small icons load faster uncompressed. Unity opens by itself every BC7 texture with a side that isn't a multiple of 4, for a limit of Direct3D that Vulkan doesn't have: two bytes changed in a copy of `UnityPlayer.dll` avoid it (`tools\game.py`) |
| **Everything in its folder** | the registry and AppData are led to `game\user`. Nothing is installed, and uninstalling is deleting |
| **The root comes from where each file is** | nothing is looked for above the installation's folder. With two installations in a PC, looking upwards can find the other one. Only the server can be another folder, and only by its whole path; `tools\paths.py` and `Server.cs` follow the same rule |
| **The converted bundles are known by what they came from** | size and time of each source, in a manifest with paths that begin at the installation's folder: it can be moved without converting anything again |

## The network

The name of Windows' network library is changed to `PORTW2.dll` in the copies of `UnityPlayer.dll` and of Mono. Everything the process does with the network goes through it, and it refuses at once whatever isn't `127.0.0.1`, without asking for the name. It isn't a hook that may or may not take: Windows doesn't load a program that is missing a library, so without ours the game doesn't open. `10.0.2.2`, the address the server gives to emulators, becomes `127.0.0.1` there.

`checks\network_gate.py` proves it without opening the game, and `checks\connections.py` watches it while it is open.

## The server, and only its own

The launcher opens one server, asks it and closes it: the one in `server\`, or the one of another folder that the person wrote in the options (`server=`), as somebody who already plays with an emulator does. It never looks for one by itself. A PC can have more than one, each with somebody's progress, on the same port. So, before each thing it does:

- the program that has the port has to be the `bin\belfast.exe` of that folder, by the real path Windows gives, past any link. If Windows doesn't say, it isn't;
- the server's program, its data and its save have to be together, and not links to a third place, and the save can't be the same file as another one. The folder has to be on a disk of this PC: SQLite doesn't hold a save written through the network;
- the server is opened with its save written in the order, and without the `BELFAST_` variables the PC may have for another one;
- it is closed only if nobody else is playing on it and it is the same process this launcher opened (its number and the time it was created), held meanwhile so that Windows can't give the number to another, and only if nothing else hears its console.

When something doesn't match it does nothing, and says what it found. `checks\test_launcher.py` puts another installation in its way in every manner we thought of.

## What is taken from the server

| What | How |
|---|---|
| The mods and the art of the rotation | from the client pack's folder, converted by the launcher before opening. The server serves the same files to an Android client |
| The server's changes to the game's tables | the game asks for them when it starts, checks their md5, and looks again each time it connects: if they changed, it offers to open again |
| The version of the game | the launcher compares the one the server pins with the converted one, and doesn't open if they differ |

There is nothing special in the server for this client.

## What a new version of the game takes

| What changes | What has to be done |
|---|---|
| The rotation, the mods | nothing: the launcher converts what changed |
| The contents (9.4.88 → 9.4.89) | its number in `tools\versions.py`, the new sums, compiling against the new DLLs, looking at each patch whose original changed; then a release |
| The APK, with the same Unity | the same, and the APK and OBB in `tools\versions.py` |
| The version of Unity | the player of that version, and testing everything again |
