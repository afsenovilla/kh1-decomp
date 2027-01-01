#!/usr/bin/env python3
"""clang for wasm32-wasi as the port's build calls gcc (tools/pc/wasm.py): a file's "object" is its LLVM IR, optimised,
which wasm.py then joins to the others (names, types) and compiles.  The wasi-sdk's C library is $WASI_SDK's."""
import os
import re
import subprocess
import sys

DROP = {"-m32", "-malign-double", "-msse2", "-mfpmath=sse", "-freg-struct-return", "-fno-ipa-ra", "-c", "-g", "-O2",
        "-fno-aggressive-loop-optimizations", "-fno-pic", "-fno-stack-protector"}
SDK = os.environ.get("WASI_SDK", "/opt/wasi/wasi-sdk-22.0")
CC = [SDK + "/bin/clang", "--target=wasm32-wasi", "--sysroot=" + SDK + "/share/wasi-sysroot", "-O2", "-fwrapv",
      "-fno-delete-null-pointer-checks", "-D_WASI_EMULATED_SIGNAL", "-Ihost/pc/wasm", "-include", "host/pc/wasm/compat.h",
      "-Wno-error=implicit-function-declaration", "-Wno-error=int-conversion", "-Wno-error=incompatible-function-pointer-types",
      "-Wno-error=implicit-int", "-Wno-error=return-type", "-Wno-error=return-mismatch", "-fno-builtin-printf"]


def no_nested(path):
    """gcc's nested functions, in three of the matched files: t3Init, called once, goes in the place of its call;
    func_001a7718's five and the variables they share come out of it, as the file's own (it does not call itself)"""
    s = open(path).read()
    t = s
    m = re.search(r"^    inline void t3Init\((\w+) \*k\) \{\n(.*?)^    \}\n", t, re.S | re.M)
    if m:
        t = t[:m.start()] + t[m.end():]
        t = t.replace("    t3Init(key);\n", "    {\n        %s *k = key;\n        {\n%s        }\n    }\n" % (m.group(1), m.group(2)), 1)
    head = "s32 func_001a7718(Arg7718 *a) {\n"
    i, j = t.find(head), t.find("    if (a->o->n38 + a->o->n3c < 3)")
    if i >= 0 and j > i and "    auto void " in t[i:j]:
        names = t[i + len(head):j]
        k = names.index("    auto void ")
        t = (t[:i] + "static Arg7718 *a;\n" + re.sub(r"^    (?=\w)", "    static ", names[:k], flags=re.M)
             + re.sub(r"^    auto .*\n", "", re.sub(r"^    void ", "    static void ", names[k:], flags=re.M), flags=re.M)
             + head.replace("*a)", "*a_)") + "    a = a_;\n" + t[j:])
    return t if t != s else None


def put(args, text):
    f = args[args.index("-o") + 1][:-2] + ".c"
    open(f, "w").write(text)
    return ["-I" + os.path.dirname(args[-1])] + args[:-1] + [f]


def main(args):
    if args[-1].endswith(".S"):
        open(args[args.index("-o") + 1], "w").close()
        return 0
    if "-E" in args:
        return subprocess.call(CC + [a for a in args if a not in DROP])
    if args[-1].startswith("src/ppp/"):
        t = no_nested(args[-1])
        if t:
            args = put(args, t)
    elif args[-1].startswith("ovl/"):  # a local pinned to a MIPS register
        s = open(args[-1]).read()
        t = re.sub(r'^(\s*register\b[^;=()]*?)\s*asm\("[^"]*"\)', r"\1", s, flags=re.M)
        if t != s:
            args = put(args, t)
    return subprocess.call(CC + [a for a in args if a not in DROP] + ["-S", "-emit-llvm"])


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
