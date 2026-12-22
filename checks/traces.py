r"""Whether the game left anything in Windows' registry or in AppData. It looks at every file and every value, not at the
names of folders: a new file in a folder that already existed counts.

  python -I checks\traces.py before       with the game closed; it writes down how everything is
  python -I checks\traces.py              after playing: what is new or changed since then

Three things are told apart: what is of the game, which is a failure; what Windows and the graphics driver write about any
program that is opened, which nobody can keep them from doing and is listed; and the rest, of other programs, which is only
counted. Exit code 1 if something is of the game.
"""
import collections
import json
import os
import re
import sys
import winreg
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NOTE = ROOT / "build/traces.json"
FOLDERS = [Path(os.environ["LOCALAPPDATA"]), Path(os.environ["APPDATA"]), Path(os.environ["LOCALAPPDATA"]).parent / "LocalLow"]
GAME = re.compile(r"azur ?lane|manjuu|yostar|" + re.escape(str(ROOT).lower()))
# the driver keeps what it compiles for the graphics card; Windows, a dump of what crashes, if the PC has it turned on
DRIVER = re.compile(r"\\(vkcache|dxcache|dxccache|glcache|glcache2|oglcache|ogp|shadercache|d3dscache)\\")
DUMP = re.compile(r"\\(crashdumps|wer)\\")
# the lists of programs Windows keeps by itself: recent ones, their icons and names, volume, compatibility, games
# and the driver, the settings of each program it sees
SETTINGS = re.compile(r"^software\\(ati|amd|nvidia corporation|intel)(\\|$)", re.I)
WINDOWS = re.compile(r"\\(explorer|muicache|appcompatflags|gameconfigstore|gamedvr|policyconfig|usergpupreferences|cloudstore|notifications|search|windows error reporting)(\\|$)", re.I)


def files():
    """file -> [size, time] of everything in AppData."""
    pending, r = [str(f) for f in FOLDERS if f.is_dir()], {}
    while pending:
        try:
            entries = list(os.scandir(pending.pop()))
        except OSError:
            continue
        for e in entries:
            try:
                if e.is_junction() or e.is_symlink():
                    continue
                if e.is_dir():
                    pending.append(e.path)
                else:
                    s = e.stat()
                    r[e.path] = [s.st_size, s.st_mtime_ns]
            except OSError:
                pass
    return r


def registry():
    """key\\value -> what it says, of everything of this user that names the game."""
    pending, r = [""], {}
    while pending:
        path = pending.pop()
        try:
            key = winreg.OpenKey(winreg.HKEY_CURRENT_USER, path)
        except OSError:
            continue
        with key:
            keys, values, _ = winreg.QueryInfoKey(key)
            for i in range(values):
                try:
                    name, data, _ = winreg.EnumValue(key, i)
                except OSError:
                    continue
                text = data if isinstance(data, str) else data.decode("utf-16-le", "ignore") + data.decode("latin-1") if isinstance(data, bytes) else " ".join(map(str, data)) if isinstance(data, list) else ""
                if GAME.search(f"{path}\\{name} {text}".lower()):
                    r[f"{path}\\{name}"] = text[:200]
            for i in range(keys):
                try:
                    pending.append(f"{path}\\{winreg.EnumKey(key, i)}".lstrip("\\"))
                except OSError:
                    pass
    return r


def compare(before, now):
    """What is of the game; what is of Windows or the driver; and how many of the others, by folder."""
    game, system, others = [], [], collections.Counter()
    for f, x in now["files"].items():
        if before["files"].get(f) == x:
            continue
        low, what = f.lower(), f"{f} ({x[0]:,} bytes)"
        if DRIVER.search(low) or DUMP.search(low) and GAME.search(low):
            system.append(what)
        elif GAME.search(low):
            game.append(what)
        else:
            others["\\".join(Path(f).parts[4:7])] += 1
    for v, x in now["registry"].items():
        if before["registry"].get(v) != x:
            (system if WINDOWS.search(v) or SETTINGS.search(v) else game).append(f"HKEY_CURRENT_USER\\{v}")
    return game, system, others


def main():
    now = {"files": files(), "registry": registry()}
    if sys.argv[1:] == ["before"]:
        NOTE.parent.mkdir(exist_ok=True)
        NOTE.write_text(json.dumps(now), encoding="utf-8")
        print(f"written down: {len(now['files'])} files, and {len(now['registry'])} values of the registry that name the game. Now play, close it, and run this again without \"before\"")
        return 0
    if not NOTE.is_file():
        raise SystemExit("run it first with \"before\", before playing")
    game, system, others = compare(json.loads(NOTE.read_text(encoding="utf-8")), now)
    print(f"by Windows and the graphics driver: {len(system)}", *system[:30], sep="\n  ")
    print(f"by other programs: {sum(others.values())} files,", ", ".join(f"{k} {n}" for k, n in others.most_common(5)))
    print(f"of the game: {len(game)}", *game, sep="\n  ")
    return 1 if game else 0


if __name__ == "__main__":
    raise SystemExit(main())
