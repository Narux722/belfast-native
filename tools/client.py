r"""The official client, whole, to convert it for Windows: what the OBB brings, and the rest from the game's official
CDN, each file with the md5 its version's lists give. No emulator is needed.

  python -I tools\client.py [--dry-run] [--threads 8] [--only ui/,cue/] [--from <folder>]

It can be stopped and run again: it goes on from where it was, also in the middle of a file. With a new version of the
game only what changed is downloaded, and the files that didn't change stay as they are, so bundles.py doesn't convert
them again.

Before going to the CDN it looks for each file in the client pack's mirror, where the server keeps what it downloads for
an Android client, and in the folder --from names: another client folder, or files named by their md5. What is found
there is linked, not copied. --dry-run only counts. Exit code 1: something didn't arrive; run it again.
"""
import argparse
import contextlib
import csv
import hashlib
import http.client
import json
import os
import shutil
import sqlite3
import ssl
import subprocess
import sys
import threading
import time
import urllib.parse
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import paths  # noqa: E402
import versions  # noqa: E402
from paths import Stop, shown  # noqa: E402

CDN = "https://blhxusstatic.yo-star.com"
# the group of a hash list -> the name of its file beside the client
LISTS = {"az": "hashes", "cv": "hashes-cv", "l2d": "hashes-live2d", "pic": "hashes-pic", "bgm": "hashes-bgm",
         "painting": "hashes-painting", "manga": "hashes-manga", "cipher": "hashes-cipher", "dorm": "hashes-dorm",
         "map": "hashes-map"}
GONE = (403, 404, 410)


def md5_of(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "md5").hexdigest()


class Cdn:
    """Downloads over a few connections that stay open: there are sixty thousand small files."""

    def __init__(self, address):
        u = urllib.parse.urlsplit(address)
        self.secure, self.host, self.base = u.scheme == "https", u.netloc, u.path.rstrip("/")
        self.mine, self.stop, self.lock, self.warmed = threading.local(), threading.Event(), threading.Lock(), False
        self.context, self.opened = ssl.create_default_context() if self.secure else None, []

    def warm(self):
        """A Windows just installed doesn't have every root certificate: it fetches one the first time one of its own
        programs needs it, and Python isn't one. curl.exe, which comes with Windows, is."""
        with self.lock:
            if not self.warmed:
                self.warmed = True
                subprocess.run(["curl.exe", "-sS", "-o", "NUL", "--max-time", "30", f"https://{self.host}/"], capture_output=True)
                self.context = ssl.create_default_context()

    def request(self, path, start=0):
        c = getattr(self.mine, "connection", None)
        if c is None:
            c = http.client.HTTPSConnection(self.host, timeout=60, context=self.context) if self.secure else http.client.HTTPConnection(self.host, timeout=60)
            self.mine.connection = c
            self.opened.append(c)
        c.request("GET", self.base + path, headers={"User-Agent": "Mozilla/5.0", **({"Range": f"bytes={start}-"} if start else {})})
        return c.getresponse()

    def drop(self):
        c, self.mine.connection = getattr(self.mine, "connection", None), None
        if c:
            c.close()

    def close(self):
        for c in self.opened:
            c.close()

    def get(self, path, part, tries=6):
        """Downloads into the file `part`, after what an earlier try left in it. Returns what went wrong, or None."""
        problem = None
        for n in range(tries):
            if n and self.stop.wait(min(30, 1 << n)) or self.stop.is_set():
                return "stopped"
            have = part.stat().st_size if part.exists() else 0
            try:
                r = self.request(path, have)
                if r.status == 416:  # what was there is already the whole file, or something else
                    r.read()
                    return None
                if r.status not in (200, 206):
                    r.read()
                    problem = f"the CDN answers {r.status}"
                    if r.status in GONE:
                        return problem
                    continue
                with open(part, "ab" if r.status == 206 else "wb") as f:
                    while piece := r.read(1 << 20):
                        f.write(piece)
                        if self.stop.is_set():
                            self.drop()
                            return "stopped"
                if r.length:  # it was cut without an error
                    raise ConnectionError("the connection was cut")
                return None
            except ssl.SSLCertVerificationError as x:
                problem = str(x)
                self.drop()
                self.warm()
            except (OSError, http.client.HTTPException) as x:
                if isinstance(x, OSError) and x.errno == 28:  # no space left
                    raise
                problem = str(x) or type(x).__name__
                self.drop()
        return problem


