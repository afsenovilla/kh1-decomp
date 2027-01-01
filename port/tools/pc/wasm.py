#!/usr/bin/env python3
"""The port for 64-bit systems and Android (docs/port.md "64 bits"): the same sources for wasm32, as C by wabt's wasm2c.

    python3 port/build.py --wasm [--native]     # out/pc-wasm/w2c; --native: also out/pc-wasm/kh1w, this machine's program

clang compiles each file to LLVM IR (wasmcc.py).  Then, on the IR's text, what the linker script, the assembler and a
register calling convention give on the other systems:
  - a name that is a place in another object (out/pc-wasm/aliases.ld, host/port/memmap.c, src/data/*.s) becomes that
    object plus the offset;
  - host/ovr/overrides.tsv's functions are defined as kh1c_<name>, so host/ovr's forms take the calls;
  - a call whose arguments or result are not the function's own (the game's K&R calls) goes through a pointer, which
    patch_w2c() leaves unchecked: the registers then hold what they hold, as on the PS2 and on ARM.
Needs $WASI_SDK (wasi-sdk 22) and $WASM2C (wabt 1.0.36's wasm2c; its wasm2c/ folder in $WASM2C_RT)."""
import glob
import json
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import census
import wasmcc

ROOT = census.ROOT
JOBS = os.cpu_count() or 4
NAME = re.compile(r'@("?)([\w.$]+)\1')
DEF = re.compile(r'^define .*?@"?([\w.$]+)"?\(')
DECL = re.compile(r'^declare .*?@"?([\w.$]+)"?\(')
VAR = re.compile(r'^@"?([\w.$]+)"? = (.*)$')
ATTR = re.compile(r"^(?:dso_local|internal|weak|weak_odr|linkonce_odr|hidden|local_unnamed_addr|unnamed_addr|noundef|signext|zeroext|nonnull|"
                  r"noalias|nocapture|readonly|writeonly|readnone|returned|inreg|extern_weak|private|available_externally|fastcc|"
                  r"immarg|writable|nofpclass\([^)]*\)|align \d+|dereferenceable(?:_or_null)?\(\d+\)|range\([^)]*\)|"
                  r"sret\([^)]*\)|byval\([^)]*\)|captures\([^)]*\)|dead_on_unwind|define|declare|call|tail|musttail|notail)\s+")


def typ(s):
    """the type a parameter or a result begins with, its attributes left out"""
    s = s.strip() + " "
    while True:
        m = ATTR.match(s)
        if not m:
            break
        s = s[m.end():]
    if s[0] in "{[<":
        d = 0
        for i, c in enumerate(s):
            d += c in "{[<"
            d -= c in "}]>"
            if not d:
                return s[:i + 1]
    return s.split()[0] if s.strip() else ""


def flat(s):
    """a (result, parameters) as wasm32 has it"""
    f = lambda t: "i32" if t in ("ptr", "i1", "i8", "i16") else t
    return f(s[0]), tuple(f(x) for x in s[1])


def val(s):
    """a parameter's value: its type and attributes left out"""
    s = s.strip() + " "
    for k in range(2):
        m = ATTR.match(s)
        while m:
            s = s[m.end():]
            m = ATTR.match(s)
        if not k:
            s = s[len(typ(s)):].lstrip()
    return s.strip()


def split(s):
    out, d, k = [], 0, 0
    for i, c in enumerate(s):
        d += c in "([{<"
        d -= c in ")]}>"
        if c == "," and not d:
            out.append(s[k:i])
            k = i + 1
    return out + [s[k:]] if s[k:].strip() else out


def close(s, i):
    """the index of the ) of the ( at i"""
    d = 0
    q = False
    for k in range(i, len(s)):
        c = s[k]
        if c == '"':
            q = not q
        if q:
            continue
        d += c == "("
        d -= c == ")"
        if not d:
            return k
    raise ValueError(s[:200])


def sig(line, name):
    """(result, parameters) of a define or declare"""
    i = re.search(r'@"?%s"?\(' % re.escape(name), line)
    a = i.end() - 1
    ps = [typ(x) for x in split(line[a + 1:close(line, a)])]
    return typ(line[:i.start()]), tuple(ps)


