#!/usr/bin/env python3
"""The PC build (docs/pc-port.md): the game's C and the port code as one 32-bit x86 program.

    python3 -I tools/pc/build.py                 # out/pc-linux/kh1
    python3 -I tools/pc/build.py --headless      # out/pc-headless/kh1-host, the null runner (no window)

Unlike tools/host/census.py --exe and tools/vita/build.py it needs NO file of the game to build: the data pieces and
the D_ blocks are zeros that host/port/lang.c fills from the player's disc at boot (docs/disc-support.md), the VU1
programs and the sound driver are read from the disc and run on the port's interpreters, and the one fact the tables
need from SLPS_251.98 (where .bss starts) is a number in decomp/docs/elf-notes.md.  So the program it makes holds no
byte of any disc."""
import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
for d in ("tools/host", "tools/vita", "tools", "decomp/tools"):
    sys.path.insert(0, os.path.join(ROOT, d))
import census  # noqa: E402
import datamap  # noqa: E402
import elf32  # noqa: E402

BSS = 0x00494080       # decomp/docs/elf-notes.md: .bss; the file's bytes are 0x00100000-0x00494068
FILE_END = 0x00494068


class NoElf:
    """What datamap.py and census.host_defs ask the retail ELF, answered without it."""
    def section(self, name):
        assert name == ".bss"
        return elf32.Section(0, ".bss", 8, 3, BSS, 0, 0x1E0F80)

    def vaddr_to_offset(self, a):
        return a - 0x100000 if 0x100000 <= a < BSS else None


_load = elf32.Elf.load


def load(path):
    return NoElf() if Path(path).name == "SLPS_251.98" else _load(path)


elf32.Elf.load = staticmethod(load)


def zero_pieces(out):
    """src/data/*.s with each piece as zeros of its size (tools/vita/build.py assemble_data, for x86)"""
    d = os.path.join(out, "data")
    os.makedirs(d, exist_ok=True)
    inc = open(os.path.join(ROOT, "include/data/piece.inc")).read()
    a = '.incbin "out/data/pieces/\\name\\().bin", \\off, \\len'
    b = '.incbin "out/data/pieces/\\name\\().bin"\n'
    if a not in inc or b not in inc:
        sys.exit("pc: include/data/piece.inc changed: the zero pieces need its two .incbin lines")
    inc = inc.replace(a, ".fill \\len, 1, 0").replace(b, ".fill \\size, 1, 0\n")
    open(os.path.join(d, "piece.inc"), "w").write(inc)
    objs = []
    for f in sorted(os.listdir(os.path.join(ROOT, "src/data"))):
        if not f.endswith(".s"):
            continue
        src = open(os.path.join(ROOT, "src/data", f)).read()
        src = src.replace('"include/data/piece.inc"', '"%s"' % os.path.join(d, "piece.inc"))
        src = re.sub(r"^(\s*)\.word\b", r"\1.long", src, flags=re.M)
        for name, n in census.HOST_TAIL.items():
            src = re.sub(r"^(\s*PIECE_END %s,.*)$" % name, r"\1\n\t.space 0x%x" % n, src, flags=re.M)
        tmp = os.path.join(d, f)
        open(tmp, "w").write(src)
        p = subprocess.run(["as", "--32", "-o", tmp[:-2] + ".o", tmp], cwd=ROOT, capture_output=True, text=True)
        if p.returncode:
            sys.exit("pc: %s does not assemble:\n%s" % (f, p.stderr[:2000]))
        objs.append(tmp[:-2] + ".o")
    return objs


# tools/vita/build.py's: the overlay area's first byte is called as a function (D_00F20000(cmd, arg)).  Nothing of
# the MIPS overlay may run here, so those calls, and only they, go to kh1_ovl_entry (host/pc/main.c)
OVL_CALL = re.compile(r"(?<![\w\s])(\s*)D_00F20000(\s*\(|\s*\)\s*\()|(\b(?:return|else|do)\s+)D_00F20000(\s*\()")


