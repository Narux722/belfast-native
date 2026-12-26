r"""Builds the game's folder: Unity's Windows player, the game's own C# with this project's patches, and its data.

  python -I tools\game.py [--game <folder>]

It touches nothing outside that folder, and in it not what is of the person who plays, game\user. Windows' registry and
AppData are led there by PORTATIL.dll, PORTASH.dll and PORTO.dll.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import exe_icon  # noqa: E402
import paths  # noqa: E402
from paths import Stop, shown  # noqa: E402

NAME = "AzurLane"
MANAGED = ("Native", "Sound", "Yongshi.BLRP.Editor")
SHIMS = ("PORTATIL", "PORTASH", "PORTO", "PORTW2", "PORTPRX")
PLUGINS = ("tolua", "cri_ware_unity")
FINGERPRINTS, KNOWN_MISSING = paths.MANAGED_SRC / "fingerprints.json", paths.MANAGED_SRC / "missing.txt"
# the player's own, instead of the ones the APK brings
PLAYERS = {"unity default resources", "ScriptingAssemblies.json", "RuntimeInitializeOnLoads.json", "boot.config"}


def compiled():
    """The files of bin\\ the game is made with."""
    return [paths.CONVERTER, paths.PATCHER, *(paths.BIN / f"{n}.dll" for n in (*MANAGED, *SHIMS, *PLUGINS))]


# The antivirus reads the whole of every new file the first time it is opened (some 80 ms for a DLL): what is the same as
# the original is a hard link, and the rest is written only if it changed. A file of the game is never modified in place,
# it is replaced: the link is the same file as the original.
def link(source, target):
    s = os.stat(source)
    try:
        t = os.stat(target)
        if (s.st_ino, s.st_dev) == (t.st_ino, t.st_dev):
            return
        os.unlink(target)
    except FileNotFoundError:
        target.parent.mkdir(parents=True, exist_ok=True)
    try:
        os.link(source, target)
    except OSError:  # another disk
        shutil.copy2(source, target)


def write(target, data):
    if not (target.is_file() and target.stat().st_size == len(data) and target.read_bytes() == data):
        paths.write(target, data)


def swap(data, *pairs):
    """Changes names a program asks for, in its own copy, by others of the same length."""
    for old, new in pairs:
        a, b = old if isinstance(old, bytes) else old.encode() + b"\0", new if isinstance(new, bytes) else new.encode() + b"\0"
        if len(a) != len(b) or data.count(a) != 1:
            raise Stop(f"{old!r} is {data.count(a)} times in a file of Unity, and it had to be once: it is not the expected version")
        data = data.replace(a, b)
    return data


def patcher(*order, quiet=False):
    r = subprocess.run([str(paths.PATCHER), *map(str, order)], capture_output=True, text=True, encoding="utf-8")
    if r.returncode:
        print(*filter(None, (r.stdout[-6000:].rstrip(), r.stderr[-3000:].rstrip())), sep="\n")
        raise Stop("patcher.exe failed: what it says is above")
    if not quiet:  # each patch, one to a line, is of interest only when one fails
        print(*("  " + x for x in r.stdout.splitlines() if not x.startswith((" ", "PATCHED ")) or "new fingerprint" in x), sep="\n")
    return r.stdout.splitlines()


def not_running(game):
    """The game holds this file while it runs. Windows doesn't let what is in use be changed: it would stay half built."""
    try:
        (game / "user/lock").open("r+b").close()
    except FileNotFoundError:
        pass
    except PermissionError:
        raise Stop("the game is open: close it and run this again") from None