def nm(objs, defined):
    out = set()
    for o in objs:
        for l in open(o):
            m = DEF.match(l) if l.startswith("define") else None
            if m:
                out |= {m.group(1)} if defined else set()
                if defined and m.group(1).startswith("kh1c_"):
                    out.add(m.group(1)[5:])
                continue
            m = DECL.match(l) if l.startswith("declare") else None
            if m:
                if not defined and not m.group(1).startswith("llvm."):
                    out.add(m.group(1))
                continue
            m = VAR.match(l) if l.startswith("@") else None
            if m and (" external " in " " + m.group(2) or "extern_weak" in m.group(2)) != defined:
                out.add(m.group(1))
    return out


def rename_overrides(path, names):
    """a game file's own definition of an overridden function: kh1c_<name>"""
    s = open(path).read()
    mine = {m.group(1) for l in s.split("\n") for m in [DEF.match(l)] if m and " weak " not in l} & names
    if not mine:
        return
    lines, extra = s.split("\n"), []
    for i, l in enumerate(lines):
        m = DEF.match(l)
        if m and m.group(1) in mine:
            r, ps = sig(l, m.group(1))
            extra.append("declare %s @%s(%s)" % (r, m.group(1), ", ".join(ps)))
            lines[i] = l.replace("@" + m.group(1) + "(", "@kh1c_" + m.group(1) + "(", 1)
    open(path, "w").write("\n".join(lines + extra) + "\n")


def data_pieces(out):
    """src/data/*.s as one IR file of zeros and pointers; and the names inside a piece: {name: (piece, offset)}"""
    lines, inner, used = [], {}, set()
    known = set()
    for f in sorted(glob.glob(os.path.join(ROOT, "src/data/*.s"))):
        text = re.sub(r"/\*.*?\*/", "", open(f).read(), flags=re.S)
        name, parts, at = None, [], 0
        for l in text.split("\n"):
            t = l.replace(",", " ").split()
            if not t or t[0] in (".include",) or t[0].startswith("#"):
                continue
            if t[0] in ("PIECE", "PIECE_BEGIN"):
                name, size, align, parts, at = t[1], int(t[2], 0), int(t[3], 0), [], 0
                known.add(name)
            elif t[0] == ".section":  # (a piece written out: data_0063.s)
                name, size, align, parts, at = t[1][6:], 0, 16, [], 0
                known.add(name)
            elif t[0] == ".balign":
                align = int(t[1])
            if t[0] == "PIECE":
                lines.append("@%s = global [%d x i8] zeroinitializer, align %d" % (name, size, align))
            elif t[0] == "PIECE_BYTES":
                n = int(t[3], 0)
                parts.append(("[%d x i8]" % n, "zeroinitializer"))
                at += n
            elif t[0] == ".space":
                parts.append(("[%d x i8]" % int(t[1], 0), "zeroinitializer"))
                at += int(t[1], 0)
            elif t[0] == ".word":
                for w in t[1:]:
                    m = re.fullmatch(r"([A-Za-z_]\w*)(?:\+(\w+))?", w)
                    if m:
                        used.add(m.group(1))
                        parts.append(("ptr", "getelementptr (i8, ptr @%s, i32 %d)" % (m.group(1), int(m.group(2) or "0", 0))))
                    else:
                        parts.append(("i32", str(int(w, 0))))
                    at += 4
            elif t[0] == "PIECE_LABEL":
                inner[t[2]] = (name, int(t[3], 0))
                known.add(t[2])
            elif t[0] == "PIECE_END":
                size = max(size, at)
                tail = census.HOST_TAIL.get(name, 0)
                if tail:
                    parts.append(("[%d x i8]" % tail, "zeroinitializer"))
                lines.append("@%s = global <{ %s }> <{ %s }>, align %d" % (
                    name, ", ".join(p[0] for p in parts), ", ".join(" ".join(p) for p in parts), align))
            elif t[0] not in ("PIECE", "PIECE_BEGIN", ".section", ".balign", ".globl", ".type", ".size", name + ":"):
                sys.exit("wasm: %s: %s" % (f, l))
    for n in sorted(used - known):
        lines.append("declare void @%s()" % n if n.startswith("func_") or not n.startswith("D_") else "@%s = external global i8" % n)
    path = os.path.join(out, "data.ll")
    open(path, "w").write('target triple = "wasm32-unknown-wasi"\n' + "\n".join(lines) + "\n")
    return [path], inner