def compile_game(cc, path):
    """census.compile_one, a file that names the overlay entry through the preprocessor first"""
    if "D_00F20000" not in open(os.path.join(ROOT, path), errors="replace").read():
        return census.compile_one(cc, path)
    obj = os.path.join(census.OUT, path + ".o")
    os.makedirs(os.path.dirname(obj), exist_ok=True)
    p = subprocess.run([cc] + census.CFLAGS + census.game_flags(path) + ["-E", path], cwd=ROOT, capture_output=True, text=True)
    if p.returncode == 0:
        text = OVL_CALL.sub(lambda m: (m.group(3) + "kh1_ovl_entry" + m.group(4)) if m.group(3) is not None
                            else m.group(1) + "kh1_ovl_entry" + m.group(2), p.stdout)
        src = obj[:-2] + ".i"
        open(src, "w").write("int kh1_ovl_entry();\n" + text)
        p = subprocess.run([cc] + census.CFLAGS + census.game_flags(path) + ["-c", "-o", obj, src], cwd=ROOT,
                           capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"))
    return path, p.returncode == 0, [] if p.returncode == 0 else (census.first_error(p.stderr) or [p.stderr[-300:]])


def link(out, objs):
    exe = os.path.join(out, "kh1")
    extra = [census.link_census.script] if census.link_census.script else []
    rsp = os.path.join(out, "objs.rsp")
    open(rsp, "w").write("\n".join(objs))
    p = subprocess.run(["gcc", "-m32", "-no-pie", "-o", exe, "@" + rsp] + extra + ["-lSDL2", "-lpthread", "-lm"], cwd=ROOT,
                       capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"))
    if p.returncode:
        errs = sorted(set(re.findall(r"undefined reference to .*|multiple definition of \S*", p.stderr)))
        print("pc: the link fails (%d names):\n  %s" % (len(errs), "\n  ".join(errs[:60]) or p.stderr[-2000:]))
        return 1
    print("pc: %s (%d objects)" % (os.path.relpath(exe, ROOT), len(objs)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--headless", action="store_true", help="host/null/main.c's runner, with no window")
    ap.add_argument("--opt", default="-O2")
    a = ap.parse_args()
    out = os.path.join(ROOT, "out", "pc-headless" if a.headless else "pc-linux")
    os.makedirs(out, exist_ok=True)
    os.makedirs(os.path.join(ROOT, "out/gen"), exist_ok=True)
    gen = subprocess.run([sys.executable, "-I", "tools/kh1tool.py", "gen"], cwd=os.path.join(ROOT, "decomp"),
                         capture_output=True, text=True)
    if gen.returncode:
        sys.exit("pc: symbols.ld:\n" + gen.stdout + gen.stderr)
    census.OUT = out
    census.DISC_ZERO = True
    census.CFLAGS[:] = [f for f in census.CFLAGS if f != "-O1"] + census.FLOAT_CFLAGS + [a.opt, "-ffp-contract=off", "-fno-ipa-ra"]
    files = census.game_files() + census.draft_files()
    with census.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        res = list(ex.map(lambda f: (census.compile_one if a.headless else compile_game)("gcc", f), files))
    bad = [r for r in res if not r[1]]
    print("pc: %d / %d game files compile" % (len(res) - len(bad), len(res)))
    for p, _ok, errs in bad[:20]:
        print("  %s: %s" % (p, errs[0]))
    if bad:
        return 1
    data = zero_pieces(out)
    # the port's replacements of some game functions (host/ovr: HUD icons, the text's clock, renderer B's native path)
    census.apply_overrides(res)
    census.OVR_TOOLS = ("readelf", "objcopy", "nm")
    census.PLATFORM_DIRS.append(("ovr", ()))
    if not a.headless:
        census.PLATFORM_DIRS[0] = ("null", ("main.c", "pad.c", "pcprof.c")) # the runner's own
        census.PLATFORM_DIRS.append(("pc", ()))
        sdl = subprocess.run(["sdl2-config", "--cflags"], capture_output=True, text=True).stdout.split()
        flags = census.platform_flags
        census.platform_flags = lambda d, f: flags(d, f) + (sdl + ["-Ihost/null", "-Ihost/pc"] if d == "pc" else [])
    # (datamap refuses to run without the file; only its name is used here: load() above answers for it)
    isfile = Path.is_file
    Path.is_file = lambda s: True if s.name == "SLPS_251.98" else isfile(s)
    datamap.write_data_map(ROOT, [os.path.join(out, p + ".o") for p, _ok, _e in res] + data)
    Path.is_file = isfile
    census.assemble_data = lambda: data
    census.link_census(res, "gcc", jobs=os.cpu_count() or 4)
    if not a.headless:
        return link(out, census.link_census.objs)
    return census.link_exe(census.link_census.objs, "gcc")


if __name__ == "__main__":
    sys.exit(main())
