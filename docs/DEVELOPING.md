# Building it from the source

To play you don't need this: [INSTALL.md](../INSTALL.md) uses a release, already compiled. This is to change something, or to check that a release is what its source says.

## The tools

In PowerShell. Only these, and only to compile:

```powershell
winget install -e --id Git.Git --source winget
winget install -e --id Python.Python.3.14 --source winget
winget install -e --id Microsoft.DotNet.SDK.8 --version 8.0.425 --source winget
```

Close PowerShell and open it again. Then zig, which compiles the C and C++ and needs no installation:

```powershell
curl.exe -fL -o "$env:TEMP\zig.zip" https://ziglang.org/download/0.17.1/zig-x86_64-windows-0.17.1.zip
(Get-FileHash "$env:TEMP\zig.zip").Hash -eq "B03F477A1943673E02ACA0F570E8030DFFD536CE1F45CBC4D3326EC31159562E"
& "$env:SystemRoot\System32\tar.exe" -xf "$env:TEMP\zig.zip" -C C:\
$env:ZIG = "C:\zig-x86_64-windows-0.17.1\zig.exe"
```

The second line has to say `True`. The versions matter: with zig 0.17.1 and the .NET SDK 8.0.425 the programs come out byte for byte like the release's.

## The source

```powershell
git clone https://github.com/Narux722/belfast-native C:\AzurLane
Set-Location C:\AzurLane
```

Everything that is downloaded, compiled or built stays inside this folder, in places git ignores.

## Compiling

The C# is compiled against the game's DLLs and Unity's, which nobody but their owners can publish: they come out of your own copy. So the order is this one, after steps 2, 3 and 4 of [INSTALL.md](../INSTALL.md):

```powershell
python tools\build_native.py                # converter.exe, tolua.dll, the sound, the PORT*.dll
python -I tools\setup.py client runtime     # the game's files, and what comes out of them and of Unity's package
python tools\build_managed.py               # patcher.exe, Native.dll, Sound.dll, Yongshi.BLRP.Editor.dll
python -I tools\build_launcher.py           # Azur Lane.exe
python -I tools\setup.py                    # the rest, as in the guide
```

The first time, `build_managed.py` needs the internet: `patcher.exe` carries .NET's own runtime inside, so that whoever installs a release doesn't need .NET, and the SDK downloads it from nuget.org. It is kept in `build\dotnet`, not in your user's folder. Nothing else in the build goes to the internet, except `setup.py client`.

After a change, what changed is compiled again and `python -I tools\setup.py build` puts it in the game, with the game closed.

## The folders

| Folder | What it is |
|---|---|
| `src\` | the source: `converter`, `shims`, `audio`, `tolua` (C and C++), `managed`, `patcher`, `launcher` (C#), `lua` |
| `tools\` | the programs that install, convert and build. `setup.py` runs the others; each one also runs by itself, and says how at its beginning |
| `checks\` | what checks an installation, and the tests |
| `third_party\` | free pieces of others, as they came, with their licenses |
| `downloads\`, `client\`, `server\`, `build\`, `bin\`, `game\` | yours: git ignores them |

## The tests

They need neither the game open nor a server, and GitHub runs them on each change (`.github\workflows\ci.yml`):

```powershell
python -I checks\repository.py         # what git has: nothing of the game, of Unity or of Live2D, nor of anybody's PC
python -I checks\test_client.py        # the download, against a CDN of this PC
python -I checks\test_bundles.py       # the conversion (it uses some of the game's files, once they are there)
python -I checks\test_launcher.py      # Azur Lane.exe, with a fake game and fake servers
```

And these look at a finished installation:

```powershell
python -I checks\network_gate.py       # the game can't reach the internet
python -I checks\connections.py        # with the game open: its connections, until it closes
python -I checks\traces.py before      # before playing; and after playing, without "before": what was left in the registry and in AppData
```

## Rules of the code

- Everything in English. A comment says why, not what.
- The tools use nothing but Python's own library, and no `.sh`: whoever installs this has neither.
- Nothing of the game, of Unity or of Live2D goes into git: no files, no keys, no code copied from them. Names of classes and functions, and sums, do.
- No program downloads anything of Unity or of Live2D.
- The launcher never touches a server that isn't the one of its folder or the one the person wrote in `server=`. A change in `src\launcher\Server.cs` goes with `test_launcher.py`.

## A new version of the game

1. In `tools\versions.py`, the new version and, if they changed, the sums and sizes of the APK and the OBB.
2. The server and the client pack of that version in `server\`, and `python -I tools\setup.py client`.
3. `python -I tools\setup.py runtime` stops, and says which base pieces are others. When they are the ones of the new version, `python -I tools\sums.py --write` writes their sums, and it is run again.
4. `python tools\build_native.py audio --entry-points build\dll\base\crimw.criware.runtime.dll`, for the functions the game asks of the sound; `python tools\build_managed.py`, and `setup.py build`. If the original of a method we replace changed, it stops and names it: look at whether the patch still stands; if it does, delete its line in `src\managed\fingerprints.json` and build again. For the Lua, `tools\lua_check.py` does the same against a decompiled copy of the scripts, if you have one.
5. `setup.py convert build verify`, the tests, and playing it.

## A release

```powershell
curl.exe -fL -o downloads\python-3.14.7-embed-amd64.zip https://www.python.org/ftp/python/3.14.7/python-3.14.7-embed-amd64.zip
python -I tools\release.py vYYYY.MM.N
```

It leaves in `build\release` the `.zip` and `SHA256SUMS.txt`. It takes the files of the last commit, the programs of `bin\` and python.org's Python, and refuses anything else. The release's notes have to say which release of the server it goes with.

It is published by hand: a tag on the commit it was made from, and those two files. `.github\workflows\release-check.yml` then compiles that commit again and compares it with the `.zip`, file by file; `checks\release_matches.py` does the same here. That only works if what is in `bin\` was compiled from the commit of the tag, with nothing pending.
