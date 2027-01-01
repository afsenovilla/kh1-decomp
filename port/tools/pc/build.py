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
for d in ("tools/host", "tools/vita", "tools/pc", "tools", "decomp/tools"):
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


def zero_pieces(out, win=False):
    """src/data/*.s with each piece as zeros of its size (tools/vita/build.py assemble_data, for x86)"""
    import wincc
    d = os.path.join(out, "data")
    os.makedirs(d, exist_ok=True)
    inc = open(os.path.join(ROOT, "include/data/piece.inc")).read()
    a = '.incbin "out/data/pieces/\\name\\().bin", \\off, \\len'
    b = '.incbin "out/data/pieces/\\name\\().bin"\n'
    if a not in inc or b not in inc:
        sys.exit("pc: include/data/piece.inc changed: the zero pieces need its two .incbin lines")
    inc = inc.replace(a, ".fill \\len, 1, 0").replace(b, ".fill \\size, 1, 0\n")
    if win:
        inc = wincc.text_for_pe(inc)[0]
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
        if win:
            src = wincc.text_for_pe(src)[0]
        tmp = os.path.join(d, f)
        open(tmp, "w").write(src)
        p = subprocess.run((["i686-w64-mingw32-as"] if win else ["as", "--32"]) + ["-o", tmp[:-2] + ".o", tmp], cwd=ROOT, capture_output=True, text=True)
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


def winthunks(out, objs, script):
    """The names the C library and Windows define, as jumps to their underscored forms; 0 for the weak ones nobody does"""
    weak = set()
    for o in objs:
        if os.path.exists(o + ".weak"):
            weak |= set(open(o + ".weak").read().split())
    defined, undefined = set(), census.nm(objs, False)
    for line in subprocess.run(["i686-w64-mingw32-nm", "-g", "--defined-only"] + objs, capture_output=True,
                               text=True).stdout.splitlines():  # (-g: a header's inline printf is a file's own)
        defined.add(line.split()[-1]) if len(line.split()) == 3 else None
    defined |= set(re.findall(r"^(?:PROVIDE\()?(\w+) =", open(script).read(), re.M))
    want = sorted(undefined - defined - {"___chkstk_ms", "__image_base__", "__bss_end__"})
    none = [n for n in want if n in weak]
    src = os.path.join(out, "thunks.s")
    with open(src, "w") as f:
        f.write(".text\n.globl _main\n_main: jmp main\n")
        for n in want:
            if n in weak:
                continue
            if n.startswith("__imp_"):
                f.write('.data\n.globl "%s"\n"%s": .long "_%s"\n.text\n' % (n, n, n[6:]))
            else:
                f.write('.globl "%s"\n"%s": jmp "_%s"\n' % (n, n, n))
    with open(script, "a") as f:
        f.write("".join("%s = ABSOLUTE(0);\n" % n for n in none))
    subprocess.run(["i686-w64-mingw32-as", "-o", src[:-2] + ".o", src], check=True)
    return src[:-2] + ".o"


