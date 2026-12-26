r"""Azur Lane.exe with a fake game and fake servers: it opens, asks and closes the server of its own folder, and never another
one. It is what matters most in this project: a PC can have another server, with somebody's progress.

  python -I checks\test_launcher.py [-v]

It takes about three minutes and uses ports 18790 to 18800 of this PC and a temporary folder. It needs no game, no server and nothing installed: the fake
programs are compiled with the C# compiler Windows brings. Some small windows show up and go by themselves.
"""
import ctypes
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CSC = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
PORT, ADMIN, FILES = 18790, 18791, 18800
user32 = ctypes.WinDLL("user32")


def compile_fake(name, folder):
    out = folder / f"{name}.exe"
    subprocess.run([str(CSC), "-nologo", "-platform:x64", f"-target:{'winexe' if name == 'game' else 'exe'}", f"-out:{out}", str(ROOT / f"checks/fakes/{name}.cs")], check=True, capture_output=True)
    return out


def compile_card(folder, cards):
    """A vulkan-1.dll that says how many cards there are. The launcher loads the one beside it before Windows' own."""
    out, source = folder / f"vulkan-{cards}.dll", folder / f"vulkan-{cards}.il"
    text = (ROOT / "checks/fakes/vulkan.il").read_text(encoding="utf-8")
    source.write_text(text.replace("ldc.i4.1 // the cards", f"ldc.i4.{cards}"), encoding="utf-8")
    subprocess.run([str(CSC.with_name("ilasm.exe")), "-nologo", "-quiet", "-dll", "-pe64", "-x64", f"-output={out}", str(source)], check=True, capture_output=True)
    return out


def listens(port):
    with socket.socket() as s:
        s.settimeout(1)
        return s.connect_ex(("127.0.0.1", port)) == 0


def windows(pid=None, title=None):
    r = []

    def each(h, _):
        p, t = wintypes.DWORD(), ctypes.create_unicode_buffer(256)
        user32.GetWindowThreadProcessId(h, ctypes.byref(p))
        user32.GetWindowTextW(h, t, 256)
        if user32.IsWindowVisible(h) and pid in (None, p.value) and title in (None, t.value):
            r.append(h)
        return True
    user32.EnumWindows(ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)(each), 0)
    return r


def press(window, text):
    """The button of that window that says that."""
    found = []

    def each(h, _):
        t = ctypes.create_unicode_buffer(256)
        user32.GetWindowTextW(h, t, 256)
        if t.value == text:
            found.append(h)
        return True
    user32.EnumChildWindows(window, ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)(each), 0)
    user32.PostMessageW(found[0], 0xF5, 0, 0)  # BM_CLICK


class Installation:
    """A folder with the shape of an installation, and what happens in it."""

    def __init__(self, folder, fakes):
        self.folder, self.server, self.game = folder, folder / "server", folder / "game"
        for d in ("server/bin", "server/.cache", "server/data/EN/server", "server/client-pack", "game/user", "tools", "bin"):
            (folder / d).mkdir(parents=True)
        shutil.copy(fakes / "server.exe", self.server / "bin/belfast.exe")
        shutil.copy(fakes / "game.exe", self.game / "AzurLane.exe")
        (self.server / ".cache/belfast.db").write_text(f"the save of {folder.name}")
        self.pack(FILES)
        # what prepare.py does with the port and with the files is tested apart
        (folder / "tools/prepare.py").write_text(
            "import os, sys, pathlib\n"
            "g = pathlib.Path(sys.argv[sys.argv.index('--game') + 1])\n"
            "(g / 'server-said.txt').write_text(os.environ.get('NATIVE_SERVER', ''), encoding='utf-8')\n"
            "if sys.argv[1] == 'ports':\n"
            "    p = int(sys.argv[2]) + 10\n"
            "    (g / 'user/local_cdn.json').write_text('{\"listen\": \"127.0.0.1:%d\"}' % p)\n"
            "elif (g / 'slow').exists():\n"
            "    import subprocess, time\n"
            "    c = subprocess.Popen([sys.executable, '-I', '-c', 'import time; time.sleep(60)'])\n"
            "    (g / 'slow').write_text(str(c.pid))\n"
            "    time.sleep(60)\n", encoding="utf-8")
        (folder / "bin/python.txt").write_text(sys.executable, encoding="utf-8")
        shutil.copy(ROOT / "Azur Lane.exe", folder)
        shutil.copy(fakes / "vulkan-1.dll", folder)
        self.processes = []
        self.options()

    def pack(self, port):
        (self.server / "client-pack/local_cdn.json").write_text(json.dumps({"listen": f"127.0.0.1:{port}"}))

    def options(self, on_exit="close", account="#123456789", port=PORT, server=""):
        (self.game / "user/launcher.txt").write_text(f"on_exit={on_exit}\naccount={account}\nport={port}\nserver={server}\n", encoding="utf-8")

    def open_by_hand(self, port=PORT, admin=ADMIN):
        p = subprocess.Popen([str(self.server / "bin/belfast.exe"), "--listen", f"127.0.0.1:{port}", "--admin", f"127.0.0.1:{admin}", "--db", ".cache/belfast.db"],
                             cwd=self.server, creationflags=subprocess.CREATE_NEW_CONSOLE, startupinfo=subprocess.STARTUPINFO(dwFlags=1, wShowWindow=0))
        self.processes.append(p)
        end = time.monotonic() + 30
        while not listens(port) or not listens(admin):
            if p.poll() is not None or time.monotonic() > end:
                raise RuntimeError(f"the fake server didn't open on {port} and {admin}: a port was taken, or it ended ({p.poll()})")
            time.sleep(0.05)
        return p

    def play(self, *more, env=None, wait=True):
        p = subprocess.Popen([str(self.folder / "Azur Lane.exe"), "--quiet", *more], env={**os.environ, **(env or {})})
        self.processes.append(p)
        return p.wait(90) if wait else p

    def events(self):
        f = self.server / "events.txt"
        return [x.split()[0] for x in f.read_text().splitlines()] if f.is_file() else []

    def games(self):
        f = self.game / "opened.txt"
        return f.read_text().splitlines() if f.is_file() else []

    def log(self):
        f = self.game / "user/logs/launcher.txt"
        return f.read_text(encoding="utf-8") if f.is_file() else ""

    def stop(self):
        for p in self.processes:
            if p.poll() is None:
                p.kill()
                p.wait()


