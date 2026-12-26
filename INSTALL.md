# Installing the game on Windows

From a PC with Windows and nothing else to the game's main screen. You don't need to know how to program: every order below is copied and pasted, in the order they come.

> To change the code or build it yourself, this is not the guide: it is [docs/DEVELOPING.md](docs/DEVELOPING.md).

**The version**: this release is for the game **9.4.3** with its files **9.4.88**, the ones the server pins. The game, the server, the client pack and this project go together: each release of this project says which release of the server it goes with.

## What you need

| What | |
|---|---|
| Windows | 10 or 11, 64-bit |
| Free space | **105 GB** on one disk, NTFS (every internal disk is): 96 when it is done, and room to work |
| Graphics card | with Vulkan, and its maker's driver installed |
| Processor | with AVX2: almost any since 2015 |
| Internet | about 42 GB to download, once. To play, none |
| The game | its APK and its OBB, version 9.4.3 (step 4) |

Nothing has to be installed: the release brings its own Python, and it stays inside its folder.

**Do you already play with Belfast Chronicle on Android?** The game can use that same server, with the same save, and it doesn't have to be inside this folder: step 3 says how.

You also accept the terms of three owners, and the files come from each of them: the game (Yostar), [Unity](https://unity.com/legal) and [Live2D](https://www.live2d.com/eula/live2d-proprietary-software-license-agreement_en.html). This project has none of their files, and no program of it downloads anything of Unity or of Live2D: you do, in step 2.

What is downloaded, and how much it is:

| Step | What | Size |
|---|---|---|
| 1 | this project, already compiled | about 30 MB |
| 2 | Unity's Windows player, and Live2D's library | 182 MB and 26 MB |
| 3 | the server and the client pack; nothing, if you already have them | about 1.6 GB |
| 4 | the game's APK and OBB | 2 GB |
| 5 | the rest of the game's files, from its official servers | 38.3 GB |

## 1. The folder and this project

The folder's name has to be short (80 letters at most) and not be in OneDrive or in Program Files. This guide uses `C:\AzurLane`.

Open **PowerShell** (Start menu, type `powershell`, Enter) and paste this, with the version of the [latest release](https://github.com/Narux722/belfast-native/releases) in the first line:

```powershell
$version = "vYYYY.MM.N"
New-Item -ItemType Directory -Force C:\AzurLane | Out-Null
Set-Location C:\AzurLane
curl.exe -fL -o native.zip "https://github.com/Narux722/belfast-native/releases/download/$version/belfast-native-$version.zip"
(Get-FileHash native.zip).Hash
```

The last line writes a long number: it has to be the one the release's page gives for the `.zip`, in `SHA256SUMS.txt`. If it is:

```powershell
Expand-Archive native.zip . -Force
Remove-Item native.zip
```

**Keep this window open** for the next steps. If you close it, open another one and begin with `Set-Location C:\AzurLane`.

## 2. Unity and Live2D

The game runs on Unity's own Windows player and uses Live2D's own library. Read their terms first: [Unity](https://unity.com/legal), [Live2D](https://www.live2d.com/eula/live2d-proprietary-software-license-agreement_en.html). You should know what this project does with them on your PC: it takes the files out of these packages without installing them, and in the game's folder it changes a few names inside a copy of Unity's player, so that the game keeps to its folder and to this PC. Whether that is right for you under those terms is for you to decide; nobody else gets those files.

If you accept them:

```powershell
New-Item -ItemType Directory -Force downloads | Out-Null
curl.exe -fL -C - --retry 3 -o "downloads\UnitySetup-Windows-Mono-Support-for-Editor-2022.3.62f3.pkg" https://download.unity3d.com/download_unity/96770f904ca7/MacEditorTargetInstaller/UnitySetup-Windows-Mono-Support-for-Editor-2022.3.62f3.pkg
curl.exe -fL -C - --retry 3 -o "downloads\CubismSdkForNative-5-r.4.1.zip" https://cubism.live2d.com/sdk-native/bin/CubismSdkForNative-5-r.4.1.zip
```

The same links in a browser do just as well: leave the two files in `C:\AzurLane\downloads`. If a download is cut, paste its line again: it goes on from where it was.

Only this package of Unity is needed, not the editor. It is the one for the Mac editor because it is the only one that comes as an archive that can be opened; what is inside is the Windows player.

## 3. The server and the client pack

They are [Belfast Chronicle](https://github.com/Narux722/belfast-chronicle), the server the game plays on, and [its client pack](https://github.com/Narux722/belfast-client-pack), with the events of every year. **There are two ways, and one is enough.**

### If you already have it in this PC

The server can stay where it is. Say which folder it is, the one that has `bin\belfast.exe`, `data` and `client-pack` inside:

```powershell
.\setup --server "C:\belfast"
```

The game plays on that server and with its save, the same one of your emulator. Nothing is copied or changed there. If it is already open when you play, it is used and left open; if it isn't, `Azur Lane.exe` opens it and closes only the one it opened. Three things to know:

- It has to be of the release this one goes with (`.\setup check` says so). If it is older, update it first, with its own guide.
- The same commander can't be in the emulator and here at the same time: the last one in takes the other one out.
- It has to be on a disk of this PC, not on one of the network. `.\setup --server own` goes back to the one of this folder.

### If you don't

In the first line, the server's release this one goes with (its page says which):

```powershell
$server = "vYYYY.MM.N"
$github = "https://github.com/Narux722"
$tar = "$env:SystemRoot\System32\tar.exe"
New-Item -ItemType Directory -Force server\bin, server\client-pack | Out-Null
curl.exe -fL -o server.zip "$github/belfast-chronicle/archive/refs/tags/$server.zip"
curl.exe -fL -o pack.zip "$github/belfast-client-pack/archive/refs/tags/$server.zip"
curl.exe -fL -o server\bin\belfast.exe "$github/belfast-chronicle/releases/download/$server/belfast.exe"
& $tar -xf server.zip -C server --strip-components 1
& $tar -xf pack.zip -C server\client-pack --strip-components 1
Remove-Item server.zip, pack.zip
```

If one of the downloads is cut, paste its line again (these begin from zero), and then the ones that follow it.

## 4. The game: its APK and its OBB

The game **9.4.3** for Android, in English, in two files. **From an emulator** with it installed (it doesn't have to be opened), or **from a site that archives APKs**. Wherever they come from, what counts is that they are these two, and `.\setup check` compares them:

| File | Bytes | SHA-256 |
|---|---|---|
| `main.94003.com.YoStarEN.AzurLane.obb` | 1,895,523,709 | `3b4a593d49afde7e988efd10491ad5c150707029e70cfdeda7bbd598f7462f2b` |
| `base.apk` | 73,676,447 | `fe203986f023ac6bebf5523a4d762e284ca07fff012508b440bc0f8c255c53f7` |

The OBB has to be exactly that one. The APK can be signed differently by another store; what matters is inside it, and step 5 checks it.

**From an archive**, they usually come in one file, `.xapk` or `.apks`: leave it as it is in `C:\AzurLane\downloads`, and the next step takes them out. Nothing of it is run.

**From an emulator** (this is MuMu Player's own `adb`; any other does the same):

```powershell
$adb = "C:\Program Files\Netease\MuMuPlayer\nx_main\adb.exe"
& $adb connect 127.0.0.1:16384
& $adb pull /sdcard/Android/obb/com.YoStarEN.AzurLane/main.94003.com.YoStarEN.AzurLane.obb downloads\
$apk = (& $adb shell pm path com.YoStarEN.AzurLane | Select-String "base.apk").Line.Replace("package:", "").Trim()
& $adb pull $apk downloads\base.apk
```

**We don't recommend a phone.** It works, but it needs the developer options and USB debugging, some phones don't let the folder of the OBB be read, and the store updates the game by itself to a version this release isn't for.

## 5. Install

First, what is missing:

```powershell
.\setup check
```

It goes through the PC, the server and the downloads, and for each thing that is missing says where it is. When it ends with `Nothing missing`:

```powershell
.\setup
```

It does everything else, and says `Everything is in place` at the end. What each part does:

| Part | What it does | How long |
|---|---|---|
| `check` | looks at what you just saw | seconds |
| `client` | the game's files: 1.6 GB out of the OBB, and **38.3 GB downloaded** from the game's official servers, each one checked. They are all of them, 39.9 GB: also the videos and the voices, which on Android come later | what your internet takes: an hour at 100 Mbit/s, ten minutes at 500 |
| `runtime` | opens Unity's and Live2D's packages, the APK and the OBB | under a minute |
| `convert` | the game's files, made for Android, converted for Windows: they become 50.8 GB, for the textures of a PC take more | an hour or more, with the processor at full |
| `build` | the game's folder | under a minute |
| `verify` | opens every converted file, and checks that the game can't reach the internet | two or three minutes |

**It can be stopped at any time**, with Ctrl+C or by turning the PC off: `.\setup` goes on from where it was. The same if the internet is cut or the disk gets full. The parts can also be run one at a time (`.\setup client`), and `.\setup client --dry-run` only says how much is left to download.

If you already have the game's files on this PC, from the server's Android setup or from another installation, they don't have to be downloaded again. The ones the client pack's `mirror` folder has are used without asking; for others, `.\setup client --from "<folder>"`, where the folder is the one that has `AssetBundles` inside.

## 6. Play

Double-click **`Azur Lane.exe`**, in `C:\AzurLane`. It opens the server, brings the game's files up to date, opens the game and, when you leave, asks whether to close the server.

- **The first time** it asks who plays. A new server has nobody: choose *A new commander* and *Play*. The game shows its user agreement, and then you choose a name, as in any new game.
- If Windows says it protected your PC, it is because `Azur Lane.exe` has no paid signature: *More info*, *Run anyway*. It only happens if the release was downloaded with a browser.
- **Keys**: WASD or the arrows move; J, K, L and H are the weapons and the submarine; Z, auto; X, the speed; Escape goes back; F11 or Alt+Enter, full screen; F12, a picture. They are changed in the game's Settings, *Keys*. The mouse is a finger; the wheel and the right button move lists and cameras, and Ctrl with the wheel is a pinch. An Xbox controller works too.
- **Graphics**: the game's Settings, *Graphics*.

### Which events are open

The server opens the events of a period of the game's history, a *rotation*, from `r01` (2018) to `r20` (December 2026). [Its page](https://github.com/Narux722/belfast-chronicle#the-rotations) says what each one has. To change it, with the game and the server closed:

```powershell
Set-Location C:\AzurLane\server
.\bin\belfast.exe events list
.\bin\belfast.exe events use r01
Set-Location ..
```

What you played in each one is kept. The next time, `Azur Lane.exe` converts its pictures, in seconds.

### The options

In `game\user\launcher.txt`, one to a line; the first two are also in the *Options* button of the window that shows up while the game opens.

| Option | What it is |
|---|---|
| `on_exit` | what to do with the server when you leave, if `Azur Lane.exe` opened it: `ask`, `close` or `keep` |
| `account` | who plays: `#` and the number of the account, which is what the first question writes; or `user:password`, for a user made with `belfast account link` |
| `port` | another port for the server, if something else uses 80. With `port=18380`, the server uses 18380, 18381 and 18390 |
| `server` | the folder of a server that is already in this PC, to play on it and with its save (step 3). Empty, the one in `server\` |

### Bringing the progress of another installation

To go on with the progress of another server you don't have to copy anything: play on that server (step 3). This is to have **two separate saves**, beginning from the same point.

In the other one, with its server open or closed, make a copy from its own folder: `bin\belfast.exe backup --only-db --to C:\save`. In this one, with the game and the server closed:

```powershell
New-Item -ItemType Directory -Force C:\AzurLane\server\.cache | Out-Null
Copy-Item C:\save\belfast.db C:\AzurLane\server\.cache\belfast.db
```

If this one already had progress, that copy takes its place: keep a copy of it before. Then open the game with `"C:\AzurLane\Azur Lane.exe" --options`, mark *Ask me again which commander I play with*, and choose yours. From there on they are two separate saves.

## Updating

Close the game and the server. **If you play on a server of another folder** (`server=`), update that one with its own guide, and here skip its two folders in step 2, step 3 of the installation, and step 5. In PowerShell, from `C:\AzurLane`:

1. A copy of your progress:

   ```powershell
   Set-Location C:\AzurLane\server; .\bin\belfast.exe backup --to "..\saves\$(Get-Date -Format yyyyMMdd-HHmm)"; Set-Location ..
   ```

2. The old programs, out, so that nothing of theirs stays mixed with the new ones. **These and no others**: your progress is in `server\.cache`, and your settings in `game\user`.

   ```powershell
   Remove-Item -Recurse -Force bin, checks, docs, src, third_party, tools, server\data, server\client-pack
   ```

   The copy of step 1 also has the server's settings. If you had made a profile of your own, or a `local_cdn.json`, put back only those files in the new `server\data\EN\server`.

3. Steps 1 and 3 of this guide again, with the new versions. If the release asks for a newer game, step 4 too.
4. `.\setup`. Only what changed is downloaded and converted: from the game's 9.4.85 to 9.4.88 it was 1.3 GB. With the same game and only the server and the pack changed, it is three or four minutes.
5. Choose your rotation again (`events use`): the new server comes with its own.

Never delete `client\` to make room: the next update would have to download it all again.

## Moving it

The whole folder can be moved or renamed, with everything closed, and goes on working. To copy it to another disk or PC, from PowerShell: `robocopy C:\AzurLane D:\AzurLane /E /XJ /MT:16`. The `/XJ` keeps it from copying the 50 GB of converted files twice.

## Uninstalling

Close the game and the server, and delete the folder. A server of another folder (`server=`) is not touched. There is nothing else: no entry in *Apps*, nothing of the game's in the registry or in AppData. What can be left is what Windows and the graphics driver keep about any program that was opened: its shader cache, and lists of recent programs. If you want to keep your progress, keep `server\.cache\belfast.db`.

## If something fails

| What you see | What to do |
|---|---|
| `setup` : the term is not recognized | you aren't in the folder: `Set-Location C:\AzurLane`, and with the dot and the bar in front, `.\setup` |
| `this folder's path has … letters` | move the folder somewhere with a shorter name: `C:\AzurLane` |
| `… is there, but it is not whole or is another version` | delete that file from `downloads` and download it again |
| `FAILED …: the CDN answers 404` in `client` | the official servers no longer have that file. The game updates often, and one day they stop giving the old versions: look for a newer release |
| `certificate verify failed` in `client` | the PC's date is wrong, or an antivirus is opening the connections: correct one or turn off that function of the other, and run it again |
| `… files are not the ones this release is made for` in `runtime` | the APK or the OBB are of another version of the game |
| `the disk is full` | make room and run `.\setup` again |
| **Port 80 … is taken by another program** | the notice names it: close it, or give the server another port, `port=18380` in `game\user\launcher.txt`. If it is the server of another installation, this one never touches it |
| `server… is a link to another folder` | `Azur Lane.exe` opens only the server of its own folder, so as not to mix two saves: put a copy there instead of a link |
| **The server did not start** | the notice brings the last error; the rest is in `server\logs` |
| **The graphics card has no Vulkan** | install the driver from its maker's page (AMD, NVIDIA or Intel). The one Windows installs by itself doesn't always have it |
| "The server's game tables did not load", in the game | the server didn't give its tables: close both and open it again. `game\log.txt` says why |
| "The server now has other game tables", in the game | the server changed its rotation, its rules or the day: accept, and the game closes and opens again |
| **The game closed by itself** | it offers to open it again, and what you played is in the server. The notice says where the log and the dump are. If it happens again, open an issue with them |
| The antivirus takes a file away | the programs of this project have no paid signature, and Unity's player loses its own when its copy is changed. Compare the file with `SHA256SUMS.txt` before letting it through |

What `Azur Lane.exe` did is in `game\user\logs\launcher.txt`, and the log of each game beside it, with its date.

To check by yourself that the game stays in its place, with it open: `.\bin\python\python.exe -I checks\connections.py` watches its connections until you close it, and [checks](checks) has the others.

## What of this guide was tried

On one PC, in an empty folder with a space and an `ñ` in its name, from the release's `.zip` and with nothing but what Windows brings: steps 1 and 5, with the downloads of steps 2 and 4 already made and most of the game's files taken from another folder of the same PC with `--from`. The 101,187 files were converted without a failure. Then the game was opened with a new server: the agreement, the first commander and the battle of the tutorial; and, with an advanced save, the events, a map and a battle.

**Not tried yet**: downloading the 38.3 GB in one go (9.3 GB were, without a failure), an APK from an archive, and another PC. If you follow it on yours, tell us how it went.
