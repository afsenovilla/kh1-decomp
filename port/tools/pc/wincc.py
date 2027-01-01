#!/usr/bin/env python3
"""i686-w64-mingw32-gcc as the port's build calls gcc (tools/pc/build.py --windows).

The game's names are written in assembly in many places (src/data/*.s, host/port/memmap.c, the linker's alias script),
with no leading underscore, so the whole program is compiled without it; winthunks() in build.py joins it to the C
library and Windows, whose names have it.  Each file goes through its assembly text, where
  - an ELF section's or symbol's attributes are left out (PE has none);
  - a weak reference becomes a plain one, listed in OBJ.weak: the link gives 0 to those nobody defines;
  - a function of KH1_WIN_OVR (host/ovr/overrides.tsv's names) is defined as kh1c_<name>, so host/ovr's form takes every
    call, the file's own too (on Linux objcopy makes the name weak)."""
import os
import re
import subprocess
import sys

CC = "i686-w64-mingw32-gcc"
FLAGS = ["-fno-leading-underscore", "-mno-ms-bitfields", "-mstackrealign", "-include", "host/pc/win/compat.h", "-Ihost/pc/win"]


def text_for_pe(s, names=()):
    weak, stand_in, alias = [], set(), []
    s = re.sub(r'^\s*\.(type|size)\b.*$', "", s, flags=re.M)
    s = re.sub(r'^(\s*)\.section\s+\.data[^,\n]*,\s*"aw".*$', r"\1.data", s, flags=re.M)
    labels = set(re.findall(r"^([A-Za-z_][\w$]*):", s, re.M))

    s0 = s

    def w(m):
        if m.group(1) in labels:  # (a file's own stand-in for another file's function)
            stand_in.add(m.group(1))
            return m.group(0)
        if re.search(r"^\s*\.set\s+%s," % re.escape(m.group(1)), s0, re.M):  # a weak alias host/ovr takes the name of
            alias.append(m.group(1))
            return ""
        weak.append(m.group(1))
        return ""
    s = re.sub(r"^\s*\.weak\s+(\S+)$", w, s, flags=re.M)
    for n in alias:
        s = re.sub(r"^\s*\.set\s+%s,.*$" % re.escape(n), "", s, flags=re.M)
    for n in labels & set(names) - stand_in:
        s = re.sub(r"^(\s*\.(?:globl|def)\s+)%s(?=[;\s])" % n, r"\1kh1c_" + n, s, flags=re.M)
        s = re.sub(r"^%s:" % n, "kh1c_%s:" % n, s, flags=re.M)
    return s, weak


def main(args):
    if "-c" not in args or args[-1].endswith(".S"):
        return subprocess.call([CC] + FLAGS + args)
    obj = args[args.index("-o") + 1]
    p = subprocess.run([CC] + FLAGS + [a for a in args if a not in ("-c", "-g")] + ["-S"], capture_output=True, text=True)
    sys.stderr.write(p.stderr)
    if p.returncode:
        return p.returncode
    asm = open(obj).read()  # (-o OBJ: the text, for a moment)
    # (host/ovr's own forms keep their names; a native overlay's sources and the game's are renamed)
    names = [] if args[-1].startswith("host/") else os.environ.get("KH1_WIN_OVR", "").split()
    out, weak = text_for_pe(asm, names)
    p = subprocess.run(["i686-w64-mingw32-as", "-o", obj], input=out, text=True)
    open(obj + ".weak", "w").write("\n".join(weak))
    return p.returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