@unittest.skipUnless(CSC.is_file() and (ROOT / "Azur Lane.exe").is_file(), "it needs Azur Lane.exe, and the compiler of the .NET Framework")
class Launcher(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = Path(tempfile.mkdtemp(prefix="launcher-")).resolve()
        for n in ("server", "game"):
            compile_fake(n, cls.temp)
        compile_card(cls.temp, 1).rename(cls.temp / "vulkan-1.dll")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.temp, ignore_errors=True)

    def setUp(self):
        busy = [p for p in (PORT, ADMIN, FILES) if listens(p)]
        self.assertFalse(busy, "ports in use before beginning")
        d = Path(tempfile.mkdtemp(dir=self.temp))
        self.mine, self.other = Installation(d / "mine", self.temp), Installation(d / "other", self.temp)
        self.addCleanup(self.clean)

    def clean(self):
        """What the launcher opened has no handle here: it is found by its file, which is of this test alone."""
        for i in (self.mine, self.other):
            i.stop()
            for pid in self.pids(i):
                subprocess.run(["taskkill", "/F", "/PID", str(pid)], capture_output=True)
        for _ in range(100):
            if not any(map(listens, (PORT, ADMIN, FILES))):
                break
            time.sleep(0.1)

    def pids(self, installation):
        k, r = ctypes.WinDLL("kernel32"), []
        k.OpenProcess.restype = ctypes.c_void_p
        ids, n = (wintypes.DWORD * 8192)(), wintypes.DWORD()
        ctypes.WinDLL("psapi").EnumProcesses(ids, ctypes.sizeof(ids), ctypes.byref(n))
        for pid in ids[:n.value // 4]:
            h = k.OpenProcess(0x1000, False, pid)
            if h:
                b, size = ctypes.create_unicode_buffer(1024), wintypes.DWORD(1024)
                k.QueryFullProcessImageNameW(ctypes.c_void_p(h), 0, b, ctypes.byref(size))
                k.CloseHandle(ctypes.c_void_p(h))
                if b.value.lower() == str(installation.server / "bin/belfast.exe").lower():
                    r.append(pid)
        return r

    def assert_untouched(self, process, opened=1):
        """The other server is still the same process, nobody asked it to close, and it was opened only by this test."""
        self.assertIsNone(process.poll(), "the other server was closed")
        self.assertEqual(self.other.events(), ["opened"] * opened)
        self.assertEqual((self.other.server / ".cache/belfast.db").read_text(), "the save of other")

    # ---- its own

    def test_opens_its_own_and_closes_it(self):
        self.assertEqual(self.mine.play(), 0, self.mine.log())
        self.assertEqual(self.mine.events(), ["opened", "closed"])
        self.assertEqual(len(self.mine.games()), 1)
        self.assertRegex(self.mine.games()[0], f"^127.0.0.1:{PORT} #123456789 -force-vulkan ")
        self.assertIn("closed in order", self.mine.log())
        self.assertFalse(listens(PORT))
        self.assertEqual(self.other.events(), [])

    def test_the_one_opened_by_hand_stays_open(self):
        """Also with the note of an earlier time still there: the number is another one, or the same with another hour."""
        p = self.mine.open_by_hand()
        (self.mine.game / "user/server-open.txt").write_text(f"{p.pid} 1")
        self.assertEqual(self.mine.play(), 0, self.mine.log())
        self.assertIsNone(p.poll())
        self.assertEqual(self.mine.events(), ["opened"])

    def test_kept_open_and_closed_the_next_time(self):
        self.mine.options(on_exit="keep")
        self.assertEqual(self.mine.play(), 0, self.mine.log())
        self.assertTrue(listens(PORT))
        self.mine.options(on_exit="close")
        self.assertEqual(self.mine.play(), 0, self.mine.log())
        self.assertEqual(self.mine.events(), ["opened", "closed"])

    def test_the_game_asks_to_be_opened_again(self):
        (self.mine.game / "exit.txt").write_text("42")
        self.assertEqual(self.mine.play(), 0, self.mine.log())
        self.assertEqual(len(self.mine.games()), 2)
        self.assertEqual(self.mine.events(), ["opened", "closed"])

    def test_a_server_that_does_not_start(self):
        (self.mine.server / "broken").write_text("")
        self.assertEqual(self.mine.play(), 1)
        self.assertRegex(self.mine.log(), r"notice: The server did not start\.\s+the save is broken")
        self.assertEqual(self.mine.games(), [])

    def test_a_pc_without_vulkan(self):
        shutil.copy(compile_card(self.temp, 0), self.mine.folder / "vulkan-1.dll")
        self.assertEqual(self.mine.play(), 1)
        self.assertIn("The graphics card has no Vulkan", self.mine.log())
        self.assertEqual((self.mine.events(), self.mine.games()), ([], []))

    def test_its_own_on_another_port_is_not_opened_twice(self):
        p = self.mine.open_by_hand(port=18795, admin=18796)
        self.assertEqual(self.mine.play(), 1)
        self.assertIn("already open", self.mine.log())
        self.assertEqual(self.mine.events(), ["opened"])
        self.assertIsNone(p.poll())

    # ---- another one

    def test_another_installation_has_the_port(self):
        p = self.other.open_by_hand()
        self.assertEqual(self.mine.play(), 1)
        self.assertIn(str(self.other.server / "bin\\belfast.exe"), self.mine.log())
        self.assert_untouched(p)
        self.assertEqual((self.mine.events(), self.mine.games()), ([], []))

    def test_another_one_with_the_number_of_ours(self):
        """Windows gives numbers again: that the note of ours has it doesn't make the other one ours."""
        p = self.other.open_by_hand()
        k = ctypes.WinDLL("kernel32")
        k.OpenProcess.restype = ctypes.c_void_p
        h, t = ctypes.c_void_p(k.OpenProcess(0x1000, False, p.pid)), [ctypes.c_int64() for _ in range(4)]
        k.GetProcessTimes(h, *map(ctypes.byref, t))
        k.CloseHandle(h)
        (self.mine.game / "user/server-open.txt").write_text(f"{p.pid} {t[0].value}")
        self.assertEqual(self.mine.play(), 1)
        self.assert_untouched(p)

    def test_another_one_takes_the_port_while_playing(self):
        """Ours crashes in the middle of the game, and the other one is opened: at the end it is not the one to close."""
        (self.mine.game / "hold.txt").write_text("6000")
        p = self.mine.play(wait=False)
        while not self.mine.games():
            time.sleep(0.1)
            self.assertIsNone(p.poll(), self.mine.log())
        own, = self.pids(self.mine)
        subprocess.run(["taskkill", "/F", "/PID", str(own)], capture_output=True)
        while listens(PORT):
            time.sleep(0.05)
        q = self.other.open_by_hand()
        self.assertEqual(p.wait(60), 0, self.mine.log())
        self.assert_untouched(q)

    def test_another_one_has_only_the_second_or_the_third_port(self):
        for port, admin in ((18797, ADMIN), (FILES, 18798)):
            with self.subTest(port=port, admin=admin):
                self.other.pack(18799)
                p = self.other.open_by_hand(port, admin)
                self.addCleanup(p.kill)
                self.assertEqual(self.mine.play(), 1)
                self.assertIn("is taken by another program", self.mine.log())
                self.assertIsNone(p.poll())
                self.assertEqual(self.mine.events(), [])
                p.kill()
                p.wait()

    def test_the_server_folder_is_a_link_to_another_installation(self):
        for part in ("server", "server/bin", "server/data", "server/.cache"):
            with self.subTest(part):
                here, there = self.mine.folder / part, self.other.folder / part
                here.rename(aside := here.with_name("aside"))
                subprocess.run(["cmd", "/c", "mklink", "/J", str(here), str(there)], check=True, capture_output=True)
                self.assertEqual(self.mine.play(), 1)
                os.rmdir(here)
                aside.rename(here)
                self.assertIn("is a link to another folder", self.mine.log())
                self.assertEqual((self.mine.events(), self.other.events(), self.mine.games()), ([], [], []))
                (self.mine.game / "user/logs/launcher.txt").unlink()

    def test_the_save_is_the_same_file_as_another_one(self):
        db = self.mine.server / ".cache/belfast.db"
        db.unlink()
        os.link(self.other.server / ".cache/belfast.db", db)
        self.assertEqual(self.mine.play(), 1)
        self.assertIn("two servers would write in it", self.mine.log())
        self.assertEqual((self.mine.events(), self.other.events()), ([], []))

    def test_the_variables_of_another_one(self):
        env = {"BELFAST_DATA": str(self.other.server / "data"), "belfast_local_cdn": str(self.other.server / "client-pack/local_cdn.json")}
        self.assertEqual(self.mine.play(env=env), 0, self.mine.log())
        said = (self.mine.server / "events.txt").read_text()
        self.assertNotIn(str(self.other.folder), said)
        self.assertIn(f"opened {self.mine.server}\\.cache\\belfast.db data= cdn={self.mine.game}\\user\\local_cdn.json", said)

    def test_cancelling_stops_only_what_it_opened(self):
        self.other.pack(18799)
        p = self.other.open_by_hand(port=18795, admin=18796)
        (self.mine.game / "slow").write_text("")
        q = self.mine.play(wait=False)
        while not (self.mine.game / "slow").read_text():
            time.sleep(0.05)
        child = int((self.mine.game / "slow").read_text())
        user32.PostMessageW(windows(q.pid)[0], 0x10, 0, 0)  # WM_CLOSE
        self.assertEqual(q.wait(30), 0, self.mine.log())
        k = ctypes.WinDLL("kernel32")
        k.OpenProcess.restype = ctypes.c_void_p
        h = k.OpenProcess(0x100000, False, child)
        self.assertTrue(not h or k.WaitForSingleObject(ctypes.c_void_p(h), 0) == 0, "what it had opened is still there")
        self.assert_untouched(p)
        self.assertEqual(self.mine.events(), ["opened", "closed"])
        self.assertEqual(self.mine.games(), [])

    # ---- the one it is told

    def test_plays_on_the_server_it_is_told(self):
        """With its save and its files, whether or not there is one here; and back to its own when the line is empty."""
        for own in (True, False):
            with self.subTest(own=own):
                if not own:
                    shutil.rmtree(self.mine.server)
                (self.other.server / "events.txt").unlink(missing_ok=True)
                self.mine.options(server=self.other.server)
                self.assertEqual(self.mine.play(), 0, self.mine.log())
                self.assertEqual(self.other.events(), ["opened", "closed"])
                self.assertIn(f"opened {self.other.server}\\.cache\\belfast.db ", (self.other.server / "events.txt").read_text())
                self.assertEqual((self.mine.game / "server-said.txt").read_text(encoding="utf-8"), str(self.other.server))
                self.assertEqual(self.mine.events(), [])
        third = Installation(self.mine.folder.parent / "third", self.temp)
        third.options(server=f'"{self.other.server}\\"')
        self.assertEqual(third.play(), 0, third.log())
        third.options()
        self.assertEqual(third.play(), 0, third.log())
        self.assertEqual((third.events(), self.other.events()), (["opened", "closed"], ["opened", "closed"] * 2))

    def test_the_one_it_is_told_was_already_open(self):
        p = self.other.open_by_hand()
        self.mine.options(server=self.other.server)
        self.assertEqual(self.mine.play(), 0, self.mine.log())
        self.assertEqual(len(self.mine.games()), 1)
        self.assert_untouched(p)

    def test_told_one_and_a_third_has_the_port(self):
        third = Installation(self.mine.folder.parent / "third", self.temp)
        self.addCleanup(third.stop)
        p = third.open_by_hand()
        self.mine.options(server=self.other.server)
        self.assertEqual(self.mine.play(), 1)
        self.assertIn(str(third.server / "bin\\belfast.exe"), self.mine.log())
        self.assertIsNone(p.poll())
        self.assertEqual((third.events(), self.other.events(), self.mine.events(), self.mine.games()), (["opened"], [], [], []))

    def test_told_through_a_link(self):
        link = self.mine.folder.parent / "link"
        subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(self.other.server)], check=True, capture_output=True)
        self.mine.options(server=link)
        self.assertEqual(self.mine.play(), 0, self.mine.log())
        self.assertEqual(self.other.events(), ["opened", "closed"])
        os.rmdir(link)

    def test_told_a_folder_that_does_not_serve(self):
        for said, why in (("belfast", "is not a whole path"), (r"\\pc\belfast", "is not a whole path"), (self.other.folder, "The server is not in"), (self.mine.folder / "no", "The server is not in")):
            with self.subTest(said=str(said)):
                self.mine.options(server=said)
                self.assertEqual(self.mine.play(), 1)
                self.assertIn(why, self.mine.log())
                (self.mine.game / "user/logs/launcher.txt").unlink()
        self.assertEqual((self.mine.events(), self.other.events(), self.mine.games()), ([], [], []))

    def test_the_tools_and_the_launcher_refuse_the_same(self):
        """What setup takes, Azur Lane.exe opens: a path of the network got through the first and stopped at the second."""
        sys.path.insert(0, str(ROOT / "tools"))
        import paths
        server = self.other.server
        network = f"\\\\localhost\\{server.drive[0]}$" + str(server)[2:]
        with mock.patch.object(paths, "OPTIONS", self.mine.game / "user/launcher.txt"), mock.patch.dict(os.environ, NATIVE_SERVER=""):
            for said, good in ((server, True), (network, False), (rf"\\?\{server}", False), ("belfast", False), (str(server)[2:], False), (f"{server.drive}belfast", False)):
                with self.subTest(said=str(said)):
                    self.mine.options(server=said)
                    self.assertEqual(paths.not_a_server_folder(paths.server_folder()) is None, good)
                    self.assertEqual(self.mine.play() == 0, good, self.mine.log())
        self.assertEqual((self.other.events(), len(self.mine.games())), (["opened", "closed"], 1))

    def test_told_one_whose_save_is_in_a_third(self):
        third = Installation(self.mine.folder.parent / "third", self.temp)
        for part in ("data", ".cache"):
            with self.subTest(part):
                here = self.other.server / part
                here.rename(aside := here.with_name("aside"))
                subprocess.run(["cmd", "/c", "mklink", "/J", str(here), str(third.server / part)], check=True, capture_output=True)
                self.mine.options(server=self.other.server)
                self.assertEqual(self.mine.play(), 1)
                os.rmdir(here)
                aside.rename(here)
                self.assertIn("is a link to another folder", self.mine.log())
                self.assertEqual((third.events(), self.other.events(), self.mine.games()), ([], [], []))

    # ---- who plays

    def choose(self, button="Play"):
        self.mine.options(account="")
        p = subprocess.Popen([str(self.mine.folder / "Azur Lane.exe")])
        self.mine.processes.append(p)
        start = time.time()
        while not (w := windows(p.pid, "Azur Lane: who plays?")):
            time.sleep(0.05)
            self.assertLess(time.time() - start, 40, self.mine.log())
        press(w[0], button)
        code = p.wait(60)
        return code, re.search(r"^account=(.*)$", (self.mine.game / "user/launcher.txt").read_text(encoding="utf-8"), re.M)[1]

    def test_a_server_without_commanders_begins_a_new_one(self):
        code, account = self.choose()
        self.assertEqual(code, 0, self.mine.log())
        self.assertRegex(account, r"^#\d{9,10}$")
        self.assertIn(f" {account} ", self.mine.games()[0])

    def test_the_commander_of_the_server(self):
        (self.mine.server / "commanders.json").write_text('[{"id":1,"account_id":77,"name":"Someone","level":30}]')
        self.assertEqual(self.choose(), (0, "#77"), self.mine.log())

    def test_nobody_chosen(self):
        self.assertEqual(self.choose("Cancel"), (0, ""), self.mine.log())
        self.assertEqual(self.mine.games(), [])
        self.assertEqual(self.mine.events(), ["opened", "closed"])

    def test_an_account_badly_written(self):
        for account in ("123", "#12345678901", ":x"):
            with self.subTest(account):
                self.mine.options(account=account)
                self.assertEqual(self.mine.play(), 1)
                self.assertIn("notice: The account is not understood", self.mine.log())
        self.assertEqual(self.mine.events(), [])


if __name__ == "__main__":
    unittest.main()