def places(objs, script, inner):
    """{name: an IR constant}"""
    where = {n: (b, o) for n, (b, o) in inner.items()}
    for l in open(script):
        m = re.match(r"(?:PROVIDE\()?(\w+) = (\w+)(?: \+ (0x[0-9a-fA-F]+|\d+))?\)?;", l)
        if m:
            where[m.group(1)] = (m.group(2), int(m.group(3) or "0", 0))
    for o in objs:
        for l in open(o):
            m = l.startswith("module asm") and re.search(r"\.set (\w+), ([A-Za-z_]\w*) \+ (0x[0-9a-fA-F]+|\d+)", l)
            if m and m.group(2) != "kh1_memmap":
                where[m.group(1)] = (m.group(2), int(m.group(3), 0))
    mem = open(os.path.join(ROOT, "host/port/memmap.c")).read()
    fixed = {m.group(1): int(m.group(2), 16) for m in re.finditer(r"^KH1_OFFSET\((\w+), (\w+)\);", mem, re.M)}
    for m in re.finditer(r"^KH1_REGION\((\w+), (\w+)\);", mem, re.M):
        where[m.group(1)] = ("kh1_memmap", int(m.group(2), 16) - 0x6A0000)

    def res(n):
        b, o = where[n]
        while b in where:
            b, k = where[b]
            o += k
        return b, o
    con = {n: "inttoptr (i32 %d to ptr)" % v for n, v in fixed.items()}
    base = {}
    for n in where:
        b, o = res(n)
        con[n] = "getelementptr (i8, ptr @%s, i32 %d)" % (b, o) if o else "@" + b
        base[n] = b
    return con, base


CALL = re.compile(r'\bcall\b')