class Record:
    """Which file each one on the disk is, checked once: without it, knowing whether 40 GB are the right ones means
    reading them. Size and time tell whether it is still the one that was checked."""

    def __init__(self, path):
        path.parent.mkdir(parents=True, exist_ok=True)
        self.db = sqlite3.connect(path)
        self.db.execute("create table if not exists files(name text primary key, md5 text, size int, time int)")
        self.rows = {n: tuple(x) for n, *x in self.db.execute("select name, md5, size, time from files")}

    def note(self, name, md5, file):
        s = os.stat(file)
        self.rows[name] = (md5, s.st_size, s.st_mtime_ns)
        self.db.execute("insert or replace into files values(?,?,?,?)", (name, md5, s.st_size, s.st_mtime_ns))

    def close(self):
        self.db.commit()
        self.db.close()

    def is_that(self, name, md5, size, time_ns):
        return self.rows.get(name) == (md5, size, time_ns)


class Progress:
    def __init__(self, what, files, size):
        self.what, self.files, self.size, self.n, self.done, self.start, self.said = what, files, size, 0, 0, time.time(), time.time()

    def add(self, size):
        self.n += 1
        self.done += size
        if time.time() - self.said > 10 or self.n == self.files:
            self.said, rate = time.time(), self.done / max(0.001, time.time() - self.start)
            left = (self.size - self.done) / max(1, rate) / 60
            print(f"  {self.what}: {self.n}/{self.files}, {self.done / 1e9:.1f} of {self.size / 1e9:.1f} GB, {rate / 1e6:.0f} MB/s, {left:.0f} min left", flush=True)


def read_list(name, body):
    """name in lower case -> (name, size, md5) of one hash list."""
    r = {}
    for row in csv.reader(body.decode("utf-8-sig").splitlines()):
        n, size, md5 = row[:3]
        if ".." in n or ":" in n or n.startswith(("/", "\\")) or len(md5) != 32:
            raise Stop(f"strange line in the list {name}: {row}")
        r[n.lower()] = (n, int(size), md5)
    return r


def get_lists(pin, cdn, mirror, partial):
    """file name -> contents of the hash lists the server pins. The client pack brings them."""
    names = versions.pinned_lists(json.loads(pin.read_text(encoding="utf-8")))
    version = versions.of_lists(names)
    if not version:
        raise Stop(f"{shown(pin)} pins no version of the game: the server's own files have it pinned")
    if version != versions.CLIENT:
        raise Stop(f"the server in {shown(pin.parents[3])} is for version {version} of the game, and this one is made for {versions.CLIENT}: update both")
    r = {}
    for name in names:
        f = mirror and mirror / "android/hash" / name
        if f and f.is_file():
            body = f.read_bytes()
        else:
            part = partial / "list"
            part.unlink(missing_ok=True)
            if problem := cdn.get("/android/hash/" + urllib.parse.quote(name, safe="$"), part):
                raise Stop(f"the list {name} of the game's files did not arrive: {problem}")
            body = part.read_bytes()
            part.unlink()
        r[LISTS[name.split("$")[1].removesuffix("hash")] + ".csv"] = body
    if not r.get("hashes.csv"):
        raise Stop("the main list of the game's files is empty")
    return r


def place(source, target):
    """The same file under another name; on another disk, a copy."""
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp = target.with_name(target.name + ".tmp")
    tmp.unlink(missing_ok=True)
    try:
        os.link(source, tmp)
    except OSError:
        shutil.copy2(source, tmp)
    tmp.replace(target)


def find_obb(downloads=paths.DOWNLOADS):
    size = next(d["size"] for d in versions.DOWNLOADS if d["id"] == "obb")
    f = next((f for f in sorted(downloads.glob("*")) if f.is_file() and f.stat().st_size == size), None)
    if not f:
        raise Stop(f"the game's OBB is not in {shown(downloads)}: setup check tells which one it is")
    return f


