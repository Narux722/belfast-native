r"""Installs the game, from what the person downloaded to "Azur Lane.exe" ready to open.

  setup                      every step, in order
  setup check                what is missing, and where to get it
  setup client               the game's files: out of the OBB, and the rest from the game's official CDN
  setup runtime              out of downloads\: Unity's player, Live2D's library, the game's own C# and data
  setup convert              the game's files, converted for Windows
  setup build                the game's folder
  setup verify               that everything is as it should be

  setup --server <folder>    play on a server that is already in this PC, with its save, instead of on one in server\
  setup --server own         and back to the one in server\

(setup is setup.bat, beside this folder; it runs tools\setup.py.) Every step can be stopped and run again: it goes on
from where it was, and one that is already done takes a few seconds. No program of this project downloads anything of
Unity or of Live2D: check says where they are, and whoever installs this accepts their terms and downloads them.
"""
import sys

if sys.version_info < (3, 12) or sys.maxsize < 2**32:
    raise SystemExit(f"Python 3.12 or newer, 64-bit, is needed, and this is {sys.version.split()[0]}: see INSTALL.md")

import argparse  # noqa: E402
import ctypes  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import shutil  # noqa: E402
import subprocess  # noqa: E402
import time  # noqa: E402
import zipfile  # noqa: E402
from ctypes import wintypes  # noqa: E402
from pathlib import Path  # noqa: E402

sys.path.insert(0, str(Path(__file__).parent))
import bundles  # noqa: E402
import check_bundles  # noqa: E402
import client  # noqa: E402
import game  # noqa: E402
import game_files  # noqa: E402
import paths  # noqa: E402
import prepare  # noqa: E402
import sums  # noqa: E402
import unity  # noqa: E402
import versions  # noqa: E402
from paths import Stop, shown  # noqa: E402

GB = 10**9
WHOLE = 105 * GB       # what an installation takes, with room to work
LONGEST_ROOT = 80      # the longest name of a file of the game has 143 letters, and Windows takes 259 for the whole path


# ---- what is in downloads\