def fix_file(src, dst, con, base, sigs, strong, datas, stats):
    lines = open(src).read().split("\n")
    here, have, used, k = {}, set(), set(), 0
    for l in lines:
        m = DEF.match(l) or DECL.match(l)
        if m:
            have.add(m.group(1))
            here[m.group(1)] = l.startswith("define")
        m = VAR.match(l)
        if m:
            have.add(m.group(1))
    out = []

    def use(m):
        n = m.group(2)
        if n in con and not here.get(n):
            if n in base:
                used.add(base[n])
            return con[n]
        return m.group(0)
    for l in lines:
        if l.startswith("module asm"):
            continue
        if l.startswith("define weak ") and DEF.match(l).group(1) in strong:  # (the other file's is the one)
            n = DEF.match(l).group(1)
            r, ps = sigs[n]
            out.append("declare %s @%s(%s)" % (r, n, ", ".join(ps)))
            l = l.replace("define weak ", "define internal ").replace("@%s(" % n, "@kh1weak_%s(" % n, 1).replace("internal hidden", "internal")
        if l.startswith("define "):  # a narrow parameter is narrowed by the function itself: K&R callers pass a whole int
            a = l.index("(", l.index("@"))
            e = close(l, a)
            l = l[:a] + re.sub(r"\b(signext|zeroext) ", "", l[a:e]) + l[e:]
        if l.startswith("declare "):
            n = DECL.match(l).group(1)
            if n in con:
                continue
            if n in datas:
                out.append("@%s = external global i8" % n)
                continue
            if n in sigs and not n.startswith("llvm."):
                r, ps = sigs[n]
                l = "declare %s @%s(%s)" % (r, n, ", ".join(ps))
            out.append(l)
            continue
        if l.startswith("@"):
            m = VAR.match(l)
            if " external " in " " + m.group(2) or "extern_weak" in m.group(2):
                if m.group(1) in con:
                    continue
                if m.group(1) in sigs:  # (a function another file calls data)
                    out.append("declare %s @%s(%s)" % (sigs[m.group(1)][0], m.group(1), ", ".join(sigs[m.group(1)][1])))
                    continue
            a = l.index("=")
            out.append(l[:a] + NAME.sub(use, l[a:]) if "@" in l[a:] else l)
            continue
        if "@" in l and not l.startswith("define"):
            l = NAME.sub(use, l)
            c = CALL.search(l)
            if c and l.startswith("  "):
                m = re.search(r'@("?)([\w.$]+)\1\(', l[c.end():])
                if m and (m.group(2) in sigs or m.group(2) in datas) and not m.group(2).startswith("llvm."):
                    n = m.group(2)
                    i = c.end() + m.start()
                    a = c.end() + m.end() - 1
                    e = close(l, a)
                    head = re.sub(r"\([^()]*\)\s*$", "", l[c.end():i])  # (a full function type: the result alone)
                    va = re.search(r"\([^()]*\.\.\.\)\s*$", l[c.end():i])
                    r, ps = typ(head), tuple(typ(x) for x in split(l[a + 1:e]))
                    want = sigs.get(n, ("data", ()))
                    if flat((r, ps)) != flat(want) and not (want[1] and want[1][-1] == "..." and ps[:len(want[1]) - 1] == want[1][:-1] and r == want[0]):
                        k += 1
                        stats.append((n, want, (r, ps)))
                        out.append('  %%kh1fix.%d = call ptr asm "", "=r,0"(ptr @%s)' % (k, n))
                        args = ", ".join(t + " " + val(x) for t, x in zip(ps, split(l[a + 1:e])))
                        l = l[:c.start()].replace("tail", "").replace("must", "") + "call %s %%kh1fix.%d(%s)" % (r + (" " + va.group(0).strip() if va else ""), k, args)
        out.append(l)
    for n in sorted(used - have):
        out.append("declare %s @%s(%s)" % (sigs[n][0], n, ", ".join(sigs[n][1])) if n in sigs else "@%s = external global i8" % n)
    text = "\n".join(out)
    if not (os.path.exists(dst) and open(dst).read() == text):  # (else the object of the last build stands)
        open(dst, "w").write(text)
        if os.path.exists(dst[:-3] + ".o"):
            os.remove(dst[:-3] + ".o")


def patch_w2c(d):
    p = os.path.join(d, "kh1-impl.h")
    s = open(p).read()
    i = s.index("#define DO_CALL_INDIRECT(")
    e = "DO_CALL_INDIRECT(table, t, x, __VA_ARGS__))"
    j = s.index(e) + len(e)
    s = s[:i] + """/* no check of the function's type (tools/pc/wasm.py) */
extern void *kh1_w2c_func(w2c_kh1 *instance, u32 x); /* host/pc/wasm/host.c: no such function */
#define CALL_INDIRECT(table, t, ft, x, ...) \\
  (((t)(LIKELY((x) < (table).size && (table).data[x].func) ? (void *)(table).data[x].func : kh1_w2c_func(instance, (x))))(__VA_ARGS__))""" + s[j:]
    # division by zero as the EE: no trap
    for a, b in (("       ? TRAP(DIV_BY_ZERO)                                        \\\n       : (UNLIKELY((x) == min && (y) == -1)) ? TRAP(INT_OVERFLOW) \\",
                  "       ? (ut)((x) < 0 ? 1 : -1)                                   \\\n       : (UNLIKELY((x) == min && (y) == -1)) ? (ut)(min)          \\"),
                 ("       ? TRAP(DIV_BY_ZERO)   \\\n       : (UNLIKELY((x) == min && (y) == -1)) ? 0 : (ut)((x) % (y)))",
                  "       ? (ut)(x)             \\\n       : (UNLIKELY((x) == min && (y) == -1)) ? 0 : (ut)((x) % (y)))"),
                 ("#define DIV_U(x, y) DIVREM_U(/, x, y)\n#define REM_U(x, y) DIVREM_U(%, x, y)",
                  "#define DIV_U(x, y) ((UNLIKELY((y) == 0)) ? (0 * (x) - 1) : ((x) / (y)))\n#define REM_U(x, y) ((UNLIKELY((y) == 0)) ? (x) : ((x) % (y)))")):
        if a not in s:
            sys.exit("wasm: wasm2c's text changed: " + a[:60])
        s = s.replace(a, b, 1)
    open(p, "w").write(s)
    # the whole program is one instance: a call through the table needs no other
    for f in glob.glob(os.path.join(d, "kh1_*.c")) + glob.glob(os.path.join(d, "kh1.c")):
        c = open(f).read()
        open(f, "w").write(re.sub(r"instance->w2c_T0\.data\[[^\]]+\]\.module_instance", "instance", c))


