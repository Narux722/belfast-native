r"""The conversion of the game's bundles, kept up to date: mods that come, change and go, rotations, cuts, broken files.

  python -I checks\test_bundles.py

It uses converter.exe and a few small bundles of the client; without them (setup client brings them) it is skipped.
"""
import contextlib
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import bundles  # noqa: E402
import overlay  # noqa: E402
import paths  # noqa: E402
import prepare  # noqa: E402


def small(count):
    """Bundles of the game that weigh little."""
    r = []
    for c in ("skillicon", "props", "squareicon", "medal"):
        for e in sorted(os.scandir(paths.ORIGINALS / c), key=lambda e: e.name) if (paths.ORIGINALS / c).is_dir() else ():
            if e.is_file() and e.stat().st_size < 40000:
                r.append(Path(e.path))
                if len(r) >= count:
                    return r
    raise unittest.SkipTest("the client isn't in client\\")


@unittest.skipUnless(paths.CONVERTER.is_file(), "it needs bin\\converter.exe")
class Incremental(unittest.TestCase):
    def setUp(self):
        self.d = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d, ignore_errors=True)
        self.p = small(6)
        for i, n in enumerate(("ui/a", "ui/b", "ui/c")):
            self.put("client/AssetBundles/" + n, i)
        self.lists("ui/a", "ui/b", "ui/c")
        self.mods, self.active = {}, "r01"
        (self.d / "rotations/r01/bundles").mkdir(parents=True)
        (self.d / "rotations/r02").mkdir(parents=True)
        self.run_it(fast=False)

    def put(self, where, which):
        f = self.d / where
        f.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(self.p[which], f)
        return str(f)

    def lists(self, *names):
        (self.d / "client/hashes.csv").write_text("".join(f"{n},1,{'0' * 32}\n" for n in names), encoding="utf-8")

    def sources(self, kind=bundles.Sources):
        (self.d / "cdn.json").write_text(json.dumps({"overrides": self.mods, "rotations": "rotations"}), encoding="utf-8")
        (self.d / "ev.json").write_text(json.dumps({"active": self.active}), encoding="utf-8")
        return kind(self.d / "cdn.json", self.d / "ev.json", self.d / "client")

    def run_it(self, fast=True, kind=bundles.Sources, out="out"):
        said = []
        with bundles.Store(self.d / out).opened() as s:
            errors = bundles.update(s, self.sources(kind), fast, 2, say=said.append)
        self.list = (self.d / out / "list.txt").read_text(encoding="utf-8").split("\n")
        return errors, said

    def is_from(self, n, which, out="out"):
        """The converted n comes from that bundle."""
        tmp = self.d / "expected"
        self.assertEqual(list(bundles.convert([(self.p[which], tmp.as_posix())], 1)), [(tmp.as_posix(), None)])
        self.assertEqual((self.d / out / n).read_bytes(), tmp.read_bytes(), n)

    def test_a_mod_that_comes_changes_and_goes(self):
        self.assertEqual(self.run_it(), ({}, []))
        self.mods = {"ui/a": self.put("mods/a", 3), "ui/new": self.put("mods/new", 4)}
        self.assertEqual(self.run_it()[0], {})
        self.is_from("ui/a", 3)
        self.is_from("ui/new", 4)
        self.assertIn("ui/new", self.list)
        self.put("mods/a", 5)
        self.run_it()
        self.is_from("ui/a", 5)
        self.mods = {}
        self.run_it()
        self.is_from("ui/a", 0)
        self.assertFalse((self.d / "out/ui/new").exists())
        self.assertEqual(self.list, ["ui/a", "ui/b", "ui/c"])
        self.assertEqual(self.run_it(), ({}, []))

    def test_a_rotation_that_changes(self):
        self.put("rotations/r01/bundles/ui/b", 3)
        self.put("rotations/r02/bundles/ui/c", 4)
        self.mods = {"ui/b": self.put("mods/b", 5)}
        self.run_it()
        self.is_from("ui/b", 3)  # the rotation goes before the mod
        self.active = "r02"
        self.run_it()
        self.is_from("ui/b", 5)
        self.is_from("ui/c", 4)
        self.active = None
        self.run_it()
        self.is_from("ui/c", 2)

    def test_the_overlay_has_only_the_rotation(self):
        self.put("rotations/r01/bundles/ui/b", 3)
        self.mods = {"ui/a": self.put("mods/a", 4)}
        (self.d / "layer/servidor").mkdir(parents=True)
        (self.d / "layer/servidor/tablas").write_bytes(b"the server's tables, which the game leaves there")
        self.run_it(False, overlay.Sources, "layer")
        self.assertEqual(self.list, ["ui/b"])
        self.is_from("ui/b", 3, "layer")
        self.active = "r02"  # it has no art of its own
        self.run_it(False, overlay.Sources, "layer")
        self.assertEqual(self.list, [""])
        self.assertFalse((self.d / "layer/ui/b").exists())
        self.assertTrue((self.d / "layer/servidor/tablas").exists())

    def test_a_cut_in_the_middle(self):
        self.mods = {"ui/a": self.put("mods/a", 3)}
        with contextlib.suppress(KeyboardInterrupt), bundles.Store(self.d / "out").opened() as s:
            original = s.note

            def cut(n, m, error=None):
                if error is None:
                    raise KeyboardInterrupt
                original(n, m, error)
            s.note = cut
            bundles.update(s, self.sources(), True, 1, say=lambda x: None)
        self.is_from("ui/a", 3)  # the file was changed, and the manifest doesn't know
        self.mods = {}
        self.run_it()
        self.is_from("ui/a", 0)

    def test_a_deleted_file_and_rubbish(self):
        (self.d / "out/ui/b").unlink()
        (self.d / "out/ui/x.12.tmp").write_bytes(b"half")
        (self.d / "out/ui/foreign").write_bytes(b"of another")
        said = self.run_it(fast=False)[1]
        self.is_from("ui/b", 1)
        self.assertFalse((self.d / "out/ui/x.12.tmp").exists())
        self.assertTrue((self.d / "out/ui/foreign").exists())  # it only deletes its own, and says so
        self.assertIn("1 half-written files of a run that was cut, deleted", said)
        self.assertIn("1 files are not of this program and stay: ui/foreign", said)
        self.assertNotIn("ui/foreign", self.list)

    def test_a_broken_bundle(self):
        f = self.d / "mods/a"
        f.parent.mkdir()
        f.write_bytes(self.p[3].read_bytes()[:-100])
        self.mods = {"ui/a": str(f)}
        self.assertIn("ui/a", self.run_it()[0])
        self.is_from("ui/a", 0)  # the one there was stays
        self.assertIn("ui/a", self.run_it()[0])  # and it is tried again
        self.put("mods/a", 3)
        self.assertEqual(self.run_it()[0], {})
        self.is_from("ui/a", 3)

    def test_two_at_a_time(self):
        order = []
        with bundles.Store(self.d / "out").opened():
            t = threading.Thread(target=lambda: (self.run_it(), order.append("second")))
            t.start()
            time.sleep(1.2)
            order.append("first")
        t.join()
        self.assertEqual(order, ["first", "second"])

    def test_a_client_that_is_not_whole_deletes_nothing(self):
        """Without this, what is missing would be taken for retired, and hours of conversion deleted."""
        shutil.rmtree(self.d / "client/AssetBundles/ui")
        with self.assertRaisesRegex(paths.Stop, "3 files missing"):
            self.run_it(fast=False)
        self.assertTrue(all((self.d / "out/ui" / n).is_file() for n in "abc"))
        self.assertEqual(self.run_it(), ({}, []))  # playing doesn't need it
        self.mods = {"ui/a": self.put("mods/a", 3)}
        self.run_it()
        self.mods = {}
        with self.assertRaisesRegex(paths.Stop, "ui/a is not in"):
            self.run_it()
        self.is_from("ui/a", 3)

    def test_a_new_version_converts_only_what_changed(self):
        self.put("client/AssetBundles/ui/c", 5)
        (self.d / "client/AssetBundles/ui/b").unlink()
        self.lists("ui/a", "ui/c")
        self.assertIn("1 to convert, 1 retired", self.run_it(fast=False)[1])
        self.is_from("ui/c", 5)
        self.assertEqual(self.list, ["ui/a", "ui/c"])

    def test_a_new_folder_from_an_earlier_one(self):
        self.put("client/AssetBundles/ui/c", 5)
        said = []
        with bundles.Store(self.d / "out").opened() as old, bundles.Store(self.d / "out2").opened() as s:
            self.assertEqual(bundles.update(s, self.sources(), False, 1, say=said.append, earlier=old), {})
        self.assertIn("2 the same as in the other folder", said)
        self.assertTrue((self.d / "out2/ui/a").samefile(self.d / "out/ui/a"))
        self.assertFalse((self.d / "out2/ui/c").samefile(self.d / "out/ui/c"))

    def test_the_installation_was_moved(self):
        """The manifest names the files from the installation's folder: moving it converts nothing again."""
        root = paths.ROOT
        self.addCleanup(setattr, paths, "ROOT", root)
        paths.ROOT = self.d
        self.run_it(fast=False)
        old, new = self.d, self.d.with_name(self.d.name + "-moved")
        self.addCleanup(shutil.rmtree, new, ignore_errors=True)
        shutil.copytree(old, new, copy_function=shutil.copy2)
        paths.ROOT = self.d = new
        self.assertEqual(self.run_it(fast=False), ({}, []))

    def test_a_mod_or_the_rotation_is_missing(self):
        self.mods = {"ui/a": str(self.d / "mods/not-there")}
        with self.assertRaisesRegex(paths.Stop, "not-there"):
            self.run_it()
        self.mods, self.active = {}, "r99"
        with self.assertRaisesRegex(paths.Stop, "r99"):
            self.run_it()

    def test_a_bundle_that_hides_a_folder(self):
        self.mods = {"ui": self.put("mods/ui", 3)}
        with self.assertRaisesRegex(paths.Stop, "folder of others: ui"):
            self.run_it(fast=False)

    def test_another_converter(self):
        with bundles.Store(self.d / "out").opened() as s:
            s.db.execute("pragma user_version=99")
        self.assertIn("3 to convert, 0 retired", self.run_it(fast=False)[1])
        self.assertEqual(self.run_it(), ({}, []))


