r"""What is needed of Unity and of Live2D, taken out of the files the person downloaded. Nothing is run or installed, and
nothing here goes to the internet.

Unity's package is made for macOS: a XAR archive with, inside, a cpio in gzip. It is read in one pass.
"""
import struct
import sys
import xml.etree.ElementTree as ET
import zipfile
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import paths  # noqa: E402
from paths import Stop  # noqa: E402

PLAYER = "./Variations/win64_player_nondevelopment_mono/"
# the rest of that folder is of no use here: debug symbols and NVIDIA's DLSS
USED = ("WindowsPlayer.exe", "UnityPlayer.dll", "UnityCrashHandler64.exe", "MonoBleedingEdge/", "Data/Resources/", "Data/Managed/")
CUBISM = {"Core/dll/windows/x86_64/Live2DCubismCore.dll", "Core/LICENSE.md", "Core/RedistributableFiles.txt"}


def player(package, out):
    """The files of Unity's Windows player, into `out`. Returns how many."""
    count = 0
    with open(package, "rb") as f:
        if f.read(4) != b"xar!":
            raise Stop(f"{package.name} is not Unity's package")
        head, _, size, _, _ = struct.unpack(">HHQQI", f.read(24))
        f.seek(head)
        toc = ET.fromstring(zlib.decompress(f.read(size)))
        data = next(x for x in toc.iter("file") if x.findtext("name") == "Payload").find("data")
        f.seek(head + size + int(data.findtext("offset")))
        left, z, buf = int(data.findtext("length")), zlib.decompressobj(31), bytearray()

        def have(n):
            nonlocal left
            while len(buf) < n:
                b = f.read(min(left, 1 << 20))
                if not b:
                    raise Stop(f"{package.name} is cut: download it again")
                left -= len(b)
                buf.extend(z.decompress(b))

        while True:
            have(76)
            if buf[:6] != b"070707":
                raise Stop(f"{package.name} is not Unity's package")
            name_size, file_size = int(buf[59:65], 8), int(buf[65:76], 8)
            have(76 + name_size + file_size)
            name, mode = buf[76:76 + name_size - 1].decode(), int(buf[18:24], 8)
            if name == "TRAILER!!!":
                return count
            short = name.removeprefix(PLAYER)
            if short != name and mode & 0o170000 == 0o100000 and short.startswith(USED) and not short.endswith(".pdb"):
                if ".." in Path(short).parts:
                    raise Stop(f"strange name in {package.name}: {name}")
                paths.write(out / short, bytes(buf[76 + name_size:76 + name_size + file_size]))
                count += 1
            del buf[:76 + name_size + file_size]


def live2d(package, out):
    with zipfile.ZipFile(package) as z:
        for n in z.namelist():
            if n.partition("/")[2] in CUBISM:
                paths.write(out / Path(n).name, z.read(n))
    if not (out / "Live2DCubismCore.dll").is_file():
        raise Stop(f"{package.name} doesn't have Live2DCubismCore.dll")
