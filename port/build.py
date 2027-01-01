#!/usr/bin/env python3
"""Builds the PC port (docs/port.md):

    python3 port/build.py                  # out/pc-linux/kh1
    python3 port/build.py --windows        # out/pc-windows/kh1.exe
    python3 port/build.py --headless       # out/pc-headless/kh1-host, the runner with no window
    python3 port/build.py --wasm           # out/pc-wasm/w2c, the 64-bit program as C, for port/android (after the first)

The port's sources come from ShayVD/kh1-vita, a repository that holds this one as its `decomp` folder and links to
what it takes from it.  The same tree is laid out here as links in build/port (git-ignored): port/'s host, tools,
third_party and tests beside this repository's src, include, ovl, ...  So its tools run there unchanged."""
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(REPO, "build", "port")


def link(target, name):
    path = os.path.join(WORK, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    rel = os.path.relpath(os.path.join(REPO, target), os.path.dirname(path))
    if os.path.islink(path):
        if os.readlink(path) == rel:
            return
        os.remove(path)
    os.symlink(rel, path)


def workspace():
    os.makedirs(os.path.join(REPO, "out"), exist_ok=True)
    link(".", "decomp")
    for n in ("src", "include", "ovl", "nonmatchings", "shift", "out", "docs", "kh1.ld", "kh1.toml", "layout.tsv",
              "functions.tsv", "data_relocs.tsv"):
        link(n, n)
    for n in ("host", "third_party", "tests"):
        link("port/" + n, n)
    for n in os.listdir(os.path.join(REPO, "port", "tools")):
        link("port/tools/" + n, "tools/" + n)
    for n in ("elf32.py", "kh1tool.py", "shift"):
        link("tools/" + n, "tools/" + n)
    return WORK


if __name__ == "__main__":
    w = workspace()
    if sys.argv[1:] == ["--workspace"]:
        print(w)
        sys.exit(0)
    sys.exit(subprocess.call([sys.executable, "-I", os.path.join(w, "tools/pc/build.py")] + sys.argv[1:], cwd=w))
