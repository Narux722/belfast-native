r"""The game's bundles converted for Windows, up to date with the mods of the client pack. What depends on the rotation of
events the server is running goes apart, in overlay.py.

  python -I tools\bundles.py [--fast] [--threads n] [--only ui,cue] [--out <folder>] [--from <folder>]
                             [--cdn <local_cdn.json>] [--rotation <event_rotation.json>]

Each bundle comes from where the server's local CDN takes it for an Android client: the rotation (with --rotation), the
mods and, without them, the official client. Only what changed is converted (by size and time), so it can be stopped and
run again. A mod that is taken away brings the original back; a bundle only the mod had is deleted.

--fast looks at nothing but what can change without a new version of the game, the mods: the launcher runs it before
opening the game. Exit code 0: everything up to date. 1: something failed (it says what) and the game shouldn't be
opened. 2: the whole conversion is missing, or was made by another version of the converter. 3: the disk is full.

--from <folder> takes what didn't change from another converted folder, linked, instead of converting it.
"""
import argparse
import contextlib
import csv
import functools
import json
import lzma
import os
import re
import sqlite3
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import paths  # noqa: E402
import versions  # noqa: E402
from paths import Stop, measure, shown, walk  # noqa: E402

SKIP = ("hybridclr/", "scripts32", "servidor/")  # the C# goes apart; the server's tables, the game gets them by itself
# first what is seen in every session
ORDER = ("scripts64", "sharecfgdata", "ui", "dependencies", "custom_builtin", "shader", "channel", "squareicon", "shipyardicon",
         "bg", "commonbg", "loadingbg", "effect", "map", "char", "painting", "equips", "props", "item", "chapter")
HALF_DONE = "half done"
LEFTOVER = re.compile(r"\.\d+\.tmp$|^scripts64\.(open|done)$|^list\.txt\.tmp$")  # what a run that was cut leaves


class DiskFull(Exception):
    pass


def origin(f):
    """How the manifest names a file: from the installation's folder, which can be moved without converting it all again."""
    p = Path(f)
    return p.relative_to(paths.ROOT).as_posix().lower() if p.is_relative_to(paths.ROOT) else p.as_posix().lower()


class Sources:
    """Where each bundle comes from."""

    def __init__(self, cdn, rotation=None, client=paths.CLIENT):
        d = paths.read_cdn(Path(cdn))
        self.client, self.originals = client, client / "AssetBundles"
        self.mods = {k.lower(): v for k, v in d["overrides"].items() if not k.lower().startswith(SKIP)}
        self.active = json.loads(Path(rotation).read_text(encoding="utf-8")).get("active") if rotation else None
        own = Path(d["rotations"]) / self.active / "bundles" if d.get("rotations") and self.active else None
        # a rotation without art of its own has no folder; one the pack doesn't know is another matter
        if own and not own.parent.is_dir():
            raise Stop(f"the client pack has no rotation {self.active}: the server and the pack have to be of the same release")
        lost = [f for f in self.mods.values() if not (m := measure(f)) or not m[1]]
        if lost:
            raise Stop(f"{len(lost)} files of the client pack are missing or empty: " + ", ".join(lost[:5]))
        self.rotation = {n: x for n, x in walk(own).items() if not n.startswith(SKIP)} if own and own.is_dir() else {}

    def changing(self):
        """The ones that can change without a new version of the game."""
        return self.rotation.keys() | self.mods.keys()

    @functools.cached_property
    def official(self):
        """Every name in the lists of the client."""
        return {row[0].lower() for f in self.client.glob("hashes*.csv") for row in csv.reader(f.read_text(encoding="utf-8-sig").splitlines())}

    def find(self, n):
        if n in self.rotation:
            return measure(self.rotation[n][0])
        if n in self.mods:
            return measure(self.mods[n])
        m = measure(self.originals / n)
        if not m and n in self.official:
            raise Stop(f"{n} is not in {shown(self.originals)}: setup client brings it back")
        return m

    def everything(self, only=None):
        """name -> (file, size, time) of the whole game."""
        r = {n: x for n, x in walk(self.originals).items() if not n.startswith(SKIP)}
        # taking what isn't there as retired would delete what is already converted
        lost = [n for n in self.official - r.keys() if not n.startswith(SKIP) and (not only or n.split("/")[0] in only)]
        if lost or not self.official:
            raise Stop(f"the client in {shown(self.client)} is not whole ({len(lost) or 'all its'} files missing): run setup client first")
        r.update({n: measure(f) for n, f in self.mods.items()})
        r.update(self.rotation)
        folders = {n[:i] for n in r for i, c in enumerate(n) if c == "/"}
        hidden = [n for n in r if n in folders]
        if hidden:
            raise Stop("a bundle has the name of a folder of others: " + ", ".join(hidden[:5]))
        return r

    def is_original(self, name):
        """Of the client, not of a mod."""
        return name.startswith(origin(self.originals) + "/")