def update(out=paths.CLIENT, pin=paths.SERVER_DATA / "version_pin.json", obb=None, address=CDN, threads=8, only=(), others=(), mirror=None, dry_run=False):
    """Leaves in `out` the client the pin names. Returns how many files are missing."""
    if not pin.is_file():
        raise Stop(f"the server is not in {shown(paths.SERVER)}: see INSTALL.md, step 3")
    with contextlib.closing(Cdn(address)) as cdn, contextlib.closing(Record(out / "files.db")) as record:
        return bring(out, pin, obb, cdn, record, threads, only, others, mirror, dry_run)


def bring(out, pin, obb, cdn, record, threads, only, others, mirror, dry_run):
    root, partial = out / "AssetBundles", out / "partial"
    partial.mkdir(parents=True, exist_ok=True)
    lists = get_lists(pin, cdn, mirror, partial)
    everything = {}
    for name, body in lists.items():
        everything.update(read_list(name, body))
    wanted = {n: x for n, x in everything.items() if n.startswith(tuple(only) or "")}

    there = paths.walk(root)
    good = {n for n, (_, _, md5) in wanted.items() if n in there and record.is_that(n, md5, *there[n][1:])}
    unsure = [n for n, (_, size, _) in wanted.items() if n in there and n not in good and there[n][1] == size]
    if unsure:  # put there by hand, or the record was lost
        print(f"checking {len(unsure)} files that were already in {shown(root)}", flush=True)
        bar = Progress("checked", len(unsure), sum(wanted[n][1] for n in unsure))
        with ThreadPoolExecutor(threads) as pool:
            for n, md5 in zip(unsure, pool.map(lambda n: md5_of(there[n][0]), unsure)):
                if md5 == wanted[n][2]:
                    record.note(n, md5, there[n][0])
                    good.add(n)
                bar.add(wanted[n][1])
        record.db.commit()
    missing = {n: x for n, x in wanted.items() if n not in good}

    # where each one is at hand, by size; the md5 is looked at when it is taken
    folders = [f / "AssetBundles" if (f / "AssetBundles").is_dir() else f for f in others]

    def at_hand(x):
        name, size, md5 = x
        places = [f / n for f in folders for n in (name, md5)] + ([mirror / "android/resource" / md5] if mirror else [])
        return [f for f in places if (m := paths.measure(f)) and m[1] == size]
    near = {n: f for n, x in missing.items() if (f := at_hand(x))}
    far = {n: x for n, x in missing.items() if n not in near}
    with zipfile.ZipFile(obb or find_obb()) as z:
        pre = versions.OBB_ENTRY
        entries = {i.filename[len(pre):].removesuffix(".ys").lower(): i for i in z.infolist() if i.filename.startswith(pre) and not i.is_dir()}
        packed = {n: entries[n] for n, x in far.items() if n in entries and entries[n].file_size == x[1]}

        def total(names):
            return f"{len(names)} files, {sum(missing[n][1] for n in names) / 1e9:.2f} GB"
        print(f"the game {versions.CLIENT}: {len(wanted)} files; {len(good)} already here\n"
              f"  from the OBB: {total(packed)}\n  from this PC: {total(near)}\n"
              f"  to download from {cdn.host}: {total(far.keys() - packed.keys())}", flush=True)
        if dry_run:
            return len(missing)

        # from here on, until everything is here, the folder is neither one version nor the other
        (out / "version.txt").unlink(missing_ok=True)
        for name, body in lists.items():
            paths.write(out / name, body)
        if packed:
            bar = Progress("from the OBB", len(packed), sum(missing[n][1] for n in packed))
            for n in sorted(packed, key=lambda n: packed[n].header_offset):
                d = z.read(packed[n])
                if hashlib.md5(d).hexdigest() == missing[n][2]:  # the same size and other contents: the list's is the good one
                    paths.write(root / missing[n][0], d)
                    record.note(n, missing[n][2], root / missing[n][0])
                    del far[n]
                bar.add(len(d))
            record.db.commit()

    def take(n):
        name, _, md5 = missing[n]
        f = next((f for f in near[n] if md5_of(f) == md5), None)
        if f:
            place(f, root / name)
        return bool(f)
    if near:
        bar = Progress("from this PC", len(near), sum(missing[n][1] for n in near))
        with ThreadPoolExecutor(threads) as pool:
            for n, ok in zip(near, pool.map(take, near)):
                if ok:
                    record.note(n, missing[n][2], root / missing[n][0])
                else:
                    far[n] = missing[n]
                bar.add(missing[n][1])
        record.db.commit()

    # the same contents under several names are downloaded once
    by_md5 = {}
    for n, (_, size, md5) in far.items():
        by_md5.setdefault(md5, (size, []))[1].append(n)

    def download(item):
        md5, (_, names) = item
        part = partial / md5
        for _ in range(2):
            if problem := cdn.get("/android/resource/" + md5, part):
                return problem
            if md5_of(part) == md5:
                for n in names[1:]:
                    (root / missing[n][0]).parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(part, root / missing[n][0])
                first = root / missing[names[0]][0]
                first.parent.mkdir(parents=True, exist_ok=True)
                part.replace(first)
                return None
            part.unlink()
        return "it arrived with another md5"
    failed = []
    if by_md5:
        bar, pool, saved = Progress("downloaded", len(by_md5), sum(s for s, _ in by_md5.values())), ThreadPoolExecutor(threads), time.time()
        try:
            for (md5, (size, names)), problem in zip(by_md5.items(), pool.map(download, by_md5.items())):
                for n in names:
                    if problem:
                        failed.append(n)
                        print(f"  FAILED {n}: {problem}", flush=True)
                    else:
                        record.note(n, md5, root / missing[n][0])
                bar.add(size)
                if time.time() - saved > 5:
                    record.db.commit()
                    saved = time.time()
        except BaseException:  # also Ctrl-C: what each connection was at stays in partial\, to go on from there
            cdn.stop.set()
            raise
        finally:
            pool.shutdown(cancel_futures=True)
            record.db.commit()

    if not only:
        # the game deletes what its lists no longer name; so does this, once the rest is here
        gone = [f for n, (f, _, _) in paths.walk(root).items() if n not in everything]
        if gone and not failed:
            for f in gone:
                os.unlink(f)
            print(f"  {len(gone)} files the game no longer has, deleted")
        if not failed:
            shutil.rmtree(partial, ignore_errors=True)
            paths.write(out / "version.txt", versions.CLIENT.encode())
    print(f"{len(failed)} failed" + ("" if not failed else ": run it again. If the same ones go on failing, the official CDN no longer has them"), flush=True)
    return len(failed)


