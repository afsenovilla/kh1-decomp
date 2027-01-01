# The PC and Android port

The decompiled game of this repository running natively: a window, OpenGL 3.3 or OpenGL ES 3.0, a game pad or the
keyboard, sound and movies. It holds **no game data**: everything is read, while it runs, from the disc image of your
own copy of Kingdom Hearts Final Mix (Japan, PS2, SLPS-25198). Design, options and state: [docs/port.md](../docs/port.md).

It stands on [ShayVD/kh1-vita](https://github.com/ShayVD/kh1-vita), the PS Vita port by the kh1-decomp contributors
(MIT, [LICENSE](LICENSE)): `host/null`, `host/port`, `host/ovr`, `host/ovl`, `host/include`, `tools/` and `tests/host`
are its files, at commit `43ba98ff71deada708de232696bf8ebcf68db770`. `third_party/vita-port-kit` is vendored there
([LICENSE](third_party/vita-port-kit/LICENSE)). `host/pc`, `tools/pc` and `tests/pc` are this repository's own.

```sh
sudo dpkg --add-architecture i386 && sudo apt-get update
sudo apt-get install gcc-multilib binutils-mips-linux-gnu libsdl2-dev:i386
python3 port/build.py                          # out/pc-linux/kh1
out/pc-linux/kh1 /path/to/your/disc.iso
```
