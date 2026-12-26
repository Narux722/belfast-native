r"""A program or library compiled with zig differs in some twenty bytes from one folder to another: the date in its header, the
copy of it in the table of debug data, and the identifier of the .pdb, which comes from the paths. Here they are set to
zero, and the same code always gives the same file. Nothing else is touched.

  python -I tools\zero_date.py <file>...
"""
import struct
import sys
from pathlib import Path


def zero(file):
    b = bytearray(Path(file).read_bytes())
    pe = struct.unpack_from("<I", b, 60)[0]
    if b[:2] != b"MZ" or b[pe:pe + 4] != b"PE\0\0" or struct.unpack_from("<H", b, pe + 24)[0] != 0x20B:
        raise ValueError(f"{file} is not a 64-bit Windows program")
    sections, optional = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
    b[pe + 8:pe + 12] = bytes(4)
    rva, size = struct.unpack_from("<II", b, pe + 24 + 112 + 8 * 6)
    for i in range(sections):
        _, virtual, start, raw, offset = struct.unpack_from("<8sIIII", b, pe + 24 + optional + 40 * i)
        if size and start <= rva < start + max(virtual, raw):
            for d in range(rva - start + offset, rva - start + offset + size, 28):
                b[d + 4:d + 8] = bytes(4)
                at = struct.unpack_from("<I", b, d + 24)[0]
                if struct.unpack_from("<I", b, d + 12)[0] == 2 and b[at:at + 4] == b"RSDS":
                    b[at + 4:at + 20] = bytes(16)
    Path(file).write_bytes(b)


if __name__ == "__main__":
    for f in sys.argv[1:]:
        zero(f)