class Store:
    """The bundles already converted, and their manifest. The only one that knows how they are kept."""

    OWN = {"manifest.db", "manifest.db-journal", "lock", "list.txt"}

    def __init__(self, folder):
        self.folder = Path(folder)

    @contextlib.contextmanager
    def opened(self):
        with paths.alone(self.folder / "lock"):
            self.db = sqlite3.connect(self.folder / "manifest.db")
            self.db.execute("create table if not exists done(name text primary key, origin text, size int, time int, error text)")
            self.db.execute("create table if not exists about(key text primary key, value text)")
            try:
                said = subprocess.run([str(paths.CONVERTER), "--version"], capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout.strip()
            except FileNotFoundError:
                self.db.close()
                raise Stop(f"{shown(paths.CONVERTER)} is missing: it comes in the release (INSTALL.md, step 1)") from None
            self.version = int(said)
            self.other_converter = self.db.execute("pragma user_version").fetchone()[0] not in (0, self.version)
            try:
                yield self
                self.db.commit()
            finally:
                self.db.close()

    def redo(self):
        """Another version of the converter made it: nothing is good (nor, if this is cut, what is still to do)."""
        self.db.execute("update done set error=?", (HALF_DONE,))

    def seal(self):
        self.db.execute(f"pragma user_version={self.version}")
        self.db.commit()

    def rows(self):
        return {r[0]: r[1:] for r in self.db.execute("select name, origin, size, time, error from done")}

    def about(self, key):
        r = self.db.execute("select value from about where key=?", (key,)).fetchone()
        return r and r[0]

    def set_about(self, key, value):
        self.db.execute("insert or replace into about values(?,?)", (key, value))

    def target(self, n):
        return (self.folder / n).as_posix()

    def present(self):
        return walk(self.folder).keys()

    def has(self, n):
        return (self.folder / n).is_file()

    def note(self, n, m, error=None):
        self.db.execute("insert or replace into done values(?,?,?,?,?)", (n, origin(m[0]), *m[1:], error))

    def remove(self, n):
        (self.folder / n).unlink(missing_ok=True)
        self.db.execute("delete from done where name=?", (n,))

    def write_list(self):
        """list.txt: every name there is. The game reads it to know what it has without asking the disk."""
        names = sorted(r[0] for r in self.db.execute("select name from done where error is null"))
        paths.write(self.folder / "list.txt", "\n".join(names).encode())
        return len(names)


def convert(pairs, threads):
    """Gives the pairs (source, target) to converter.exe and yields (target, error)."""
    with tempfile.TemporaryFile("w+", encoding="utf-8", newline="\n") as f:
        f.writelines(f"{Path(s).as_posix()}\t{t}\n" for s, t in pairs)
        f.seek(0)
        p = subprocess.Popen([str(paths.CONVERTER), str(threads)], stdin=f, stdout=subprocess.PIPE, text=True, encoding="utf-8")
        try:
            for line in p.stdout:
                state, target, detail = line.rstrip("\n").split("\t")
                yield target, (detail or state) if state == "fail" else None
        except BaseException:  # also when nobody reads this any more
            p.kill()
            p.wait()
            raise
        finally:
            p.stdout.close()
        code = p.wait()
    if code == 3:
        raise DiskFull
    if code:
        raise RuntimeError(f"converter.exe ended with {code}")


def lz4(b):
    """One small LZ4 block (the list of blocks of a bundle)."""
    r, p = bytearray(), 0

    def length(n):
        nonlocal p
        while n >= 15:
            x, p = b[p], p + 1
            n += x
            if x < 255:
                break
        return n
    while True:
        token, p = b[p], p + 1
        n = length(token >> 4)
        r += b[p:p + n]
        p += n
        if p >= len(b):
            return bytes(r)
        back, p = struct.unpack_from("<H", b, p)[0], p + 2
        for _ in range(length(token & 15) + 4):
            r.append(r[-back])


def unity_lzma(b, size):
    p, dictionary = struct.unpack_from("<BI", b)
    f = dict(id=lzma.FILTER_LZMA1, dict_size=dictionary, lc=p % 9, lp=p // 9 % 5, pb=p // 45)
    return lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[f]).decompress(b[5:], size)


def without_lzma(b):
    """The same bundle with its LZMA blocks opened, so that the game doesn't open them at every start."""
    q = b.index(0, b.index(0, 12) + 1) + 1
    _, ci, ui, flags = struct.unpack_from(">QIII", b, q)
    p = q + 20
    if struct.unpack_from(">I", b, 8)[0] >= 7:
        p = p + 15 & ~15
    if flags & 0x80:
        raise ValueError("the list of blocks is at the end")
    info, p = b[p:p + ci], p + ci
    info = {0: bytes, 1: lambda x: unity_lzma(x, ui), 2: lz4, 3: lz4}[flags & 0x3f](info)
    if flags & 0x200:
        p = p + 15 & ~15
    new, data = bytearray(info), []
    for i in range(struct.unpack_from(">I", info, 16)[0]):
        u, c, how = struct.unpack_from(">IIH", info, 20 + i * 10)
        piece, p = b[p:p + c], p + c
        if how & 0x3f == 1:
            piece, how = unity_lzma(piece, u), how & ~0x3f
            struct.pack_into(">IIH", new, 20 + i * 10, u, u, how)
        data.append(piece)
    head = b[:q] + struct.pack(">QIII", 0, len(new), len(new), 0x40 | 0x200)
    r = bytearray(head + bytes(-len(head) % 16) + new)
    r += bytes(-len(r) % 16) + b"".join(data)
    struct.pack_into(">Q", r, q, len(r))
    return r


def scripts(source, target):
    """The bundle of the game's Lua comes scrambled. The game's own code opens it, from the copy of whoever installs this;
    it is kept open, and Native.dll takes it as it is."""
    opened, done = (Path(f"{target}.{x}") for x in ("open", "done"))
    try:
        opened.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([str(paths.PATCHER), "--unscramble", str(paths.DLL_BASE / "azurlane.references.dll"), str(source), str(opened)], check=True, capture_output=True)
        opened.write_bytes(without_lzma(opened.read_bytes()))
        for _, error in convert([(opened, done.as_posix())], 1):
            if error:
                return error
        done.replace(target)
        return None
    except FileNotFoundError:
        raise Stop(f"{shown(paths.PATCHER)} is missing: it comes in the release (INSTALL.md, step 1)") from None
    except subprocess.CalledProcessError as x:
        return "patcher.exe: " + (x.stderr or x.stdout).decode("utf-8", "replace").strip()
    except (ValueError, IndexError, KeyError, struct.error, lzma.LZMAError) as x:
        return f"the bundle of the scripts: {x!r}"
    finally:
        for f in (opened, done):
            f.unlink(missing_ok=True)


def link(store, earlier, missing):
    """What another store already has converted from the same file is linked. Yields the names."""
    old = earlier.rows()
    for n, m in missing.items():
        f = old.get(n)
        if f and not f[3] and f[1:3] == m[1:] and earlier.has(n):
            t = Path(store.target(n))
            t.parent.mkdir(parents=True, exist_ok=True)
            t.unlink(missing_ok=True)
            os.link(earlier.target(n), t)
            store.note(n, m)
            yield n


def update(store, sources, fast=False, threads=8, only=None, say=print, earlier=None):
    """Leaves the store as the sources are. Returns {name: error} of what could not be done."""
    if store.other_converter:
        store.redo()
    store.seal()
    rows = store.rows()

    def current(n, m):
        f = rows.get(n)
        return bool(f and not f[3] and f[1:3] == m[1:] and f[0] == origin(m[0]))

    if fast:
        wants = {n: sources.find(n) for n in sources.changing() | {n for n, f in rows.items() if f[3] or not sources.is_original(f[0])}}
        missing = {n: m for n, m in wants.items() if m and not (current(n, m) and store.has(n))}
    else:
        wants, present = sources.everything(only), store.present()
        # what a folder's listing says can be old when the file has several names: it is measured
        missing = {n: measure(m[0]) for n, m in wants.items() if n not in present or not current(n, m)}
        missing = {n: m for n, m in missing.items() if n not in present or not current(n, m)}
        others = present - wants.keys() - rows.keys() - store.OWN
        cut = {n for n in others if LEFTOVER.search(n)}
        for n in cut:
            store.remove(n)
        if cut:
            say(f"{len(cut)} half-written files of a run that was cut, deleted")
        # what this program didn't put there isn't deleted: the game leaves the server's tables in its overlay
        others = sorted(n for n in others - cut if not n.startswith(SKIP))
        if others:
            say(f"{len(others)} files are not of this program and stay: " + ", ".join(others[:5]))
        wants.update({n: None for n in rows.keys() - wants.keys()})
    if only:
        wants, missing = ({n: m for n, m in d.items() if n.split("/")[0] in only} for d in (wants, missing))
    retired = [n for n, m in wants.items() if m is None and n in rows]
    for n in retired:
        store.remove(n)
    # if this is cut, what was half done is done again even if later it comes from somewhere else
    for n, m in missing.items():
        store.note(n, m, HALF_DONE)
    store.db.commit()
    if earlier:
        linked = set(link(store, earlier, missing))
        say(f"{len(linked)} the same as in the other folder")
        missing = {n: m for n, m in missing.items() if n not in linked}
    if missing or retired:
        say(f"{len(missing)} to convert, {len(retired)} retired")
    order = sorted(missing, key=lambda n: (ORDER.index(n.split("/")[0]) if n.split("/")[0] in ORDER else 99, n))
    errors, count, start, said = {}, 0, time.time(), time.time()

    def finish(n, error):
        nonlocal count, said
        store.note(n, missing[n], error)
        count += 1
        if error:
            errors[n] = error
            say(f"FAILED {n}: {error}")
        if time.time() - said > 15 or count == len(order):
            store.db.commit()
            said, rate = time.time(), count / max(0.001, time.time() - start)
            say(f"{time.strftime('%H:%M:%S')} {count}/{len(order)}, {rate:.0f} a second, {(len(order) - count) / rate / 60:.0f} min left")

    try:
        if "scripts64" in missing:
            finish("scripts64", scripts(missing["scripts64"][0], store.target("scripts64")))
        pairs = {store.target(n): n for n in order if n != "scripts64"}
        if pairs:
            for t, error in convert([(missing[n][0], t) for t, n in pairs.items()], threads):
                finish(pairs[t], error)
    finally:
        if missing or retired or earlier or not store.has("list.txt"):
            store.write_list()
        store.db.commit()
    return errors


def unfinished():
    """The names of the game, and of the mods, that are not converted, or failed."""
    sources = Sources(paths.cdn_config())
    with Store(paths.BUNDLES).opened() as store:
        done = {n for n, row in store.rows().items() if not row[3]}
    return sorted(n for n in (sources.official | sources.mods.keys()) - done if not n.startswith(SKIP))


def main(argv=None):
    p = argparse.ArgumentParser(description="The game's bundles, converted for Windows.")
    p.add_argument("--fast", action="store_true", help="only what can change without a new version of the game")
    p.add_argument("--threads", type=int, default=min(os.cpu_count() or 8, 8))
    p.add_argument("--only", type=lambda s: s.lower().split(","), help="only these folders of the client")
    p.add_argument("--out", type=Path, default=paths.BUNDLES)
    p.add_argument("--from", dest="earlier", type=Path, help="another converted folder: what is the same is linked")
    p.add_argument("--cdn", type=Path, help="another local_cdn.json")
    p.add_argument("--rotation", type=Path, help="an event_rotation.json, to have here its art too")
    a = p.parse_args(argv)
    start = time.time()
    try:
        with Store(a.out).opened() as store, Store(a.earlier).opened() if a.earlier else contextlib.nullcontext() as earlier:
            if a.fast and (store.other_converter or not store.about("client")):
                print("the whole conversion is missing: run it without --fast")
                return 2
            sources = Sources(paths.cdn_config(a.cdn), a.rotation)
            errors = update(store, sources, a.fast, a.threads, a.only, lambda x: print(x, flush=True), earlier)
            if not (a.fast or a.only or errors):
                store.set_about("client", versions.CLIENT)
    except DiskFull:
        print("the disk is full: what is done stays; make room and run it again")
        return 3
    print(f"rotation {sources.active or '-'}, {len(sources.mods)} mods; {len(errors)} failed; {time.time() - start:.1f} s", flush=True)
    return 1 if errors else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Stop as x:
        print(x)
        raise SystemExit(1) from None
    except KeyboardInterrupt:
        raise SystemExit("stopped: run the same command to go on") from None