def sum_of(f):
    """The SHA-256 of a download, kept so that two gigabytes aren't read in every step."""
    memo = paths.BUILD / "downloads.json"
    try:
        known = json.loads(memo.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        known = {}
    s = f.stat()
    row = known.get(f.name)
    if not row or row[:2] != [s.st_size, s.st_mtime_ns]:
        with open(f, "rb") as x:
            known[f.name] = row = [s.st_size, s.st_mtime_ns, hashlib.file_digest(x, "sha256").hexdigest()]
        paths.write(memo, json.dumps(known, indent=1).encode())
    return row[2]


def unpack_stores():
    """Some stores give the APK and the OBB together, in a .xapk or .apks, which are .zip files."""
    size = next(d["size"] for d in versions.DOWNLOADS if d["id"] == "obb")
    for f in sorted(paths.DOWNLOADS.glob("*")):
        if f.suffix.lower() not in (".xapk", ".apks", ".apkm", ".zip") or not zipfile.is_zipfile(f):
            continue
        with zipfile.ZipFile(f) as z:
            inside = {Path(i.filename).name: i for i in z.infolist() if i.file_size == size and i.filename.endswith(".obb")
                      or Path(i.filename).name in ("base.apk", "com.YoStarEN.AzurLane.apk")}
            for name, i in inside.items():
                target = paths.DOWNLOADS / name
                if not target.is_file() or target.stat().st_size != i.file_size:
                    print(f"  taking {name} out of {f.name}", flush=True)
                    tmp = target.with_name(name + ".tmp")
                    with z.open(i) as a, open(tmp, "wb") as b:
                        shutil.copyfileobj(a, b, 1 << 20)
                    tmp.replace(target)


def is_game_apk(f):
    try:
        with zipfile.ZipFile(f) as z:
            return any(n.startswith(game_files.IN_APK + "globalgamemanagers") for n in z.namelist())
    except (OSError, zipfile.BadZipFile):
        return False


def downloaded():
    """id -> the file, of what is in downloads\\ and is what it should be, whatever its name; and what to say of the rest."""
    paths.DOWNLOADS.mkdir(exist_ok=True)
    unpack_stores()
    r, notes = {}, {}
    there = [f for f in sorted(paths.DOWNLOADS.iterdir()) if f.is_file()]
    for d in versions.DOWNLOADS:
        for f in there:
            if f.stat().st_size == d["size"] and sum_of(f) == d["sha256"]:
                r[d["id"]] = f
                break
            if f.name.lower() == d["file"].lower():
                notes[d["id"]] = f"{f.name} is there, but it is not whole or is another version ({f.stat().st_size:,} bytes): delete it"
        else:
            if d["id"] == "apk" and (f := next((f for f in there if f.suffix.lower() == ".apk" and is_game_apk(f)), None)):
                r["apk"] = f
                notes["apk"] = f"{f.name} is not the one this was made with; the store may have signed it apart. `setup runtime` compares what is inside"
    return r, notes


def need(*ids):
    r, _ = downloaded()
    missing = [d["what"] for d in versions.DOWNLOADS if d["id"] in ids and d["id"] not in r]
    if missing:
        raise Stop("not in downloads\\: " + "; ".join(missing) + ". `setup check` says where each one is")
    return [r[i] for i in ids]


# ---- the PC

def graphics_cards():
    """How many graphics cards with Vulkan there are."""
    try:
        vk = ctypes.WinDLL("vulkan-1")
    except OSError:
        return 0

    class Create(ctypes.Structure):
        _fields_ = [("type", ctypes.c_int), ("next", ctypes.c_void_p), ("flags", ctypes.c_int), ("app", ctypes.c_void_p), ("layers", ctypes.c_int),
                    ("l", ctypes.c_void_p), ("extensions", ctypes.c_int), ("e", ctypes.c_void_p)]
    instance, n = ctypes.c_void_p(), ctypes.c_uint32()
    if vk.vkCreateInstance(ctypes.byref(Create(type=1)), None, ctypes.byref(instance)):
        return 0
    vk.vkEnumeratePhysicalDevices(instance, ctypes.byref(n), None)
    vk.vkDestroyInstance(instance, None)
    return n.value


def file_system(folder):
    name = ctypes.create_unicode_buffer(64)
    ctypes.windll.kernel32.GetVolumeInformationW(folder.anchor, None, 0, None, None, None, name, 64)
    return name.value


def size_of(folder):
    return sum(x[1] for x in paths.walk(folder).values()) if folder.is_dir() else 0


def the_pc():
    """(whether it is right, what) of each thing the PC has to have."""
    root = str(paths.ROOT)
    yield len(root) <= LONGEST_ROOT, f"this folder's path has {len(root)} letters" + ("" if len(root) <= LONGEST_ROOT else f", and it can have {LONGEST_ROOT}: move it, for example to C:\\AzurLane")
    clouds = [os.environ[k] for k in ("OneDrive", "OneDriveConsumer", "OneDriveCommercial") if os.environ.get(k)]
    if any(paths.ROOT.is_relative_to(c) for c in clouds):
        yield False, "this folder is inside OneDrive, which would upload the whole game: move it, for example to C:\\AzurLane"
    try:
        paths.write(paths.BUILD / "write.test", b"")
        (paths.BUILD / "write.test").unlink()
    except OSError as x:
        yield False, f"this folder can't be written in ({x.strerror}): move it out of Program Files, for example to C:\\AzurLane"
    fs = file_system(paths.ROOT)
    yield fs in ("NTFS", "ReFS"), f"the disk {paths.ROOT.drive} is {fs}" + ("" if fs in ("NTFS", "ReFS") else ", and it has to be NTFS")
    free, left = shutil.disk_usage(paths.ROOT).free, WHOLE - sum(map(size_of, (paths.DOWNLOADS, paths.CLIENT, paths.BUILD, paths.OWN_SERVER)))
    yield free >= left, f"{free / GB:.0f} GB free, and {max(0, left) / GB:.0f} more are needed"
    avx2 = bool(ctypes.windll.kernel32.IsProcessorFeaturePresent(40))
    yield avx2, "the processor has AVX2" if avx2 else "the processor doesn't have AVX2, and the converter and the sound need it"
    cards = graphics_cards()
    yield cards > 0, f"Vulkan works ({cards} graphics card{'s' * (cards != 1)})" if cards else "no graphics card with Vulkan: install the driver from its maker's page (AMD, NVIDIA or Intel)"


def the_server():
    if why := paths.not_a_server_folder(paths.SERVER):
        yield False, f"{why}. It is the line server= of {shown(paths.OPTIONS)}"
        return
    exe, pin = paths.SERVER / "bin/belfast.exe", paths.SERVER_DATA / "version_pin.json"
    yield exe.is_file(), f"{shown(exe)}" + ("" if exe.is_file() else ": the server's program, INSTALL.md, step 3")
    if pin.is_file():
        v = versions.of_lists(versions.pinned_lists(json.loads(pin.read_text(encoding="utf-8"))))
        yield v == versions.CLIENT, f"the server is for the game {v}" + ("" if v == versions.CLIENT else f", and this release for {versions.CLIENT}: they have to be of the same one")
    else:
        yield False, f"{shown(paths.SERVER / 'data')}: the server's data, INSTALL.md, step 3"
    try:
        yield True, f"the mods and the art: {shown(paths.cdn_config())}"
    except Stop as x:
        yield False, str(x)


def use_server(said):
    """Writes in the launcher's options which server to play on. Nothing of that server is touched."""
    own = said.strip().lower() == "own"
    folder = Path(said.strip().strip('"'))
    if not own:
        if why := paths.not_a_server_folder(folder):
            raise Stop(why)
        if not (folder / "bin/belfast.exe").is_file() or not (folder / "data/EN/server").is_dir():
            raise Stop(f"there is no server in {folder}: the folder has to be the one with bin\\belfast.exe and data inside")
    lines = paths.OPTIONS.read_text(encoding="utf-8-sig").splitlines() if paths.OPTIONS.is_file() else ["# Options of Azur Lane.exe, one to a line: INSTALL.md says which."]
    lines = [x for x in lines if not x.startswith("server=")] + ["server=" + ("" if own else str(folder))]
    paths.write(paths.OPTIONS, ("\r\n".join(lines) + "\r\n").encode())
    print(f"The game will play on the server in {shown(paths.OWN_SERVER) if own else folder}, with its save. Now, `setup check`")
    return 0


# ---- the steps

def check(a):
    problems = 0

    def tell(title, things):
        nonlocal problems
        print(title)
        for ok, what in things:
            problems += not ok
            print(("  ok       " if ok else "  MISSING  ") + what, flush=True)
    tell("The PC", the_pc())
    lost = [shown(f) for f in [*game.compiled(), paths.ROOT / "Azur Lane.exe"] if not f.is_file()]
    tell("This release", [(not lost, "its programs, in bin\\" if not lost else ", ".join(lost) + ": they come in the release, or see docs\\DEVELOPING.md")])
    tell(f"The server ({shown(paths.SERVER)}{'' if paths.SERVER != paths.OWN_SERVER else chr(92)})", the_server())
    there, notes = downloaded()
    tell("The downloads (downloads\\)", ())
    for d in versions.DOWNLOADS:
        ok = d["id"] in there
        problems += not ok
        print(("  ok       " if ok else "  MISSING  ") + d["what"] + (f" ({there[d['id']].name})" if ok else f": {d['file']}"))
        if d["id"] in notes:
            print("           " + notes[d["id"]])
        if not ok:
            print(f"           {d['size']:,} bytes, SHA-256 {d['sha256']}")
            if "url" in d:
                print(f"           Its terms:  {d['page']}\n           The file:   {d['url']}\n           If you accept them, in PowerShell, from this folder:\n"
                      f"             curl.exe -fL -C - --retry 3 -o \"downloads\\{d['file']}\" {d['url']}")
            else:
                print("           " + d["how"])
    print(f"\n{problems} thing{'s' * (problems != 1)} missing" if problems else "\nNothing missing: `setup` does the rest")
    return 1 if problems else 0


def step_client(a):
    return client.main([*(["--dry-run"] if a.dry_run else []), "--threads", str(a.threads or 8), *(x for f in a.others for x in ("--from", str(f)))])


def step_runtime(a):
    if not (paths.CLIENT / "version.txt").is_file():
        raise Stop("the game's files are not all here yet: `setup client` goes first")
    apk, obb, player, cubism = need("apk", "obb", "unity", "live2d")

    def fresh_unity():
        game_files.fresh(paths.UNITY)
        unity.player(player, paths.UNITY)

    def fresh_live2d():
        game_files.fresh(paths.LIVE2D)
        unity.live2d(cubism, paths.LIVE2D)
    for what, pieces, make in (("Unity's Windows player", (paths.UNITY,), fresh_unity),
                               ("Live2D's library", (paths.LIVE2D,), fresh_live2d),
                               ("the game's C#", (paths.DLL_BASE, paths.DLL_HOTFIX), lambda: game_files.csharp(obb)),
                               ("the game's built-in data", (paths.APK_DATA,), lambda: game_files.data(apk, obb))):
        done = all(p.is_dir() for p in pieces) and not sums.wrong(pieces)
        if not done:
            make()
            if bad := sums.wrong(pieces):
                print(*bad[:20], sep="\n  ")
                raise Stop(f"{what}: {len(bad)} files are not the ones this release is made for")
        print(f"  {what}: {'was already there' if done else 'done'}", flush=True)
    return 0


def step_convert(a):
    if not (paths.DLL_BASE / "azurlane.references.dll").is_file():
        raise Stop("`setup runtime` goes first")
    return bundles.main(["--threads", str(a.threads)] if a.threads else [])


def step_build(a):
    if bad := sums.wrong():
        print(*bad[:20], sep="\n  ")
        raise Stop("the base pieces are not whole: `setup runtime` goes first")
    game.build()
    prepare.connect(paths.GAME)
    # what the launcher prepares the game with: the Python of the release, or the one that is running this
    note = paths.BIN / "python.txt"
    if (paths.BIN / "python/python.exe").is_file():
        note.unlink(missing_ok=True)
    else:
        paths.write(note, sys.executable.encode())
    return 0


def step_verify(a):
    bad = sums.wrong()
    print(f"base pieces: {len(sums.expected())}, {len(bad)} wrong", *bad[:20], sep="\n  ")
    lost = bundles.unfinished()
    print(f"files of the game that are not converted: {len(lost)}", *lost[:5], *(["`setup convert` converts them"] if lost else []), sep="\n  ")
    failed = len(bad) + len(lost) + check_bundles.check(threads=a.threads or min(os.cpu_count() or 4, 8), game=paths.GAME)
    if (paths.GAME / "user/overlay/list.txt").is_file():
        failed += check_bundles.check(paths.GAME / "user/overlay", 4)
    failed += subprocess.run([sys.executable, "-I", str(paths.ROOT / "checks/network_gate.py"), str(paths.GAME)]).returncode != 0
    print("\nEverything is in place: open \"Azur Lane.exe\"" if not failed else "\nSomething is wrong: it is above")
    return 1 if failed else 0


STEPS = {"check": check, "client": step_client, "runtime": step_runtime, "convert": step_convert, "build": step_build, "verify": step_verify}


def main():
    p = argparse.ArgumentParser(prog="setup", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("steps", nargs="*", metavar="step", help=", ".join(STEPS))
    p.add_argument("--dry-run", action="store_true", help="client: only count what it would download")
    p.add_argument("--threads", type=int, help="client: connections at a time (8); convert and verify: threads (the processor's, up to 8)")
    p.add_argument("--from", dest="others", type=Path, action="append", default=[], help="client: another client folder, to take from it what serves before downloading; it can be given more than once")
    p.add_argument("--server", help="play on a server that is already in this PC: its folder, or own to go back to the one in server\\")
    a = p.parse_args()
    if a.server:
        return use_server(a.server)
    if unknown := [s for s in a.steps if s not in STEPS]:
        p.error(f"there is no step {', '.join(unknown)}: they are {', '.join(STEPS)}")
    # some steps take hours, and a PC nobody touches goes to sleep: not while this runs (ES_CONTINUOUS | ES_SYSTEM_REQUIRED)
    ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)
    for name in a.steps or STEPS:
        start = time.time()
        print(f"--- {name}", flush=True)
        code = STEPS[name](a)
        print(f"--- {name}: {'done' if not code else 'not finished'}, {time.time() - start:.0f} s\n", flush=True)
        if code:
            return code
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Stop as x:
        raise SystemExit(f"\n{x}") from None
    except KeyboardInterrupt:
        raise SystemExit("\nstopped: run the same command to go on") from None
    except OSError as x:
        if x.errno != 28:
            raise
        raise SystemExit("\nthe disk is full: what is done stays; make room and run the same command") from None
