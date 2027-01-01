#!/usr/bin/env python3
"""tests/pc/run.sh's renderer test through the 64-bit build's path (tools/pc/wasm.py): the same C as wasm32, translated,
with the host's OpenGL calls.  From build/port, after `port/build.py --wasm`; needs 64-bit SDL2 and an X display."""
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path[:0] = ["tools/pc", "tools/host", "tools/vita"]
import census  # noqa: E402
import wasm  # noqa: E402

OUT = os.path.join(wasm.ROOT, "out/pc-wasm-test")
os.makedirs(OUT, exist_ok=True)
files = re.findall(r"[\w./-]+\.c\b", re.search(r"^for c in (.*?); do", open("tests/pc/run.sh").read(), re.S | re.M).group(1))


def compile_one(f):
    o = os.path.join(OUT, f.replace("/", "_") + ".o")
    p = subprocess.run([sys.executable, "tools/pc/wasmcc.py", "-w", "-DKH1_HOST", "-Iinclude", "-Ihost/include", "-Ihost/null", "-Ihost/pc",
                        "-idirafter", "/usr/include", "-c", "-o", o, f], capture_output=True, text=True)
    return o if not p.returncode else sys.exit(f + "\n" + p.stderr[:3000])


with ThreadPoolExecutor(os.cpu_count()) as ex:
    objs = list(ex.map(compile_one, files))
census.link_census.script = os.path.join(OUT, "aliases.ld")
open(census.link_census.script, "w").close()
wasm.link(OUT, objs, {}, True)


def run(a):
    env = dict(os.environ, LP_NUM_THREADS="1", **({"KH1_GLES": "1"} if a[0] == "es" else {}))
    p = subprocess.run([os.path.join(OUT, "kh1w"), a[0], str(a[1])], capture_output=True, text=True, env=env)
    return "%s:%d exit %d: %s" % (a[0], a[1], p.returncode, (p.stdout + p.stderr).strip()[-400:]), p.returncode


with ThreadPoolExecutor(os.cpu_count()) as ex:
    res = list(ex.map(run, [(g, k) for g in ("gl", "es") for k in range(5)]))
print("\n".join(r[0] for r in res))
sys.exit(any(r[1] for r in res))