def build(game=paths.GAME):
    missing = [shown(f) for f in compiled() if not f.is_file()]
    if missing:
        raise Stop("missing, and they come in the release (or docs\\DEVELOPING.md): " + ", ".join(missing))
    not_running(game)
    unity, data = paths.UNITY, game / f"{NAME}_Data"
    managed = data / "Managed"
    managed.mkdir(parents=True, exist_ok=True)

    link(exe_icon.with_icon(unity / "WindowsPlayer.exe", paths.LAUNCHER_SRC / "icon.ico", paths.BUILD / "icon"), game / f"{NAME}.exe")
    write(game / "UnityPlayer.dll", swap(
        (unity / "UnityPlayer.dll").read_bytes(),
        ("ADVAPI32.dll", "PORTATIL.dll"), ("SHELL32.dll", "PORTASH.dll"), ("ole32.dll", "PORTO.dll"),
        # the network, through a door that only opens to this PC
        ("WS2_32.dll", "PORTW2.dll"), ("WINHTTP.dll", "PORTPRX.dll"),
        # it asks for its data folder through LoadLibrary, not through the table of imports
        (b"shell32.dll\0Hash\0", b"PORTASH.dll\0Hash\0"),
        # BC7 with sides that aren't a multiple of 4: Unity opens them when it loads them, on every platform, for a limit of
        # Direct3D that Vulkan doesn't have. This is the jbe of "is it BC6H or BC7?" in the function that says which formats
        # need it. The image is the same pixel by pixel, it loads ten times faster and takes a quarter of the memory
        (bytes.fromhex("8d429683f8037614"), bytes.fromhex("8d429683f8039090"))))  # lea eax,[rdx-6Ah]; cmp eax,3; jbe
    # the one that leaves a dump when the game crashes: without a way to the internet, like the rest
    write(game / "UnityCrashHandler64.exe", swap((unity / "UnityCrashHandler64.exe").read_bytes(), ("WININET.dll", "PORTPRX.dll")))
    mono = unity / "MonoBleedingEdge/EmbedRuntime/mono-2.0-bdwgc.dll"
    write(game / mono.relative_to(unity), swap(mono.read_bytes(), ("WS2_32.dll", "PORTW2.dll"), ("SHELL32.dll", "PORTASH.dll")))
    for f in (unity / "MonoBleedingEdge").rglob("*"):
        if f.is_file() and f != mono:
            link(f, game / f.relative_to(unity))
    for n in SHIMS:
        write(game / f"{n}.dll", (paths.BIN / f"{n}.dll").read_bytes())
    for f in (*(paths.BIN / f"{n}.dll" for n in PLUGINS), paths.LIVE2D / "Live2DCubismCore.dll"):
        write(data / "Plugins/x86_64" / f.name, f.read_bytes())
    for f in paths.APK_DATA.rglob("*"):
        if f.is_file() and f.name not in PLAYERS:
            link(f, data / f.relative_to(paths.APK_DATA))
    link(unity / "Data/Resources/unity default resources", data / "Resources/unity default resources")

    # the C#: the engine's and the base libraries; the game's; ours. The first folder that has a DLL gives it
    engine = {f.name.lower(): f for c in (paths.MONO, unity / "Data/Managed") for f in c.glob("*.dll")}
    of_game = {f.name.lower(): f for c in (paths.DLL_BASE, paths.DLL_HOTFIX) for f in c.glob("*.dll") if f.name.lower() not in engine}
    ours = [paths.BIN / f"{n}.dll" for n in MANAGED]
    folders = ";".join(map(str, (paths.BIN, unity / "Data/Managed", paths.MONO, paths.DLL_BASE, paths.DLL_HOTFIX)))
    patched = {r.removeprefix("PATCHED ").lower() for r in patcher(managed, FINGERPRINTS, folders, *MANAGED[1:]) if r.startswith("PATCHED ")}
    goes = engine | of_game | {f.name.lower(): f for f in ours}
    # of the engine's and the base libraries, only the ones that something that is loaded can ask for
    listed = json.loads((paths.APK_DATA / "ScriptingAssemblies.json").read_text(encoding="utf-8"))
    roots = ["mscorlib.dll", *(n for n in map(str.lower, listed["names"]) if n in goes), *of_game, *(f.name.lower() for f in ours)]
    reached = {r.lower() for r in patcher("--closure", folders, *(n.removesuffix(".dll") for n in roots), quiet=True)}
    goes = {n: f for n, f in goes.items() if n in reached}
    for n, f in goes.items():
        if n not in patched:
            link(f, managed / f.name)
    for f in managed.iterdir():
        if f.name.lower() not in goes:
            f.unlink()

    # the assemblies the engine links when it starts: 2 is one of the engine, 16 one of the game
    present = {f.name.lower(): f.name for f in managed.glob("*.dll")}
    pairs = [(present[n.lower()], t) for n, t in zip(listed["names"], listed["types"]) if n.lower() in present]
    known = {n.lower() for n, _ in pairs}
    pairs += [(present[n], 16) for n in dict.fromkeys([*of_game, *(f.name.lower() for f in ours)]) if n in present and n not in known]
    write(data / "ScriptingAssemblies.json", json.dumps({"names": [n for n, _ in pairs], "types": [t for _, t in pairs]}).encode())
    starts = [r for r in json.loads((paths.APK_DATA / "RuntimeInitializeOnLoads.json").read_text(encoding="utf-8"))["root"]
              if (r["assemblyName"] + ".dll").lower() in present and not r["assemblyName"].startswith("Unity.XR.")]  # augmented reality is Android's
    starts += [{"assemblyName": "Native", "nameSpace": "Native", "className": "Startup", "methodName": m, "loadTypes": when, "isUnityClass": False}
               for m, when in (("BeforeScene", 1), ("AfterScene", 0))]
    write(data / "RuntimeInitializeOnLoads.json", json.dumps({"root": starts}).encode())
    write(data / "boot.config", b"wait-for-native-debugger=0\nhdr-display-enabled=0\ngc-max-time-slice=3\n")
    patcher("--verify", managed, KNOWN_MISSING, *(f.stem for f in of_game.values()), *MANAGED)

    # our changes to the game's Lua
    fresh = game / "lua.new"
    shutil.rmtree(fresh, ignore_errors=True)
    shutil.copytree(paths.LUA_SRC, fresh)
    shutil.rmtree(game / "lua", ignore_errors=True)
    fresh.replace(game / "lua")
    (game / "user/data").mkdir(parents=True, exist_ok=True)
    print(len(present), "C# libraries;", len(pairs), "linked at the start;", len(starts), "first calls;", shown(game))


def main(argv=None):
    p = argparse.ArgumentParser(description="Builds the game's folder.")
    p.add_argument("--game", type=Path, default=paths.GAME)
    build(p.parse_args(argv).game.resolve())
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Stop as x:
        raise SystemExit(str(x)) from None
