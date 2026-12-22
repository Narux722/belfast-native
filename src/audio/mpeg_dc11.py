r"""pl_mpeg.h with the DC of intra blocks at 11 bits: the videos of Sofdec Prime are MPEG-1 with that one difference (their
user data says so: TMPGEXS/IDCPREC = 3). And one fix.
  python -I mpeg_dc11.py <pl_mpeg.h> <target.h>
"""
import sys
from pathlib import Path

CHANGES = [  # text, replacement, times: the length tables go on up to 11, as in MPEG-2
    ("\t{       0,    8}, {      -1,    0},  //   8: 1111 11x\n",
     "\t{       0,    8}, {  9 << 1,    0},  //   8: 1111 11x\n\t{       0,    9}, { 10 << 1,    0},  //   9: 1111 111x\n\t{       0,   10}, {       0,   11},  //  10: 1111 1111x\n", 1),
    ("\t{       0,    8}, {      -1,    0},  //   8: 1111 111x\n",
     "\t{       0,    8}, {  9 << 1,    0},  //   8: 1111 111x\n\t{       0,    9}, { 10 << 1,    0},  //   9: 1111 1111x\n\t{       0,   10}, {       0,   11},  //  10: 1111 1111 1x\n", 1),
    ("] = 128;", "] = 1024;", 9),
    ("self->block_data[0] <<= (3 + 5);", "self->block_data[0] *= 32;", 1),
    # with half-pixel motion it reads one row and one column more: in a broken video, outside the frame
    ("if (si > max_address || di > max_address)", "if (si > max_address || si + (odd_v ? dw : 0) + odd_h > max_address || di > max_address)", 1),
]
source = Path(sys.argv[1])
t = source.read_text(encoding="utf-8")
for old, new, times in CHANGES:
    if t.count(old) != times:
        raise SystemExit(f"{source}: this text should be there {times} times and is there {t.count(old)}:\n{old}")
    t = t.replace(old, new)
Path(sys.argv[2]).write_text(t, encoding="utf-8", newline="\n")