def link_windows(out, objs, sdl):
    script = census.link_census.script
    objs = objs + [winthunks(out, objs, script)]
    res = os.path.join(out, "kh1.res.o")
    subprocess.run(["i686-w64-mingw32-windres", "-I", os.path.join(ROOT, "host/pc/win"),
                    os.path.join(ROOT, "host/pc/win/kh1.rc"), "-o", res], check=True)
    exe = os.path.join(out, "kh1.exe")
    rsp = os.path.join(out, "objs.rsp")
    open(rsp, "w").write("\n".join(objs + [res]))
    p = subprocess.run(["i686-w64-mingw32-gcc", "-static", "-mwindows", "-Wl,--large-address-aware", "-Wl,--disable-dynamicbase",
                        "-Wl,--stack,8388608", "-o", exe, "@" + rsp, script, os.path.join(sdl, "lib/libSDL2.a")]
                       + "-lpthread -lcomdlg32 -lsetupapi -lole32 -loleaut32 -limm32 -lversion -lwinmm -lgdi32".split(),
                       cwd=ROOT, capture_output=True, text=True, env=dict(os.environ, LC_ALL="C"))
    if p.returncode:
        errs = sorted(set(re.findall(r"undefined reference to .*|multiple definition of \S*", p.stderr)))
        open(os.path.join(out, "link.log"), "w").write(p.stderr)
        print("pc: the link fails (%d names):\n  %s" % (len(errs), "\n  ".join(errs[:60]) or p.stderr[-2000:]))
        return 1
    subprocess.run(["i686-w64-mingw32-strip", exe], check=True)
    print("pc: %s (%d objects, %d bytes)" % (os.path.relpath(exe, ROOT), len(objs), os.path.getsize(exe)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--headless", action="store_true", help="host/null/main.c's runner, with no window")
    ap.add_argument("--windows", action="store_true", help="out/pc-windows/kh1.exe, by mingw-w64 (needs $SDL2_MINGW, SDL's "
                    "SDL2-devel-*-mingw package's i686-w64-mingw32 folder, and a Linux build made before: it writes the data map)")
    ap.add_argument("--wasm", action="store_true", help="out/pc-wasm/w2c, the program as C for 64-bit systems (tools/pc/wasm.py)")
    ap.add_argument("--native", action="store_true", help="with --wasm: also out/pc-wasm/kh1w, that C compiled for this machine")
    ap.add_argument("--opt", default="-O2")
    a = ap.parse_args()
    out = os.path.join(ROOT, "out", "pc-headless" if a.headless else "pc-windows" if a.windows else "pc-wasm" if a.wasm else "pc-linux")
    cc = "gcc"
    os.makedirs(out, exist_ok=True)
    os.makedirs(os.path.join(ROOT, "out/gen"), exist_ok=True)
    gen = subprocess.run([sys.executable, "-I", "tools/kh1tool.py", "gen"], cwd=os.path.join(ROOT, "decomp"),
                         capture_output=True, text=True)
    if gen.returncode:
        sys.exit("pc: symbols.ld:\n" + gen.stdout + gen.stderr)
    if a.windows:
        cc = os.path.join(ROOT, "tools/pc/wincc.py")
        sdl_win = os.environ.get("SDL2_MINGW", "")
        if not os.path.exists(os.path.join(sdl_win, "lib/libSDL2.a")):
            sys.exit("pc: $SDL2_MINGW: no lib/libSDL2.a there")
        if not os.path.exists(os.path.join(ROOT, "out/gen/data.tsv")):
            sys.exit("pc: no data map: make the Linux build first (it has ELF objects to read the sizes from)")
        census.NM = "i686-w64-mingw32-nm"
        census_nm = census.nm  # (a function wincc.py renamed counts as defined: tools/host/ovlnative.py looks for each)
        census.nm = lambda objs, defined: census_nm(objs, defined) | {n[5:] for n in census_nm(objs, True)
                                                                      if defined and n.startswith("kh1c_")}
        os.environ["KH1_WIN_OVR"] = " ".join(census.ovr_names(False) + census.ovr_names(True))
    inner = {}
    if a.wasm:
        import wasm
        cc = os.path.join(ROOT, "tools/pc/wasmcc.py")
        if not os.path.exists(os.path.join(ROOT, "out/gen/data.tsv")):
            sys.exit("pc: no data map: make the Linux build first")
        census.nm = wasm.nm
    census.OUT = out
    census.DISC_ZERO = True
    census.CFLAGS[:] = [f for f in census.CFLAGS if f != "-O1"] + census.FLOAT_CFLAGS + [a.opt, "-ffp-contract=off", "-fno-ipa-ra"]
    files = census.game_files() + census.draft_files()
    with census.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        res = list(ex.map(lambda f: (census.compile_one if a.headless else compile_game)(cc, f), files))
    bad = [r for r in res if not r[1]]
    print("pc: %d / %d game files compile" % (len(res) - len(bad), len(res)))
    for p, _ok, errs in bad[:20]:
        print("  %s: %s" % (p, errs[0]))
    if bad:
        return 1
    if a.wasm:
        for p, _ok, _e in res:
            wasm.rename_overrides(os.path.join(out, p + ".o"), set(census.ovr_names(False)))
        data, inner = wasm.data_pieces(out)
    else:
        data = zero_pieces(out, a.windows)
    # the port's replacements of some game functions (host/ovr: HUD icons, the text's clock, renderer B's native path)
    if a.wasm:  # (the overlays' functions are renamed as they are compiled: tools/host/ovlnative.py's objects)
        census.ovr_overlay = lambda objs: [wasm.rename_overrides(o, set(census.ovr_names(True))) for o in objs]
    elif not a.windows:  # (wincc.py does it there)
        census.apply_overrides(res)
        census.OVR_TOOLS = ("readelf", "objcopy", "nm")
    census.PLATFORM_DIRS.append(("ovr", ()))
    if not a.headless:
        census.PLATFORM_DIRS[0] = ("null", ("main.c", "pad.c", "pcprof.c")) # the runner's own
        census.PLATFORM_DIRS.append(("pc", ()))
        if a.windows:
            census.PLATFORM_DIRS.append(("pc/win", ()))
        sdl = ["-I" + os.path.join(sdl_win, "include/SDL2")] if a.windows else ["-idirafter", "/usr/include"] if a.wasm else subprocess.run(["sdl2-config", "--cflags"], capture_output=True, text=True).stdout.split()
        flags = census.platform_flags
        census.platform_flags = lambda d, f: flags(d, f) + (sdl + ["-Ihost/null", "-Ihost/pc"] if d == "pc" else [])
    # (datamap refuses to run without the file; only its name is used here: load() above answers for it)
    isfile = Path.is_file
    Path.is_file = lambda s: True if s.name == "SLPS_251.98" else isfile(s)
    if not a.windows and not a.wasm:
        datamap.write_data_map(ROOT, [os.path.join(out, p + ".o") for p, _ok, _e in res] + data)
    Path.is_file = isfile
    census.assemble_data = lambda: data
    census.link_census(res, cc, jobs=os.cpu_count() or 4)
    if a.wasm:
        return wasm.link(out, census.link_census.objs, inner, a.native)
    if a.windows:
        return link_windows(out, census.link_census.objs, sdl_win)
    if not a.headless:
        return link(out, census.link_census.objs)
    return census.link_exe(census.link_census.objs, "gcc")


if __name__ == "__main__":
    sys.exit(main())
