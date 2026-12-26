"""Where everything is.

The root is the folder above this file and nothing is ever looked for higher up: two installations on one PC can't
reach into each other, and a folder that was moved or renamed goes on working. Only the server can be another folder,
and only if the person says which.
"""
import contextlib
import ctypes
import json
import msvcrt
import os
import re
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

DOWNLOADS = ROOT / "downloads"
CLIENT = ROOT / "client"                    # the official client, for Android: hashes*.csv and AssetBundles
ORIGINALS = CLIENT / "AssetBundles"
GAME = ROOT / "game"
OPTIONS = GAME / "user/launcher.txt"        # the launcher's options
OWN_SERVER = ROOT / "server"


def server_folder():
    """The server the game plays on: the one in this folder or, if the person wrote it in the options (server=), another
    one of this PC, with its own save. The launcher says it to the programs it runs; by hand, the options are read."""
    said = os.environ.get("NATIVE_SERVER", "")
    if not said and OPTIONS.is_file():
        for line in OPTIONS.read_text(encoding="utf-8-sig").splitlines():
            if line.startswith("server="):
                said = line[len("server="):]
    said = said.strip().strip('"')
    return Path(said) if said else OWN_SERVER


def not_a_server_folder(folder):
    """Why the game can't play on a server in that folder, or None. The same rule as Server.cs: a whole path, on a disk of
    this PC. On one of the network the save would be written through it, and SQLite doesn't hold that."""
    if not re.match(r"[A-Za-z]:[\\/]", str(folder)):
        return f"{folder} is not a whole path on this PC: write it from the disk's letter, for example C:\\belfast"
    if ctypes.windll.kernel32.GetDriveTypeW(f"{str(folder)[0]}:\\") == 4:  # DRIVE_REMOTE
        return f"{folder} is on a disk of the network, and the save has to be on one of this PC"
    return None


SERVER = server_folder()
SERVER_DATA = SERVER / "data/EN/server"
PACK = SERVER / "client-pack"
BIN = ROOT / "bin"                          # what this project compiles
BUILD = ROOT / "build"
UNITY = BUILD / "unity"                     # Unity's Windows player
LIVE2D = BUILD / "live2d"
APK_DATA = BUILD / "apk"                    # the game's built-in scenes and settings, for Windows
DLL_BASE = BUILD / "dll/base"               # the game's C#, as its OBB brings it
DLL_HOTFIX = BUILD / "dll/hotfix"           # and the part the game downloads apart
BUNDLES = BUILD / "bundles"                 # the client, converted
MONO = ROOT / "third_party/mono"            # C#'s base libraries
MANAGED_SRC = ROOT / "src/managed"
LUA_SRC = ROOT / "src/lua"
LAUNCHER_SRC = ROOT / "src/launcher"

CONVERTER = BIN / "converter.exe"
PATCHER = BIN / "patcher.exe"

for _stream in (sys.stdout, sys.stderr):
    if _stream:
        _stream.reconfigure(encoding="utf-8", line_buffering=True)


class Stop(Exception):
    """Something the person can fix: the message says what, and the program ends without a traceback."""


def shown(path):
    """A path as the person knows it: from the installation's folder when it is inside it."""
    path = Path(path)
    return str(path.relative_to(ROOT)) if path.is_relative_to(ROOT) else str(path)


def measure(f):
    """(file, size, time), or None if it isn't there."""
    try:
        s = os.stat(f)
        return (str(f), s.st_size, s.st_mtime_ns)
    except OSError:
        return None


def write(path, data):
    """Whole or not at all: a cut never leaves half a file."""
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    tmp.replace(path)


def cdn_config(own=None):
    """The server's local CDN configuration (the mods, the art of each rotation), looked for as the server does: the
    installation's own file and, without it, the client pack's."""
    for f in (own,) if own else (SERVER_DATA / "local_cdn.json", PACK / "local_cdn.json"):
        if f.is_file():
            return f
    raise Stop(f"the client pack is not in {shown(PACK)}: see INSTALL.md, step 3")


def read_cdn(path):
    """That configuration with its paths made absolute: they are written relative to the file."""
    d = json.loads(path.read_text(encoding="utf-8-sig"))

    def full(p):
        return (path.parent / p).resolve().as_posix() if p else p
    d["overrides"] = {k: full(v) for k, v in d.get("overrides", {}).items()}
    for k in ("rotations", "mirror", "client_files"):
        if d.get(k):
            d[k] = full(d[k])
    return d


@contextlib.contextmanager
def alone(lock):
    """One program at a time in a folder: the second one waits. Windows lets go of it if the first one dies."""
    lock.parent.mkdir(parents=True, exist_ok=True)
    with open(lock, "a") as f:
        told = False
        while True:
            try:
                msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
                break
            except OSError:
                if not told:
                    print(f"another one is working in {shown(lock.parent)}: waiting", flush=True)
                    told = True
                time.sleep(0.5)
        try:
            yield
        finally:
            f.seek(0)
            msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)


def walk(base, part=""):
    """short name -> (file, size, time) of everything in base, or in that part of it."""
    pending, r = [(os.path.join(base, part), part)], {}
    while pending:
        folder, short = pending.pop()
        try:
            entries = list(os.scandir(folder))
        except FileNotFoundError:
            continue
        for e in entries:
            if e.is_dir():
                pending.append((e.path, short + e.name.lower() + "/"))
            else:
                s = e.stat()
                r[short + e.name.lower()] = (e.path, s.st_size, s.st_mtime_ns)
    return r