class Scripts(unittest.TestCase):
    def test_the_bundle_of_the_lua(self):
        """It comes scrambled and in LZMA; it ends open, and for Windows."""
        source, library = paths.ORIGINALS / "scripts64", paths.DLL_BASE / "azurlane.references.dll"
        if not (source.is_file() and library.is_file() and paths.PATCHER.is_file()):
            self.skipTest("it needs the client, setup runtime and bin\\patcher.exe")
        d = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, d, ignore_errors=True)
        self.assertIsNone(bundles.scripts(source, (d / "out").as_posix()))
        self.assertEqual([x.name for x in d.iterdir()], ["out"])
        self.assertEqual((d / "out").read_bytes()[:8], b"UnityFS\0")
        q = subprocess.run([str(paths.CONVERTER), "--check", "1"], input=(d / "out").as_posix(), capture_output=True, text=True, encoding="utf-8")
        self.assertRegex(q.stdout, "^ok\t")
        (d / "broken").write_bytes(source.read_bytes()[:-5000])
        self.assertIsNotNone(bundles.scripts(d / "broken", (d / "out2").as_posix()))
        self.assertFalse((d / "out2").exists())


@unittest.skipUnless(paths.CONVERTER.is_file(), "it needs bin\\converter.exe")
class Converter(unittest.TestCase):
    def test_broken_inputs(self):
        """Cut, with bytes changed or with rubbish: it fails, or gives a bundle that opens; it never crashes."""
        chance, good = random.Random(3), [p.read_bytes() for p in small(12)]
        broken = [b"", b"UnityFS", b"UnityFS\0", b"UnityFS\0" + bytes(60)]
        for _ in range(600):
            b = bytearray(chance.choice(good))
            what = chance.randrange(3)
            if what == 0:
                del b[chance.randrange(len(b)):]
            elif what == 1:
                for _ in range(chance.choice((1, 3, 20))):
                    b[chance.randrange(min(len(b), chance.choice((80, 400, len(b)))))] = chance.randrange(256)
            else:
                i = chance.randrange(len(b))
                b[i:i + chance.randrange(64)] = chance.randbytes(chance.randrange(64))
            broken.append(bytes(b))
        d = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, d, ignore_errors=True)
        pairs = []
        for i, b in enumerate(broken):
            (d / f"i{i}").write_bytes(b)
            pairs.append((d / f"i{i}", (d / f"o{i}").as_posix()))
        r = {int(Path(x).name[1:]): e for x, e in bundles.convert(pairs, 4)}  # if it crashes, this raises
        self.assertEqual(len(r), len(broken))
        self.assertIsNotNone(r[2])
        self.assertGreater(sum(e is not None for e in r.values()), 300)
        for i, e in r.items():
            self.assertEqual((d / f"o{i}").exists(), e is None)
        q = subprocess.run([str(paths.CONVERTER), "--check", "4"], input="".join(f"{(d / f'o{i}').as_posix()}\n" for i, e in r.items() if e is None), capture_output=True, text=True, encoding="utf-8")
        self.assertEqual(q.returncode, 0)
        self.assertEqual([x for x in q.stdout.splitlines() if x.startswith("fail")], [])
        self.assertEqual(list(d.glob("*.tmp")), [])


