# Belfast Native

**[Azur Lane](https://en.wikipedia.org/wiki/Azur_Lane) (EN) as a Windows program: no emulator, for one player, on your own server.**

You double-click `Azur Lane.exe` and the game opens in a window. It is the game's own client, not a remake: its code, its art, its voices and its scripts, running on Unity's Windows player instead of on Android. It plays on [Belfast Chronicle](https://github.com/Narux722/belfast-chronicle), a private server for one player that runs in the same PC, with the events of the English server from 2018 to today. **If you already play on it with an emulator, it is the same server and the same save**: there is no need for another one.

It can't be used to play on the official servers, and it doesn't try to: the game isn't able to reach the internet at all.

## Contents

- [What you need](#what-you-need)
- [What it doesn't bring](#what-it-doesnt-bring)
- [Installing](#installing)
- [What it adds for a PC](#what-it-adds-for-a-pc)
- [How it runs, next to an emulator](#how-it-runs-next-to-an-emulator)
- [What leaves your PC](#what-leaves-your-pc)
- [How it works](#how-it-works)
- [How far it was tested](#how-far-it-was-tested)
- [What is missing](#what-is-missing)
- [License and acknowledgements](#license-and-acknowledgements)

## What you need

- Windows 10 or 11, 64-bit; a graphics card with Vulkan; a processor with AVX2 (almost any since 2015).
- **105 GB** free on an NTFS disk, and about 42 GB of downloads, once. After that it plays without internet.
- The game **9.4.3** for Android: its APK and its OBB, from an emulator or from a site that archives them. This release is for that version, with its files 9.4.88.
- Nothing installed: not Python, not .NET, not Unity, not an emulator (though one is a handy way to get the APK).

## What it doesn't bring

**Not one file of the game, of Unity or of Live2D is here**, and none will be. Each one comes from its owner, to your PC, and is put together there:

| What | Where it comes from |
|---|---|
| The game | its APK and OBB, which you bring, and the game's own official file servers |
| Unity's Windows player | Unity |
| Live2D's library | Live2D |
| The server and its events | [Belfast Chronicle](https://github.com/Narux722/belfast-chronicle) and its [client pack](https://github.com/Narux722/belfast-client-pack) |
| Everything else | here |

You download Unity's and Live2D's yourself, after reading their terms; no program of this project does it for you. And please don't share your finished folder: it has the game inside.

## Installing

**[INSTALL.md](INSTALL.md)**, step by step, from a PC with nothing to the main screen. In short:

1. Unpack the [release](https://github.com/Narux722/belfast-native/releases) in `C:\AzurLane`.
2. Put there the game's APK and OBB, and the two packages of Unity and Live2D; and the server, or say where you already have it.
3. `.\setup`, which downloads the rest of the game, converts it and builds it. With a good connection it is about two hours, nearly all of it waiting, and it can be stopped and gone on with.
4. Double-click `Azur Lane.exe`.

This page and the releases beside it are the only place this comes from. If you got it anywhere else, or paid for it, it isn't ours.

## What it adds for a PC

The game is the same one. What a phone gives it, here comes from the PC:

- **Keyboard and controller**: battles, the island, the rooms, the maps and the mini-games with keys, which you can change; the mouse is a finger, with the wheel to scroll and to pinch.
- **The window**: any size, full screen with F11, and it remembers where it was.
- **Graphics settings**: frame limit (30, 60, 144…), the scale of the 3D, shadows and the rest, in a page of the game's own Settings.
- **Escape** goes back, always the thing on top and nothing else.
- **One folder**: its settings, pictures and logs are in `game\user`. It installs nothing, and leaves nothing of its own in the registry or in AppData.
- A few faults of the original client fixed: chats that froze a room, mini-games that stayed loading, a leak of memory each time the secretary changed.

What you can win, spend or wait for is the server's business, and this doesn't touch it.

## How it runs, next to an emulator

It is smoother, and most of all where an emulator suffers: heavy battles, and going from one screen to another. Measured on the same PC, one after the other, with the same save and the same server, at 1600 × 900 and with the limit at 60 frames a second. The emulator is MuMu Player with Android 15; the middle one of three rounds:

| | Emulator | Here |
|---|---|---|
| **A heavy battle at x8**, once loaded: frames a second | 48 | **60, the limit** |
| ... the worst second of the three rounds | 26 | **53** |
| ... 40 seconds from its loading: time stuck, in frames of more than 40 ms | 3.9 s | **0.3 s** |
| ... the longest frame | 600 ms | **178 ms** |
| **Opening seven screens** (dock, gear, missions, construction, events, technology, maps): until they show up | 650 ms | **296 ms** |
| ... until their last picture is there | 1,684 ms | **572 ms** |
| **Going back to the main screen** from each of them: time stuck | 2,667 ms | **513 ms** |

On the emulator the battle was still getting stuck at the end of the 40 seconds; here, every second of it had 53 frames or more. The times of the screens are the seven added up. One got worse: construction is stuck for 104 ms when it opens, where it was 67. The battles themselves don't change: an Extreme Challenge on Hard, fought whole with the same fleet, took 6:35 there and from 5:51 to 6:10 here.

## What leaves your PC

Exactly this:

| When | What | To whom |
|---|---|---|
| **Installing** | the request for each file of the game (`setup client`): your internet address and which files, with no account and no identifier | the game's official file server, `blhxusstatic.yo-star.com` |
| **Installing** | the downloads you make by hand | Unity, Live2D, GitHub |
| **Playing: the game** | **nothing**. Every connection of the program goes through a library of ours that only lets through this PC, `127.0.0.1`; the rest is refused before it goes out, without even asking for the name. Unity's statistics are turned off too, and its crash reports have no way out | nobody |
| **Playing: the server** | now and then, a request for a list or a picture of the game it doesn't have saved | the same official file server. It never contacts the game's own servers: not to sign in, not to play |
| **If the game crashes** | Windows may send its own report, as with any program. That is Windows' setting, not ours | Microsoft |

There is no account, no telemetry and no update check in any program of this project. The game can also be played with the internet unplugged. To see it for yourself: [`checks/network_gate.py`](checks/network_gate.py) tries the door, and [`checks/connections.py`](checks/connections.py) watches the game's connections while you play.

## How it works

The game is made with Unity. Its C# and its Lua don't care which system they run on; what is tied to Android is around them. So nothing is emulated: each of those pieces has another one here.

| In Android | Here |
|---|---|
| Unity's engine for Android | the same version of Unity's engine for Windows |
| the game's C# | the same files, with a few methods replaced when the game is built, each one declared in our code |
| the library that runs the game's Lua | a Windows one, compiled from its public source, which reads the game's own format |
| textures in formats only phones read (ASTC, ETC2) | the same ones in BC7, converted once by a converter of ours |
| the sound and the video | a library of our own |
| touch, permissions, the store | mouse, keyboard, controller, and nothing |

[docs/DESIGN.md](docs/DESIGN.md) tells how each part works and why it was made that way; [docs/DEVELOPING.md](docs/DEVELOPING.md), how to build it. The same sources give the same programs, byte for byte, so anybody can check that a release is what it says.

## How far it was tested

On **one PC**, over a few days, nearly all of it by programs that play it and compare what they see:

- 633 screens of all the periods of events, against the same ones in the emulator: no difference that comes from the port.
- Every kind of battle, 34 mini-games to their prize, the eleven rooms of Private Quarters, the island and Operation Siren, at 60 frames a second.
- Sessions of an hour, cuts of the server in the middle of a battle, the PC going to sleep, crashes on purpose.
- The whole client converted, and every file opened again to check it.
- By a person: the sound, a whole period of events, from its maps to its shops, with META bosses and Extreme Challenges, and a walk around the island. Not yet by a person: the rooms of Private Quarters and the dorm.

**No other PC has been tried yet**, and that is the most useful thing you can do: if it doesn't open or something looks wrong, an [issue](https://github.com/Narux722/belfast-native/issues) with your graphics card and `game\log.txt` helps everybody.

## What is missing

- Only the English client, and only the version above. A new version of the game needs a new release.
- Controllers other than Xbox's (or compatible), and augmented reality.
- The game and an emulator can use the same server, but not with the same commander at the same time: the last one in takes the other one out.
- The programs have no paid signature, so Windows or an antivirus may ask before opening them.

## License and acknowledgements

GNU General Public License v3.0, the one of Belfast, with an [additional permission](LICENSE.exception) to link with Unity, Live2D Cubism Core and the game's own libraries. See [LICENSE](LICENSE). The free pieces of others that are inside keep theirs: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

Thanks to [catgirl-systems/belfast](https://github.com/catgirl-systems/belfast), the original server; to the authors of [LuaJIT](https://luajit.org), [tolua_runtime](https://github.com/topameng/tolua_runtime), [bc7e](https://github.com/BinomialLLC/bc7e), [LZ4](https://github.com/lz4/lz4), [texture2ddecoder](https://github.com/K0lb3/texture2ddecoder), [vgmstream](https://github.com/vgmstream/vgmstream), [miniaudio](https://miniaud.io), [pl_mpeg](https://github.com/phoboslab/pl_mpeg), [Mono](https://www.mono-project.com) and [Mono.Cecil](https://github.com/jbevain/cecil), whose work is inside this one; and to the community that has been documenting the game for years.

This is an unofficial, fan-made project. It is not affiliated with, endorsed by or connected in any way to the developers or publishers of Azur Lane, to Unity Technologies or to Live2D Inc.; the names and the game belong to their owners. It is free, it is not for sale, and it comes without support or warranty.