def sh(cmd, **kw):
    p = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if p.returncode:
        sys.exit("wasm: %s\n%s" % (" ".join(cmd)[:300], (p.stdout + p.stderr)[-6000:]))
    return p.stdout + p.stderr


def libc(out, objs, have):
    """the C library's types, from its own headers"""
    want = sorted(n for n in nm(objs, False) - have if re.match(r"(?!std(?:in|out|err)$)[a-z]", n))
    src, ll = os.path.join(out, "libc.c"), os.path.join(out, "libc.ll")
    head = "".join("#include <%s>\n" % h for h in ("stdio.h stdlib.h string.h strings.h math.h time.h errno.h unistd.h fcntl.h dirent.h "
                                                 "signal.h sys/stat.h sys/time.h ctype.h assert.h setjmp.h").split() if h != "setjmp.h")
    cc = [wasmcc.SDK + "/bin/clang", "--target=wasm32-wasi", "--sysroot=" + wasmcc.SDK + "/share/wasi-sysroot", "-D_GNU_SOURCE", "-w",
          "-D_WASI_EMULATED_SIGNAL", "-ferror-limit=0", "-fno-builtin", "-S", "-emit-llvm", "-o", ll, src]
    for _ in range(2):  # (the second time without the names that are not the library's)
        open(src, "w").write(head + "void *const all[] = {\n" + "".join("(void *)%s,\n" % n for n in want) + "0};\n")
        err = subprocess.run(cc, capture_output=True, text=True)
        if not err.returncode:
            break
        want = sorted(set(want) - set(re.findall(r"undeclared identifier '(\w+)'", err.stderr)))
    else:
        sys.exit("wasm: libc.c:\n" + err.stderr[:2000])
    return {m.group(1): sig(l, m.group(1)) for l in open(ll) for m in [DECL.match(l)] if m}


