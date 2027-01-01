#!/usr/bin/env python3
"""Score drafts of the main ELF's unmatched functions without the game's ELF.

  python3 tools/matching/noelf_check.py                 # every row of shift/drafts.tsv
  python3 tools/matching/noelf_check.py NAME DRAFT.c [MODE_DIR] [-v]

The reference is the committed export shift/unmatched/func_XXXXXXXX.s (words + relocations).
The draft is compiled with the kh1.toml rule of MODE_DIR (default src/hand/nostrict/) and its
.text.NAME section is compared word by word: the word with its relocated field as assembled
(the addend), the relocation type and the symbol (aliases of functions.tsv and sdk names
resolved to their address). Prints ours / original word counts and the LCS words off.
0 is a candidate only: `make` with the ELF decides.
"""
import csv, os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import kh1tool as K
from elf32 import Elf

CFG = K.load_config() if hasattr(K, "load_config") else None
OBJDUMP = "mips-linux-gnu-objdump"


def registry():
    return dict(K.load_registry())


def words(obj, section, reg):
    """[(word, ((type, address or name), ...)), ...] of one section."""
    out = subprocess.run([OBJDUMP, "-s", "-j", section, str(obj)], capture_output=True, text=True).stdout
    data = b"".join(bytes.fromhex("".join(l[1:].split("  ")[0].split()[1:]))
                    for l in out.splitlines() if re.match(r" [0-9a-f]+ ", l))
    rel = {}
    out = subprocess.run([OBJDUMP, "-r", "-j", section, str(obj)], capture_output=True, text=True).stdout
    for l in out.splitlines():
        m = re.match(r"([0-9a-f]{8}) (R_\S+)\s+(\S+)", l)
        if m:
            s = m.group(3)
            a = re.fullmatch(r"(?:func|D)_([0-9a-fA-F]{8})", s)
            rel.setdefault(int(m.group(1), 16), []).append((m.group(2), int(a.group(1), 16) if a else reg.get(s, s)))
    return [(int.from_bytes(data[i:i + 4], "little"), tuple(rel.get(i, ()))) for i in range(0, len(data), 4)]


def strip(w):
    while w and w[-1] == (0, ()):
        w = w[:-1]
    return w


def lcs_off(a, b):
    prev = [0] * (len(b) + 1)
    for x in a:
        cur = [0]
        for j, y in enumerate(b):
            cur.append(prev[j] + 1 if x == y else max(prev[j + 1], cur[j]))
        prev = cur
    return max(len(a), len(b)) - prev[-1]


def reference(name, td, reg):
    src = ROOT / "shift" / "unmatched" / f"{name}.s"
    sec = re.search(r"\.section\s+(\.text\.\w+)", src.read_text()).group(1)
    obj = td / f"{name}.ref.o"
    subprocess.run(["mips-linux-gnu-as", "-G0", "-march=r5900", "-EL", "-o", obj, src], check=True)
    return sec, strip(words(obj, sec, reg))


def compile_draft(draft, mode, td, cfg):
    fl = K.flags_for(cfg, mode.rstrip("/") + "/x.c")
    cc = K.TOOLCHAIN_DIR / fl.compiler / "bin/ee-gcc"
    acc = K.TOOLCHAIN_DIR / (fl.as_compiler or fl.compiler) / "bin/ee-gcc"
    s, o = td / "d.s", td / "d.o"
    dsec = [] if mode.startswith("src/sdk/") else ["-fdata-sections", "-fno-common"]
    r = subprocess.run([cc, "-S", "-x", "c", *fl.cflags.split(), *fl.ccflags.split(), "-ffunction-sections", *dsec,
                        f"-I{ROOT}/include", f"-I{ROOT}/src", "-o", s, draft], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{draft}: {r.stderr[-1500:]}")
    tool = [sys.executable, ROOT / "tools/kh1tool.py"]
    subprocess.run([*tool, "split-rodata", *(["--no-fill"] if fl.no_fill else []), s], check=True)
    subprocess.run([acc, "-c", "-x", "assembler", *fl.cflags.split(), "-o", o, s], check=True)
    subprocess.run([*tool, "fix-obj", o], check=True)
    return o


def main():
    verbose = "-v" in sys.argv
    args = [a for a in sys.argv[1:] if a != "-v"]
    if args:
        rows = [(args[0], args[1], args[2] if len(args) > 2 else "src/hand/nostrict/")]
    else:
        lines = [l for l in (ROOT / "shift/drafts.tsv").read_text().splitlines() if l and l[0] != "#"]
        rows = [(r["name"], r["draft"], r["mode"]) for r in csv.DictReader(lines, delimiter="\t")]
    reg, cfg = registry(), CFG
    exports = {}
    for p in (ROOT / "shift/unmatched").glob("*.s"):
        exports[re.search(r"\.section\s+\.text\.(\w+)", p.read_text()).group(1)] = p.stem
    for name, draft, mode in rows:
        with tempfile.TemporaryDirectory() as t:
            td = Path(t)
            sec, ref = reference(exports.get(name, name), td, reg)
            obj = compile_draft(Path(draft).resolve(), mode, td, cfg)
            heads = subprocess.run([OBJDUMP, "-h", obj], capture_output=True, text=True).stdout
            have = re.findall(r"\s(\.text\.\w+)", heads)
            use = sec if sec in have else f".text.{exports.get(name, name)}"
            if use not in have:
                print(f"{name}: no {sec} in the draft's object ({', '.join(have)})")
                continue
            ours = strip(words(obj, use, reg))
            print(f"{name}\t{len(ours)} / {len(ref)} words\t{lcs_off(ours, ref)} off\t{draft}")
            if verbose:
                import difflib
                f = lambda ws: [f"{w:08x} {r or ''}" for w, r in ws]
                print("\n".join(difflib.unified_diff(f(ref), f(ours), "original", "draft", lineterm="", n=1)))


if __name__ == "__main__":
    main()
