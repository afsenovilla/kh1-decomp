#!/usr/bin/env python3
"""A disc image with no game data that the PC build boots from (no player's disc needed, none of its bytes inside):

    python3 -I tests/pc/blank_disc.py OUT.iso        (after a build: it reads out/gen/discmap.c)
    out/pc-linux/kh1 --discany=1 --frames=300 OUT.iso

tests/host/fake_disc.py's image with an SLPS_251.98 made up here: Final Mix's layout (one segment at 0x100000), zeros
everywhere but the pointers host/port/lang.c checks (their PS2 addresses, which the sources name).  The game's main
loop, window, sound and pacing run on it; the title has nothing to show."""
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
text = open(os.path.join(ROOT, "out/gen/discmap.c")).read()


def table(name):
    body = text[text.index("const %s[] = {" % name):]
    return re.findall(r"^    \{(.*)\},", body[:body.index("\n};")], re.M)


def num(s):
    return int(s.strip().rstrip("u"), 0)


slots = [[num(x) for x in r.split(",")] for r in table("KH1DiscSlot kh1_disc_slots")]
SIZE, AT = 0x394068, 0x1000
img = bytearray(SIZE)
for row in table("KH1DiscPiece kh1_disc_pieces"):
    _dst, va, size, first, n = row.split(",")
    for off, ps2 in slots[num(first):num(first) + num(n)]:
        struct.pack_into("<I", img, num(va) - 0x100000 + off, ps2)
head = b"\x7fELF\x01\x01\x01" + bytes(9) + struct.pack("<HHIIIIIHHHHHH", 2, 8, 1, 0x100008, 52, 0, 0, 52, 32, 1, 40, 0, 0)
head += struct.pack("<8I", 1, AT, 0x100000, 0x100000, SIZE, 0x575018, 7, AT)
out = sys.argv[1]
elf = out + ".elf"
open(elf, "wb").write(head + bytes(AT - len(head)) + img)
r = subprocess.call([sys.executable, "-I", os.path.join(ROOT, "tests/host/fake_disc.py"), out, "--elf", elf])
os.remove(elf)
sys.exit(r)