def pack_mirror():
    """Where the server keeps what it downloads for an Android client, if it does."""
    try:
        m = paths.read_cdn(paths.cdn_config()).get("mirror")
    except Stop:
        return None
    return Path(m) if m and Path(m).is_dir() else None


def main(argv=None):
    p = argparse.ArgumentParser(description="The official client, whole: from the OBB and from the game's official CDN.")
    p.add_argument("--dry-run", action="store_true", help="only count")
    p.add_argument("--threads", type=int, default=8, help="connections at a time")
    p.add_argument("--only", type=lambda s: tuple(s.lower().split(",")), default=(), help="only the files whose name begins like this")
    p.add_argument("--from", dest="others", type=Path, action="append", default=[], help="another client folder, or files named by their md5: what serves is linked instead of downloaded. It can be given more than once")
    p.add_argument("--cdn", default=CDN, help=argparse.SUPPRESS)
    a = p.parse_args(argv)
    if lost := [str(f) for f in a.others if not f.is_dir()]:
        raise Stop(f"{', '.join(lost)}: there is no such folder")
    with paths.alone(paths.CLIENT / "lock"):
        return 1 if update(address=a.cdn, threads=a.threads, only=a.only, others=a.others, mirror=pack_mirror(), dry_run=a.dry_run) and not a.dry_run else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Stop as x:
        raise SystemExit(str(x)) from None
    except KeyboardInterrupt:
        raise SystemExit("stopped: run the same command to go on") from None
