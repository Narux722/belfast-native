r"""The download of the game's files, against a CDN of this PC: what comes from where, cuts, broken files, a new version.

  python -I checks\test_client.py
"""
import contextlib
import hashlib
import http.server
import io
import json
import re
import shutil
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import client  # noqa: E402
import paths  # noqa: E402
import versions  # noqa: E402


def md5(b):
    return hashlib.md5(b).hexdigest()


class Cdn(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    files, cut, wrong, asked = {}, set(), set(), []

    def do_GET(self):
        name, start = self.path.rsplit("/", 1)[1], int(m[1]) if (m := re.match(r"bytes=(\d+)-", self.headers.get("Range", ""))) else 0
        self.asked.append((name, start))
        b = self.files.get(name)
        if b is None:
            self.send_response(404)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if name in self.wrong:
            self.wrong.discard(name)
            b = bytes(len(b))
        b = b[start:]
        self.send_response(206 if start else 200)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        if name in self.cut:
            self.cut.discard(name)
            self.wfile.write(b[:len(b) // 2])
            self.wfile.flush()
            self.close_connection = True
            return
        self.wfile.write(b)

    def log_message(self, *a):
        pass


class Client(unittest.TestCase):
    def setUp(self):
        self.d = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d, ignore_errors=True)
        s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Cdn)
        threading.Thread(target=s.serve_forever, daemon=True).start()
        self.addCleanup(s.server_close)
        self.addCleanup(s.shutdown)
        self.address = f"http://127.0.0.1:{s.server_port}"
        Cdn.files, Cdn.cut, Cdn.wrong, Cdn.asked = {}, set(), set(), []
        self.game = {"ui/obb": b"in the obb" * 9, "ui/Same": b"0123456789", "cue/a": b"a" * 3_000_000, "cue/b": b"bb" * 40, "cue/twin": b"bb" * 40, "bg/c": b"c" * 77}
        with zipfile.ZipFile(self.d / "game.obb", "w") as z:
            z.writestr(versions.OBB_ENTRY + "ui/obb.ys", self.game["ui/obb"])
            z.writestr(versions.OBB_ENTRY + "ui/same.ys", b"9876543210")  # the same size and other contents
            z.writestr(versions.OBB_ENTRY + "ui/old.ys", b"the lists no longer name it")
        self.publish("one")

    def publish(self, tag):
        """A version: its lists and its files, in the CDN, and the server that pins it."""
        az, cv = (f"${g}hash${versions.CLIENT.replace('.', '$')}${tag}" for g in ("az", "cv"))
        for name, mine in ((az, lambda n: not n.startswith("cue/")), (cv, lambda n: n.startswith("cue/"))):
            Cdn.files[name] = "".join(f"{n},{len(b)},{md5(b)}\r\n" for n, b in self.game.items() if mine(n)).encode()
        Cdn.files.update({md5(b): b for b in self.game.values()})
        self.pin = self.d / "server/data/EN/server/version_pin.json"
        paths.write(self.pin, json.dumps({"pin": True, "replies": {"72/0": {"version": [az, cv, "count-1"]}}}).encode())

    def update(self, **more):
        with contextlib.redirect_stdout(io.StringIO()) as said:
            r = client.update(out=self.d / "client", pin=self.pin, obb=self.d / "game.obb", address=self.address, threads=3, **more)
        self.said = said.getvalue()
        return r

    def here(self):
        root = self.d / "client/AssetBundles"
        return {f.relative_to(root).as_posix(): f.read_bytes() for f in root.rglob("*") if f.is_file()}

    def asked(self):
        r, Cdn.asked = [n for n, _ in Cdn.asked if "$" not in n], []
        return sorted(r)

    def test_whole_and_again(self):
        self.assertEqual(self.update(), 0)
        self.assertEqual(self.here(), self.game)
        self.assertNotIn(md5(self.game["ui/obb"]), self.asked())
        self.assertEqual((self.d / "client/version.txt").read_text(), versions.CLIENT)
        self.assertEqual(self.update(), 0)
        self.assertEqual(self.asked(), [])

    def test_the_same_contents_are_downloaded_once(self):
        self.update()
        self.assertEqual(self.asked().count(md5(self.game["cue/b"])), 1)

    def test_only_counting(self):
        self.assertEqual(self.update(dry_run=True), 6)
        self.assertEqual((self.here(), self.asked()), ({}, []))
        self.assertIn("to download from", self.said)

    def test_a_connection_that_is_cut_goes_on_from_there(self):
        big = md5(self.game["cue/a"])
        Cdn.cut.add(big)
        self.assertEqual(self.update(), 0)
        self.assertEqual(self.here(), self.game)
        starts = [s for n, s in Cdn.asked if n == big]
        self.assertEqual((len(starts), starts[0]), (2, 0))
        self.assertGreater(starts[1], 1_000_000)

    def test_a_file_that_arrives_broken(self):
        Cdn.wrong.add(md5(self.game["bg/c"]))
        self.assertEqual(self.update(), 0)
        self.assertEqual(self.here(), self.game)

    def test_what_the_cdn_no_longer_has(self):
        lost = Cdn.files.pop(md5(self.game["bg/c"]))
        self.assertEqual(self.update(), 1)
        self.assertIn("FAILED bg/c: the CDN answers 404", self.said)
        self.assertFalse((self.d / "client/version.txt").exists())
        Cdn.files[md5(lost)] = lost
        self.asked()
        self.assertEqual(self.update(), 0)
        self.assertEqual(self.asked(), [md5(lost)])

    def test_a_new_version_downloads_only_what_changed(self):
        self.update()
        self.asked()
        times = {n: (self.d / "client/AssetBundles" / n).stat().st_mtime_ns for n in self.game}
        self.game["bg/c"] = b"d" * 77  # of the same size
        self.game["bg/new"] = b"new"
        del self.game["cue/b"]
        self.publish("two")
        self.assertEqual(self.update(), 0)
        self.assertEqual(self.here(), self.game)
        self.assertEqual(self.asked(), sorted(md5(self.game[n]) for n in ("bg/c", "bg/new")))
        for n in ("ui/obb", "ui/Same", "cue/a", "cue/twin"):
            self.assertEqual((self.d / "client/AssetBundles" / n).stat().st_mtime_ns, times[n], n)

    def test_from_this_pc(self):
        """Another client folder, and the server's mirror, where the files are named by their md5."""
        other, mirror = self.d / "other", self.d / "mirror"
        paths.write(other / "AssetBundles/cue/a", self.game["cue/a"])
        paths.write(other / "AssetBundles/bg/c", b"x" * 77)  # of the same size, and it isn't
        paths.write(mirror / "android/resource" / md5(self.game["cue/b"]), self.game["cue/b"])
        self.assertEqual(self.update(others=[other], mirror=mirror), 0)
        self.assertEqual(self.here(), self.game)
        self.assertEqual(self.asked(), sorted(md5(self.game[n]) for n in ("bg/c", "ui/Same")))
        self.assertTrue((self.d / "client/AssetBundles/cue/a").samefile(other / "AssetBundles/cue/a"))
        self.assertEqual((other / "AssetBundles/bg/c").read_bytes(), b"x" * 77)

    def test_files_put_there_by_hand_are_checked(self):
        paths.write(self.d / "client/AssetBundles/cue/a", self.game["cue/a"])
        paths.write(self.d / "client/AssetBundles/bg/c", b"x" * 77)
        self.assertEqual(self.update(), 0)
        self.assertEqual(self.here(), self.game)
        self.assertNotIn(md5(self.game["cue/a"]), self.asked())

    def test_the_server_is_of_another_version(self):
        paths.write(self.pin, json.dumps({"pin": True, "replies": {"72/0": {"version": ["$azhash$9$9$99$x"]}}}).encode())
        with self.assertRaisesRegex(paths.Stop, "9.9.99"):
            self.update()

    def test_a_list_with_a_strange_name(self):
        Cdn.files[f"$azhash${versions.CLIENT.replace('.', '$')}$one"] = f"../../out,3,{md5(b'out')}\r\n".encode()
        with self.assertRaisesRegex(paths.Stop, "strange line"):
            self.update()


if __name__ == "__main__":
    unittest.main()