class Prepare(unittest.TestCase):
    def setUp(self):
        self.d = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.d, ignore_errors=True)

    def test_the_link_to_the_bundles(self):
        game, link = self.d / "game", self.d / "game/user/data/AssetBundles"
        for name in ("here", "there"):
            (self.d / name).mkdir()
            (self.d / name / "list.txt").write_text(name)
        for name in ("there", "here", "here"):  # new, of an installation that was moved, and as it was
            prepare.connect(game, self.d / name)
            self.assertEqual((link / "list.txt").read_text(), name)
        self.assertTrue((self.d / "there/list.txt").is_file())
        os.rmdir(link)
        link.mkdir()
        (link / "mine").write_text("a folder of the person")
        with self.assertRaises(paths.Stop):
            prepare.connect(game, self.d / "here")
        self.assertTrue((link / "mine").is_file())

    def test_the_ports(self):
        pack = self.d / "client-pack/local_cdn.json"
        paths.write(pack, json.dumps({"listen": "127.0.0.1:8090", "public_url": "http://10.0.2.2:8090", "overrides": {"ui/a": "bundles/a"}, "mirror": "mirror", "rotations": "rotations"}).encode())
        before = pack.read_bytes()
        for k, v in (("SERVER_DATA", self.d / "data"), ("PACK", pack.parent)):
            self.addCleanup(setattr, paths, k, getattr(paths, k))
            setattr(paths, k, v)
        prepare.ports(self.d / "game", 18380)
        r = json.loads((self.d / "game/user/local_cdn.json").read_text(encoding="utf-8"))
        self.assertEqual((r["listen"], r["public_url"]), ("127.0.0.1:18390", "http://10.0.2.2:18390"))
        self.assertEqual(r["overrides"]["ui/a"], (pack.parent / "bundles/a").as_posix())
        self.assertEqual(r["mirror"], (pack.parent / "mirror").as_posix())
        self.assertEqual(pack.read_bytes(), before)
        # with a file of the installation's own, that one
        paths.write(self.d / "data/local_cdn.json", json.dumps({"overrides": {"ui/z": "z"}}).encode())
        prepare.ports(self.d / "game", 18380)
        self.assertEqual(list(json.loads((self.d / "game/user/local_cdn.json").read_text(encoding="utf-8"))["overrides"]), ["ui/z"])


if __name__ == "__main__":
    unittest.main()
