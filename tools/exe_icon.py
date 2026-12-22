"""Puts an icon in a copy of a Windows program, in place of the one it brings."""
import ctypes
import hashlib
import os
import shutil
import struct
import time
from ctypes import wintypes

RT_ICON, RT_GROUP_ICON, NEUTRAL = 3, 14, 0


def change(exe, ico):
    d = ico.read_bytes()
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.LoadLibraryExW.restype = k.BeginUpdateResourceW.restype = ctypes.c_void_p
    module, groups = k.LoadLibraryExW(str(exe), None, 2), []
    each = ctypes.WINFUNCTYPE(wintypes.BOOL, *[ctypes.c_void_p] * 4)(lambda _, kind, name, p: groups.append(name) or True)
    k.EnumResourceNamesW(ctypes.c_void_p(module), ctypes.c_void_p(RT_GROUP_ICON), each, None)
    k.FreeLibrary(ctypes.c_void_p(module))
    if len(groups) != 1 or groups[0] >= 65536:
        raise RuntimeError(f"{exe.name} has icons {groups}, and one was expected")
    h = k.BeginUpdateResourceW(str(exe), False)

    def put(kind, name, data):
        if not k.UpdateResourceW(ctypes.c_void_p(h), ctypes.c_void_p(kind), ctypes.c_void_p(name), NEUTRAL, data, len(data)):
            raise ctypes.WinError(ctypes.get_last_error())
    group = d[:6]
    for i in range(struct.unpack_from("<H", d, 4)[0]):
        w, h_, colors, _, planes, bits, size, start = struct.unpack_from("<BBBBHHII", d, 6 + 16 * i)
        put(RT_ICON, 200 + i, d[start:start + size])
        group += struct.pack("<BBBBHHIH", w, h_, colors, 0, planes, bits, size, 200 + i)
    put(RT_GROUP_ICON, groups[0], group)
    if not k.EndUpdateResourceW(ctypes.c_void_p(h), False):
        raise ctypes.WinError(ctypes.get_last_error())


def with_icon(exe, ico, folder):
    """The copy of that program with that icon. It is made once and kept: the antivirus opens a program that was just written,
    and sometimes doesn't let it be changed."""
    done = folder / (hashlib.sha256(exe.read_bytes() + ico.read_bytes()).hexdigest()[:16] + ".exe")
    if not done.is_file():
        folder.mkdir(parents=True, exist_ok=True)
        tmp = folder / f"{os.getpid()}.tmp"
        for n in range(20):
            shutil.copyfile(exe, tmp)
            try:
                change(tmp, ico)
                break
            except OSError:
                if n == 19:
                    raise
                time.sleep(0.5)
        tmp.replace(done)
    return done
