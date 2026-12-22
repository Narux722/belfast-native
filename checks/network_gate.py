r"""The door to the network (src\shims\network.c), without opening the game: that Unity's and Mono's libraries go through it
and find in it everything they ask for, and that it refuses at once whatever isn't this PC.

  python -I checks\network_gate.py [<the game's folder>]

It sends nothing out: the addresses of other places are what it has to refuse.
"""
import ctypes
import socket
import struct
import sys
import threading
import time
from pathlib import Path

failures = []


def see(good, what):
    print("ok     " if good else "FAILURE", what)
    if not good:
        failures.append(what)


class Program:
    """What a Windows program or library asks for and gives."""

    def __init__(self, path):
        d = self.d = path.read_bytes()
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        n, optional = struct.unpack_from("<H", d, pe + 6)[0], struct.unpack_from("<H", d, pe + 20)[0]
        self.tables = pe + 24 + 112
        self.sections = [struct.unpack_from("<8sIIII", d, pe + 24 + optional + 40 * i) for i in range(n)]

    def at(self, address):
        return next(address - va + raw for _, vs, va, rs, raw in self.sections if va <= address < va + max(vs, rs))

    def text(self, address):
        a = self.at(address)
        return self.d[a:self.d.index(b"\0", a)].decode("latin-1")

    def imports(self):
        """library -> the functions it asks for, also the ones it loads later."""
        r = {}
        for table, size, fields in ((1, 20, (0, 3, 4)), (13, 32, (4, 1, 3))):
            start = struct.unpack_from("<I", self.d, self.tables + 8 * table)[0]
            a = self.at(start) if start else None
            while a is not None:
                e = struct.unpack_from("<8I", self.d.ljust(a + 32, b"\0"), a)
                names, library, addresses = (e[i] for i in fields)
                if not library:
                    break
                t, asked = self.at(names or addresses), r.setdefault(self.text(library), set())
                while q := struct.unpack_from("<Q", self.d, t)[0]:
                    asked.add(f"#{q & 0xffff}" if q >> 63 else self.text(q + 2))
                    t += 8
                a += size
        return r

    def exports(self):
        """The names and the ordinals it gives."""
        t = self.at(struct.unpack_from("<I", self.d, self.tables)[0])
        base, _, n, _, names, ordinals = struct.unpack_from("<6I", self.d, t + 16)
        r = set()
        for i in range(n):
            r |= {self.text(struct.unpack_from("<I", self.d, self.at(names) + 4 * i)[0]), "#%d" % (base + struct.unpack_from("<H", self.d, self.at(ordinals) + 2 * i)[0])}
        return r


def address(ip, port):
    return struct.pack("<H", 2) + struct.pack(">H", port) + socket.inet_aton(ip) + bytes(8)


def main():
    game = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1] / "game"
    if not (game / "PORTW2.dll").is_file():
        raise SystemExit(f"the game is not in {game}: setup build makes it")
    for f in (game / "UnityPlayer.dll", game / "MonoBleedingEdge/EmbedRuntime/mono-2.0-bdwgc.dll"):
        asked = Program(f).imports()
        for library, functions in asked.items():
            if library.startswith("PORT"):
                lost = functions - Program(game / library).exports()
                see(not lost, f"{f.name}: {library} gives the {len(functions)} it asks for {lost or ''}")
        direct = {"ws2_32.dll", "wsock32.dll", "winhttp.dll", "wininet.dll", "mswsock.dll"} & {x.lower() for x in asked}
        see(not direct, f"{f.name} doesn't reach the network any other way {direct or ''}")

    w = ctypes.WinDLL(str((game / "PORTW2.dll").resolve()))
    w.socket.restype = ctypes.c_size_t
    socket.socket().close()  # WSAStartup

    def connect(ip, port):
        s, t = w.socket(2, 1, 6), time.perf_counter()
        r = w.connect(ctypes.c_size_t(s), address(ip, port), 16)
        error = w.WSAGetLastError() if r else 0
        w.closesocket(ctypes.c_size_t(s))
        return error, time.perf_counter() - t

    listener = socket.create_server(("127.0.0.1", 0))
    port = listener.getsockname()[1]
    threading.Thread(target=lambda: [listener.accept() for _ in range(2)], daemon=True).start()
    see(connect("127.0.0.1", port)[0] == 0, "127.0.0.1 connects")
    see(connect("10.0.2.2", port)[0] == 0, "10.0.2.2, an emulator's name for this PC, is 127.0.0.1")
    for ip in ("8.8.8.8", "192.168.0.1", "10.0.2.3", "0.0.0.0"):
        error, t = connect(ip, 80)
        see(error == 10051 and t < 0.05, f"{ip} refused in {1000 * t:.1f} ms ({error})")

    s = w.socket(2, 2, 17)
    see(w.sendto(ctypes.c_size_t(s), b"x", 1, 0, address("8.8.8.8", 53), 16) == -1 and w.WSAGetLastError() == 10051, "UDP to the outside refused")
    see(w.bind(ctypes.c_size_t(s), address("0.0.0.0", 0), 16) == 0, "listening on every address")
    b, n = ctypes.create_string_buffer(16), ctypes.c_int(16)
    w.getsockname(ctypes.c_size_t(s), b, ctypes.byref(n))
    see(b.raw[4:8] == b"\x7f\0\0\1", "is listening on 127.0.0.1")
    for host, good in ((b"blhxusgate.yo-star.com", False), (b"localhost", True), (b"10.0.2.2", True), (socket.gethostname().encode(), True), (b"8.8.8.8", True)):
        r, t = ctypes.c_void_p(), time.perf_counter()
        v = w.getaddrinfo(host, None, None, ctypes.byref(r))
        t = time.perf_counter() - t
        see((v == 0) == good and t < 0.05, f"the name {host.decode() if host != socket.gethostname().encode() else 'of this PC'}: {v} in {1000 * t:.1f} ms")
    connect_ex, extension = ctypes.c_void_p(), bytes.fromhex("b907a225f3dd60468ee976e58c74063e")
    s = w.socket(2, 1, 6)
    see(w.WSAIoctl(ctypes.c_size_t(s), 0xC8000006, extension, 16, ctypes.byref(connect_ex), 8, ctypes.byref(n), None, None) == -1, "no ConnectEx, which would go around")
    print("the network gate:", len(failures), "failures")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