def link(out, objs, inner, native):
    json.dump([objs, inner, census.link_census.script], open(os.path.join(out, "link.json"), "w"))
    con, base = places(objs, census.link_census.script, inner)
    sigs, weak, datas = {}, {}, set()
    for o in objs:
        for l in open(o):
            m = VAR.match(l) if l.startswith("@") else None
            if m and not re.match(r"(?:\w+ )*?(?:external|extern_weak|internal|private) ", m.group(2)):
                datas.add(m.group(1))
            m = DEF.match(l) if l.startswith("define") else None
            if m and " internal " not in l:
                (weak if re.match(r"define (?:dso_local )?(?:weak|linkonce)", l) else sigs)[m.group(1)] = sig(l, m.group(1))
    strong = set(sigs)
    sigs = {**libc(out, objs, set(weak) | set(sigs) | datas), **weak, **sigs}
    datas -= set(sigs)
    for n in [n for n in con if con[n].startswith("@") and con[n][1:] in sigs]:
        sigs[n] = sigs[con[n][1:]]
    fixed = os.path.join(out, "fixed")
    os.makedirs(fixed, exist_ok=True)
    jobs, stats = [], []
    for i, o in enumerate(objs):
        if os.path.getsize(o) == 0:
            continue
        dst = os.path.join(fixed, "%04d_%s.ll" % (i, os.path.basename(o).split(".")[0]))
        fix_file(o, dst, con, base, sigs, strong, datas, stats)
        jobs.append(dst)
    open(os.path.join(out, "calls.txt"), "w").write("".join("%s: %s called as %s\n" % x for x in sorted(set(stats))))
    print("wasm: %d calls through a pointer, %d kinds (calls.txt)" % (len(stats), len(set(stats))))
    cc = [wasmcc.SDK + "/bin/clang", "--target=wasm32-wasi", "-O2", "-w", "-x", "ir", "-c"]

    def one(s):
        if os.path.exists(s[:-3] + ".o"):
            return None
        p = subprocess.run(cc + [s, "-o", s[:-3] + ".o"], capture_output=True, text=True)
        return (s + ":\n" + p.stderr[:600]) if p.returncode else None
    with ThreadPoolExecutor(JOBS) as ex:
        bad = [x for x in ex.map(one, jobs) if x]
    if bad:
        sys.exit("wasm: %d files:\n%s" % (len(bad), "\n".join(bad[:12])))
    rsp = os.path.join(out, "objs.rsp")
    open(rsp, "w").write("\n".join(j[:-3] + ".o" for j in jobs))
    wasm = os.path.join(out, "kh1.wasm")
    t = sh([wasmcc.SDK + "/bin/clang", "--target=wasm32-wasi", "--sysroot=" + wasmcc.SDK + "/share/wasi-sysroot", "-mexec-model=reactor",
            "-o", wasm, "@" + rsp, "-lwasi-emulated-signal", "-Wl,-z,stack-size=8388608", "-Wl,--initial-memory=536870912",
            "-Wl,--max-memory=536870912", "-Wl,--export=malloc", "-Wl,--export=__stack_pointer", "-Wl,--no-growable-memory"][:-1])
    print(t[:3000], "wasm: %s, %d bytes" % (os.path.relpath(wasm, ROOT), os.path.getsize(wasm)))
    w2c(out, native)
    return 0


def w2c(out, native):
    d = os.path.join(out, "w2c")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    rt = os.environ.get("WASM2C_RT", "/opt/wasi/wabt/wasm2c")
    sh([os.environ.get("WASM2C", "/opt/wasi/wabt/b/wasm2c"), os.path.join(out, "kh1.wasm"), "-n", "kh1", "--num-outputs", "32", "-o",
        os.path.join(d, "kh1.c")])
    patch_w2c(d)
    for f in ("wasm-rt.h", "wasm-rt-impl.h", "wasm-rt-impl.c", "wasm-rt-impl-tableops.inc", "wasm-rt-exceptions.h"):
        shutil.copy(os.path.join(rt, f), d)
    if not native:
        return
    fl = ["gcc", "-O1", "-w", "-I" + d, "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off",
          "-DWASM_RT_NONCONFORMING_UNCHECKED_STACK_EXHAUSTION=1", "-DWASM_RT_SKIP_SIGNAL_RECOVERY=1",
          "-DWASM_RT_TRAP_HANDLER=kh1_w2c_trap"] + sh(["sdl2-config", "--cflags"]).split()
    srcs = sorted(glob.glob(os.path.join(d, "*.c"))) + [os.path.join(ROOT, "host/pc/wasm/host.c")]
    nobj = os.path.join(out, "nobj")
    os.makedirs(nobj, exist_ok=True)
    o = [os.path.join(nobj, os.path.basename(f) + ".o") for f in srcs]
    with ThreadPoolExecutor(JOBS) as ex:
        list(ex.map(lambda p: sh(fl + ["-c", p[0], "-o", p[1]], cwd=ROOT), zip(srcs, o)))
    exe = os.path.join(out, "kh1w")
    sh(["gcc", "-o", exe] + o + ["-lSDL2", "-lGL", "-lm"])
    print("wasm: %s" % os.path.relpath(exe, ROOT))


if __name__ == "__main__":  # out/pc-wasm linked again as the last build left it
    out = os.path.join(ROOT, "out/pc-wasm")
    a, b, census.link_census.script = json.load(open(os.path.join(out, "link.json")))
    link(out, a, {n: tuple(x) for n, x in b.items()}, "--native" in sys.argv)
