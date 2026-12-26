r"""Builds the native programs and libraries of the port, from src\ and third_party\, into bin\.

  python tools\build_native.py --zig <folder>\zig.exe               everything
  python tools\build_native.py converter tolua --zig <...>          only those: converter, shims, audio, tolua

It needs zig 0.17.1 and nothing else: --zig, the ZIG variable or the PATH say where it is. Everything it writes on the
way goes to build\native\, zig's cache included. The same sources with the same zig always give the same files, from
any folder: at the end it prints their SHA-256, to compare them with the ones of a release.

Two things that are only needed when something changes:
  --ispc <ispc.exe>                 builds third_party\bc7e\prebuilt\bc7e.obj again (ISPC 1.32.0)
  --entry-points <crimw.criware.runtime.dll>
                                    rewrites src\audio\entry_points.txt from the C# wrapper of a new version of the
                                    game (build\dll\base\). It uses bin\patcher.exe
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from zero_date import zero  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
SRC, THIRD, WORK = ROOT / "src", ROOT / "third_party", ROOT / "build/native"
ZIG_VERSION = "0.17.1"
WINDOWS = ["-target", "x86_64-windows-gnu"]
AVX2 = [*WINDOWS, "-mcpu=x86_64_v3"]
PARTS = ("converter", "shims", "audio", "tolua")


class Missing(SystemExit):
    def __init__(self, text):
        super().__init__(f"build_native: {text}")


def need(*files):
    """Says everything that is missing at once, before starting to compile."""
    gone = [str(f) for f in files if not Path(f).exists()]
    if gone:
        raise Missing("missing from the repository:\n  " + "\n  ".join(gone))
    return files


def run(*command, cwd=None):
    r = subprocess.run([str(x) for x in command], cwd=cwd)
    if r.returncode:
        raise Missing(f"this step failed with code {r.returncode}:\n  {subprocess.list2cmdline([str(x) for x in command])}")


def find_zig(given):
    zig = given or os.environ.get("ZIG") or shutil.which("zig")
    if zig and Path(zig).is_dir():
        zig = Path(zig) / "zig.exe"
    if not zig or not Path(zig).is_file():
        raise Missing((f"there is no zig at {zig}" if zig else "zig was not found") + f". Download zig {ZIG_VERSION} for Windows x86_64 from "
                      "https://ziglang.org/download/, unpack it anywhere and pass --zig <folder>\\zig.exe")
    zig = Path(zig).resolve()
    version = subprocess.run([str(zig), "version"], capture_output=True, text=True).stdout.strip()
    if version != ZIG_VERSION:
        print(f"note: this is zig {version or '(no version)'} and the port is built with {ZIG_VERSION}: it may not compile, and the files will not be the same")
    return zig


class Builder:
    def __init__(self, zig, out):
        self.zig, self.out, self.done = zig, out, []
        out.mkdir(parents=True, exist_ok=True)

    def work(self, name):
        d = WORK / name
        d.mkdir(parents=True, exist_ok=True)
        return d

    def finish(self, built):
        """From build\\native\\ to bin\\, without its .pdb or .lib and with its dates at zero."""
        zero(built)
        target = self.out / built.name
        try:
            shutil.copyfile(built, target)
        except PermissionError:
            raise Missing(f"{target} is in use: close the game and the launcher and build again")
        self.done.append(target)

    # ---- converter.exe

    def converter(self, ispc=None):
        w, lz4, t2d, bc7 = self.work("converter"), THIRD / "lz4/lib", THIRD / "texture2ddecoder/src", THIRD / "bc7e/prebuilt"
        d = t2d / "Texture2DDecoder"
        if ispc:
            bc7.mkdir(parents=True, exist_ok=True)
            run(ispc, "-O3", "--opt=disable-assertions", "--opt=fast-math", "--target=avx2-i32x8", "--arch=x86-64", "--target-os=windows", "--woff", "../bc7e.ispc", "-o", "bc7e.obj", "-h", "bc7e_ispc.h", cwd=bc7)
        need(SRC / "converter/converter.cpp", lz4 / "lz4.c", d / "astc.cpp", d / "etc.cpp", bc7 / "bc7e.obj", bc7 / "bc7e_ispc.h")
        run(self.zig, "cc", *AVX2, "-O3", "-w", "-c", lz4 / "lz4.c", "-o", w / "lz4.o")
        run(self.zig, "c++", *AVX2, "-O3", "-std=c++17", "-w", "-fno-sanitize=undefined", f"-I{t2d}", f"-I{d}", f"-I{bc7}", f"-I{lz4}",
            SRC / "converter/converter.cpp", d / "astc.cpp", d / "etc.cpp", w / "lz4.o", bc7 / "bc7e.obj", "-o", w / "converter.exe")
        self.finish(w / "converter.exe")

    # ---- PORT*.dll

    def shims(self):
        w = self.work("shims")
        need(SRC / "shims/portable.c", SRC / "shims/network.c")
        for name, source, windows, ours, passed, options in SHIMS:
            lines = [f"LIBRARY {name}", "EXPORTS"]
            for f in ours.split():  # name, or name@ordinal
                f, _, n = f.partition("@")
                lines.append(f"  {f}=X_{f}" + (f" @{n}" if n else ""))
            for f in passed.split():
                f, _, n = f.partition("@")
                lines.append(f"  {f}={windows}.{f}" + (f" @{n}" if n else ""))
            (w / f"{name}.def").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
            run(self.zig, "cc", *WINDOWS, "-O2", "-w", *options[0], "-shared", SRC / "shims" / source, w / f"{name}.def", *options[1], "-o", w / f"{name}.dll")
            self.finish(w / f"{name}.dll")

    # ---- cri_ware_unity.dll

    def audio(self):
        w, a = self.work("audio"), SRC / "audio"
        sources = [a / f"{x}.c" for x in ("utf", "acb", "mixer", "atom", "output", "files", "usm", "h264", "mana")]
        need(*sources, a / "entry_points.txt", a / "mpeg_dc11.py", THIRD / "clhca/clhca.c", THIRD / "miniaudio/miniaudio.h", THIRD / "pl_mpeg/pl_mpeg.h")
        write_stubs(a / "entry_points.txt", sources, w / "stubs.c")
        run(sys.executable, "-I", a / "mpeg_dc11.py", THIRD / "pl_mpeg/pl_mpeg.h", w / "pl_mpeg_dc11.h")
        run(self.zig, "cc", *AVX2, f"-I{w}", f"-I{THIRD / 'clhca'}", f"-I{THIRD / 'miniaudio'}", "-O3", "-ffast-math", "-fno-sanitize=undefined", "-Wall", "-Wno-unused", "-Wno-unknown-pragmas", "-shared",
            *sources, THIRD / "clhca/clhca.c", w / "stubs.c", "-lole32", "-o", w / "cri_ware_unity.dll")
        self.finish(w / "cri_ware_unity.dll")

    # ---- tolua.dll: LuaJIT 2.1.0-beta3 (GC64) and tolua_runtime

    def tolua(self):
        w, a, lj, tl = self.work("tolua"), SRC / "tolua", THIRD / "luajit/src", THIRD / "tolua_runtime"
        need(a / "compat.h", a / "extra.c", a / "tolua.def", a / "patch_sources.py", lj / "ljamalg.c", lj / "vm_x64.dasc", lj / "host/minilua.c", lj.parent / "dynasm/dynasm.lua", tl / "tolua.c")
        (w / "host").mkdir(exist_ok=True)
        cc = [self.zig, "cc", "-O2", "-fno-sanitize=undefined", "-D_CRT_SECURE_NO_DEPRECATE"]
        # what LuaJIT generates for itself while it is built
        run(*cc, "host/minilua.c", "-o", w / "minilua.exe", cwd=lj)
        run(w / "minilua.exe", "../dynasm/dynasm.lua", "-LN", "-D", "WIN", "-D", "JIT", "-D", "FFI", "-D", "P64", "-o", (w / "host/buildvm_arch.h").as_posix(), "vm_x64.dasc", cwd=lj)
        run(*cc, *WINDOWS, "-DLUAJIT_ENABLE_GC64", f"-I{w / 'host'}", "-I.", "-I../dynasm", *sorted(f"host/{f.name}" for f in (lj / "host").glob("buildvm*.c")), "-o", w / "buildvm.exe", cwd=lj)
        run(w / "buildvm.exe", "-m", "peobj", "-o", (w / "lj_vm.obj").as_posix(), cwd=lj)
        libraries = [f"lib_{x}.c" for x in "base math bit string table io os package debug jit ffi".split()]
        for x in ("bcdef", "ffdef", "libdef", "recdef"):
            run(w / "buildvm.exe", "-m", x, "-o", (w / f"lj_{x}.h").as_posix(), *libraries, cwd=lj)
        run(w / "buildvm.exe", "-m", "folddef", "-o", (w / "lj_folddef.h").as_posix(), "lj_opt_fold.c", cwd=lj)
        run(sys.executable, "-I", a / "patch_sources.py", tl, lj, w)
        # bytecode.c can be left out of the repository: the rest builds just the same (compat.h)
        game = ["-DGAME_BYTECODE", a / "bytecode.c"] if (a / "bytecode.c").exists() else []
        if not game:
            print("note: without src\\tolua\\bytecode.c, tolua.dll can't load the scripts of the game")
        run(self.zig, "cc", "-include", a / "compat.h", "-Wno-error=implicit-function-declaration", "-Wno-error=int-conversion", "-Wno-error=incompatible-pointer-types", *WINDOWS, "-O2", "-fno-sanitize=undefined",
            "-DLUAJIT_ENABLE_GC64", "-DLUA_BUILD_AS_DLL", "-DLUA_CORE", "-DLUA_LIB", "-DWIN32", "-D_CRT_SECURE_NO_DEPRECATE", *game[:1], "-w", "-shared",
            w / "ljamalg.c", w / "lj_vm.obj", w / "tolua.c", *(tl / f"{x}.c" for x in "int64 uint64 pb lpeg struct cjson/strbuf cjson/lua_cjson cjson/fpconv".split()), a / "extra.c", *game[1:], a / "tolua.def",
            f"-I{w}", "-I.", f"-I{tl}", f"-I{tl / 'cjson'}", "-o", w / "tolua.dll", cwd=lj)
        self.finish(w / "tolua.dll")


# name, source, the Windows library behind it, the functions we answer, those that go straight through (with their ordinal
# where the caller imports by ordinal) and the options: only what UnityPlayer.dll, Mono and the crash handler import
SHIMS = [
    ("PORTATIL", "portable.c", "advapi32",
     "RegCreateKeyW RegCloseKey RegQueryValueExA RegSetValueExA RegDeleteValueA RegQueryValueExW RegCreateKeyExW RegSetValueExW RegOpenKeyExW PreferencesLeaving",
     "GetUserNameA OpenProcessToken GetTokenInformation GetSidSubAuthority CryptAcquireContextW CryptReleaseContext CryptGetHashParam CryptCreateHash CryptHashData CryptDestroyHash EventWriteTransfer EventUnregister EventRegister",
     (["-DPREFERENCES"], ["-ladvapi32", "-lshell32", "-lole32", "-luuid"])),
    ("PORTASH", "portable.c", "shell32", "SHGetKnownFolderPath SHGetFolderPathW ShellExecuteW ShellExecuteExW", "SHFileOperationW CommandLineToArgvW", ([], ["-ladvapi32", "-lshell32", "-lole32", "-luuid"])),
    ("PORTO", "portable.c", "ole32", "CoCreateInstance",
     "CoCreateFreeThreadedMarshaler PropVariantCopy CoSetProxyBlanket CoUninitialize CoCreateGuid CoTaskMemAlloc CoInitialize CoTaskMemFree CoInitializeEx PropVariantClear StringFromGUID2 RegisterDragDrop "
     "RevokeDragDrop OleInitialize OleUninitialize ReleaseStgMedium CoTaskMemRealloc CLSIDFromString IIDFromString StringFromCLSID CoInitializeSecurity",
     ([], ["-ladvapi32", "-lshell32", "-lole32", "-luuid"])),
    ("PORTW2", "network.c", "ws2_32", "bind@2 connect@4 sendto@20 gethostbyaddr@51 gethostbyname@52 WSAAsyncGetHostByName@103 WSAIoctl getaddrinfo getnameinfo",
     "accept@1 closesocket@3 getpeername@5 getsockname@6 getsockopt@7 htonl@8 htons@9 ioctlsocket@10 inet_addr@11 listen@13 ntohl@14 ntohs@15 recv@16 recvfrom@17 select@18 send@19 setsockopt@21 shutdown@22 socket@23 "
     "getprotobyname@53 gethostname@57 WSACancelAsyncRequest@108 WSAGetLastError@111 WSASetLastError@112 WSAStartup@115 WSACleanup@116 __WSAFDIsSet@151 WSASocketA WSASocketW freeaddrinfo inet_pton "
     "WSAWaitForMultipleEvents WSACreateEvent WSACloseEvent WSASendDisconnect WSAResetEvent WSAEventSelect WSAEnumNetworkEvents WSASend WSARecv",
     ([], ["-lws2_32"])),
    ("PORTPRX", "network.c", "ws2_32",
     "WinHttpOpen WinHttpCloseHandle WinHttpGetProxyForUrl WinHttpGetIEProxyConfigForCurrentUser InternetOpenA InternetConnectA InternetCrackUrlA InternetCloseHandle HttpOpenRequestA HttpSendRequestA HttpQueryInfoA",
     "", ([], ["-lws2_32"])),
]


def write_stubs(entry_points, sources, target):
    """The entry points the C# wrapper asks for and we do not implement: they do nothing and return the value the list says."""
    ours = set()
    for f in sources:
        ours.update(re.findall(r"^EXP [^(]*?\*?(\w+)\(", f.read_text(encoding="utf-8"), re.M))
    asked = {}
    for line in entry_points.read_text(encoding="utf-8").splitlines():
        if line and not line.startswith("#"):
            name, kind, value = line.split("\t")
            asked[name] = f"__declspec(dllexport) {kind} {name}(void) {{ return {value}; }}"
    extra = sorted(n for n in ours if n not in asked and not n.startswith("native_"))
    if extra:
        raise Missing(f"src\\audio implements entry points that entry_points.txt does not have: {extra}")
    lines = ["/* written by build_native.py */", "#include <stdint.h>", *(v for n, v in sorted(asked.items()) if n not in ours)]
    target.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def refresh_entry_points(wrapper, patcher):
    """entry_points.txt from the DllImport of the wrapper: one that creates something or says whether it is initialized returns 1."""
    need(wrapper, patcher)
    r = subprocess.run([str(patcher), "--natives", str(wrapper), "cri_ware_unity"], capture_output=True, text=True, encoding="utf-8")
    rows = [x.split("\t") for x in r.stdout.splitlines() if x.count("\t") == 2]
    if r.returncode or not rows:
        raise Missing(f"patcher.exe could not read {wrapper}: {r.stderr.strip() or r.returncode}")
    kinds = {"Single": "float", "Double": "double"}  # a floating point number is returned in another register
    one = re.compile(r"IsInitialized|_Create|_LoadAcb|_LoadAcf|_Allocate|_New$")
    found = {name.strip(): (kinds.get(kind.strip(), "int64_t"), 1 if one.search(method) else 0) for name, method, kind in rows}
    head = ["# The native functions that the C# wrapper of CRIWARE in the game (crimw.criware.runtime.dll) asks cri_ware_unity.dll for:",
            "# name, type it returns and what it returns if src\\audio does not implement it.",
            "# Rewritten with: python tools\\build_native.py --entry-points <crimw.criware.runtime.dll>"]
    target = SRC / "audio/entry_points.txt"
    target.write_text("\n".join(head + [f"{n}\t{k}\t{v}" for n, (k, v) in sorted(found.items())]) + "\n", encoding="utf-8", newline="\n")
    print(f"{target}: {len(found)} functions")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("parts", nargs="*", metavar="part", help="converter, shims, audio, tolua (all of them if none is given)")
    p.add_argument("--zig", help="where zig.exe is")
    p.add_argument("--out", type=Path, default=ROOT / "bin", help="where to leave what is built")
    p.add_argument("--ispc", type=Path, help="build bc7e.obj again with this ispc.exe")
    p.add_argument("--entry-points", type=Path, metavar="DLL", help="rewrite src\\audio\\entry_points.txt from this DLL and stop")
    a = p.parse_args()
    unknown = [x for x in a.parts if x not in PARTS]
    if unknown:
        p.error(f"unknown part {unknown[0]}: they are {', '.join(PARTS)}")
    if a.entry_points:
        return refresh_entry_points(a.entry_points, ROOT / "bin/patcher.exe")
    if a.ispc:
        need(a.ispc)
    # zig would keep its cache in AppData
    os.environ["ZIG_GLOBAL_CACHE_DIR"] = os.environ["ZIG_LOCAL_CACHE_DIR"] = str(WORK / "zig-cache")
    b = Builder(find_zig(a.zig), a.out.resolve())
    for part in PARTS:
        if part in (a.parts or PARTS):
            print(f"building {part}...", flush=True)
            b.converter(a.ispc.resolve() if a.ispc else None) if part == "converter" else getattr(b, part)()
    for f in b.done:
        print(f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.stat().st_size:>9}  {f.name}")


if __name__ == "__main__":
    main()
