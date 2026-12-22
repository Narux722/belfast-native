r"""Looks at the connections of the game while it runs, and fails if one of them isn't of this PC.

  python -I checks\connections.py [<the game's folder> | <process number>] [seconds]
  python -I checks\connections.py --self-test      sows a failure, and has to find it

It reads Windows' tables (TCP and UDP, IPv4 and IPv6) every 20 ms until the program ends or the seconds go by. Every remote
end that isn't loopback is a failure, and so is listening, or a UDP, at an address that isn't. It also tells what the game's
door to the network (src\shims\network.c) let through and refused.
"""
import collections
import ctypes
import socket
import struct
import subprocess
import sys
import time
from ctypes import wintypes
from pathlib import Path

iphlp, kernel = ctypes.WinDLL("iphlpapi"), ctypes.WinDLL("kernel32")
kernel.OpenProcess.restype = ctypes.c_void_p
LISTENING = 2


def table(function, family, kind):
    n = wintypes.DWORD(1 << 16)
    while True:
        b = ctypes.create_string_buffer(n.value)
        if function(b, ctypes.byref(n), False, family, kind, 0) == 0:
            return b.raw
        n.value += 4096


def connections(pid):
    """(protocol, local address, remote address or None, state) of the process."""
    def port(x):
        return socket.ntohs(x & 0xFFFF)
    r = []
    t = table(iphlp.GetExtendedTcpTable, 2, 5)
    for i in range(struct.unpack_from("<I", t)[0]):
        state, la, lp, ra, rp, p = struct.unpack_from("<I4sI4sII", t, 4 + 24 * i)
        if p == pid:
            r.append(("tcp", (socket.inet_ntoa(la), port(lp)), None if state == LISTENING else (socket.inet_ntoa(ra), port(rp)), state))
    t = table(iphlp.GetExtendedTcpTable, 23, 5)
    for i in range(struct.unpack_from("<I", t)[0]):
        la, _, lp, ra, _, rp, state, p = struct.unpack_from("<16sII16sIIII", t, 4 + 56 * i)
        if p == pid:
            r.append(("tcp6", (socket.inet_ntop(23, la), port(lp)), None if state == LISTENING else (socket.inet_ntop(23, ra), port(rp)), state))
    t = table(iphlp.GetExtendedUdpTable, 2, 1)
    for i in range(struct.unpack_from("<I", t)[0]):
        la, lp, p = struct.unpack_from("<4sII", t, 4 + 12 * i)
        if p == pid:
            r.append(("udp", (socket.inet_ntoa(la), port(lp)), None, 0))
    t = table(iphlp.GetExtendedUdpTable, 23, 1)
    for i in range(struct.unpack_from("<I", t)[0]):
        la, _, lp, p = struct.unpack_from("<16sIII", t, 4 + 28 * i)
        if p == pid:
            r.append(("udp6", (socket.inet_ntop(23, la), port(lp)), None, 0))
    return r


def is_here(address):
    return address[0].startswith("127.") or address[0] in ("::1", "::ffff:127.0.0.1")


def alive(pid):
    h = kernel.OpenProcess(0x100000, False, pid)
    if not h:
        return False
    r = kernel.WaitForSingleObject(ctypes.c_void_p(h), 0) == 258
    kernel.CloseHandle(ctypes.c_void_p(h))
    return r


def find(game):
    """The process of the game of that folder, or None."""
    exe = str((game / "AzurLane.exe").resolve()).lower()
    ids, n = (wintypes.DWORD * 8192)(), wintypes.DWORD()
    ctypes.WinDLL("psapi").EnumProcesses(ids, ctypes.sizeof(ids), ctypes.byref(n))
    for pid in ids[:n.value // 4]:
        h = kernel.OpenProcess(0x1000, False, pid)
        if h:
            b, size = ctypes.create_unicode_buffer(1024), wintypes.DWORD(1024)
            kernel.QueryFullProcessImageNameW(ctypes.c_void_p(h), 0, b, ctypes.byref(size))
            kernel.CloseHandle(ctypes.c_void_p(h))
            if b.value.lower() == exe:
                return pid
    return None


def watch(pid, seconds):
    """The different connections that were seen, with how many samples of each, and whether each is right."""
    seen, samples, end = collections.Counter(), 0, time.monotonic() + seconds
    while time.monotonic() < end and alive(pid):
        samples += 1
        for protocol, local, remote, _ in connections(pid):
            what = f"{protocol} {'listening' if remote is None else 'to'} {'%s:%d' % (remote or local)}"
            seen[(what, is_here(local) and (remote is None or is_here(remote) or remote == ("0.0.0.0", 0)))] += 1
        time.sleep(0.02)
    return samples, seen


def main():
    a = sys.argv[1:]
    if a == ["--self-test"]:
        # a "connected" UDP sends nothing, but it takes the address of this PC's network
        p = subprocess.Popen([sys.executable, "-I", "-c", "import socket,time\ns=socket.socket(2,2)\ns.connect(('192.0.2.1',9))\ntime.sleep(3)"])
        samples, seen = watch(p.pid, 4)
        bad = [what for (what, good) in seen if not good]
        print(samples, "samples;", bad)
        return 0 if bad else 1
    which, seconds = a[0] if a else str(Path(__file__).resolve().parents[1] / "game"), float(a[1]) if len(a) > 1 else 1e9
    pid = int(which) if which.isdigit() else None
    if pid is None:
        print("waiting for the game to open...", flush=True)
    while pid is None:
        pid = find(Path(which))
        time.sleep(0.1)
    print("process", pid, flush=True)
    samples, seen = watch(pid, seconds)
    print(samples, "samples")
    for (what, good), n in sorted(seen.items()):
        print("  " + ("       " if good else "FAILURE"), what, n)
    door = None if which.isdigit() else Path(which) / "user/network.txt"
    if door and door.is_file():
        print("the game's door to the network:")
        for x in door.read_text(encoding="utf-8", errors="replace").splitlines():
            print("  ", x)
    bad = [what for (what, good) in seen if not good]
    print("connections:", len(bad), "failures" if samples else "and no samples")
    return 1 if bad or not samples else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        raise SystemExit(130) from None
