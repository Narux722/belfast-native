r"""What the game itself brings and the Windows player needs: its C# and its built-in data, out of the APK and the OBB.
All of it is the game's: it stays in build\, which git ignores.
"""
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import paths  # noqa: E402
from paths import Stop  # noqa: E402

# Unity's statistics, at an address that doesn't exist, of the same length
STATISTICS = (b"https://api.uca.cloud.unity3d.com/v1/events", b"https://cdp.cloud.unity3d.com/v1/events",
              b"https://config.uca.cloud.unity3d.com", b"https://perf-events.cloud.unity3d.com",
              b"https://dashboard.unity3d.com")
IN_APK = "assets/bin/Data/"


def fresh(folder):
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)


def csharp(obb, client=paths.ORIGINALS, base=paths.DLL_BASE, hotfix=paths.DLL_HOTFIX):
    """The DLL with the game's C#: the ones the OBB brings, with their code, and the ones the game downloads apart."""
    fresh(base)
    fresh(hotfix)
    with zipfile.ZipFile(obb) as z:
        for n in z.namelist():
            if "/hybridclr/patch/" in n and n.endswith(".dll"):
                (base / Path(n).name).write_bytes(z.read(n))
    for f in (client / "hybridclr/hotfix").glob("*.dll"):
        (hotfix / f.name).write_bytes(f.read_bytes())
    counts = len(list(base.iterdir())), len(list(hotfix.iterdir()))
    if not all(counts):
        raise Stop("the game's DLL are not where they should be: run setup client first")
    return counts


def data(apk, obb, out=paths.APK_DATA):
    """The Data folder of a Windows player, with what the game brings in its APK and its OBB: its first scene, Resources and
    the settings of the project. The .splitN are joined, and each serialized file goes through the converter (platform
    and textures)."""
    fresh(out)
    parts, files = {}, {}
    for archive in (apk, obb):
        with zipfile.ZipFile(archive) as z:
            for n in z.namelist():
                if not n.startswith(IN_APK) or n.endswith("/"):
                    continue
                short = n.removeprefix(IN_APK)
                if short.startswith("Managed/"):
                    continue  # IL2CPP's metadata: of no use to Mono
                if ".split" in short:
                    base, i = short.rsplit(".split", 1)
                    parts.setdefault(base, {})[int(i)] = z.read(n)
                else:
                    files[short] = z.read(n)
    for base, p in parts.items():
        files[base] = b"".join(p[i] for i in sorted(p))
    if "globalgamemanagers" not in files:
        raise Stop(f"{Path(apk).name} is not the game's APK")
    serialized = []
    for short, d in sorted(files.items()):
        if len(d) > 64 and d[:8] != b"UnityFS\0" and d[8:12] == b"\0\0\0\x16" and struct.unpack(">Q", d[24:32])[0] == len(d):
            serialized.append(short)
        if short == "globalgamemanagers":
            # UnityConnectSettings.m_Enabled: the boolean before its first address
            i = d.index(STATISTICS[0]) - 8
            if d[i:i + 4] != b"\1\0\0\0" or any(u not in d for u in STATISTICS):
                raise Stop("the game's settings are not the ones of this version")
            d = d[:i] + b"\0" + d[i + 1:]
            for u in STATISTICS:
                d = d.replace(u, b"http://127.0.0.1:9/".ljust(len(u), b"x"))
        target = out / short
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(d)
    pairs = "".join(f"{(out / s).as_posix()}\t{(out / s).as_posix()}\n" for s in serialized)
    r = subprocess.run([str(paths.CONVERTER), "4"], input=pairs, capture_output=True, text=True, encoding="utf-8")
    lines = [x.split("\t") for x in r.stdout.splitlines()]
    bad = [x for x in lines if x[0] != "ok"]
    if r.returncode or bad or len(lines) != len(serialized):
        raise Stop(f"converter.exe: code {r.returncode}, {bad[:5]}")
    return len(files), len(serialized)
