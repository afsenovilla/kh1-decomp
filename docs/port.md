# The PC and Android port

Status (2027-01-01): the whole game (517 files of the main executable and the overlays' C) builds and starts on Linux
and on Windows, and as a 64-bit program, which the Android app uses. **It has not been run with a real disc yet**: every
check so far uses a made-up disc with no game data (`port/tests/pc/blank_disc.py`), on which the main loop runs and
there is nothing to show.

## Running it

It needs a disc image (`.iso`) of your own Kingdom Hearts Final Mix disc (Japan, PS2, SLPS-25198), nothing extracted
from it. Put it beside the program, or start the program with its path, or set `iso=` in `kh1.cfg`; on Windows the
program asks for it when there is none. Saves go to `save/` beside the program.

The language is the disc's. Besides the Japanese original, the discs made with the English (v2.001 and 2026-02-26),
Spanish (v1.0) and Brazilian Portuguese fan patches are recognised (`port/tools/vita/discs.tsv`, by hash).

| key (`kh1.cfg`, or `--key=value`) | default | |
|---|---|---|
| `fullscreen` | 0 | also F11 or Alt+Enter |
| `width`, `height` | 1280, 720 | the window |
| `scale` | 2 | the picture's detail, times the PS2's (1 to 6) |
| `wide` | 1 | 16:9 with a wider view; 0: 4:3 |
| `swapox` | 0 | 1: cross (A) confirms, as on western consoles |
| `rcam` | 1 | the right stick turns the camera; `rcaminvx`, `rcaminvy` turn it the other way |
| `skipscenes` | 1 | START skips scenes and movies |
| `volume`, `sound`, `movies`, `rumble`, `vsync` | 100, 1, 1, 1, 1 | |

Keyboard: WASD the left stick, TFGH the right one, arrows the d-pad, K or space cross, L circle, J square, I triangle,
Q / E L1 / R1, 1 / 3 L2 / R2, Enter START, Backspace SELECT. Any controller SDL knows works as a DualShock 2.

On Android the app asks for the image once and reads it where it is. The touch controls are the left stick, the d-pad
(the command menu), the buttons, and a finger on the free right half for the camera; a controller hides them. The
config, the saves and the logs are in `Android/data/io.github.kh1port/files`, where an image copied as `game.iso` is
found too.

## Building

On Linux (see `.github/workflows/port.yml` for the packages):

```sh
python3 port/build.py                # out/pc-linux/kh1
python3 port/build.py --windows      # out/pc-windows/kh1.exe (needs $SDL2_MINGW and the Linux build made before)
xvfb-run -a sh build/port/tests/pc/run.sh     # the renderer against the GS's formulas
python3 port/build.py --wasm         # out/pc-wasm/w2c, the 64-bit program as C (needs $WASI_SDK, $WASM2C, $WASM2C_RT)
bash port/android/package.sh kh1.apk # the app, from it (needs the Android SDK, an NDK and $SDL2_SOURCE)
```

No file of the game is needed or read: the data pieces are zeros in the program and `host/port/lang.c` fills them from
the disc's `SLPS_251.98` at start, the VU1 programs and the sound driver are read from the disc and interpreted.

## How it works

- **The program is 32-bit**, as the game's structures hold 32-bit pointers. `port/build.py` lays kh1-vita's tree out as
  links in `build/port` and its tools compile the game's C with gcc (`tools/pc/build.py`).
- **Platform code** (`host/null`, `host/port`, `host/ovr`) is kh1-vita's: DMA chains, VIF/VU1, the GS memory model, the
  recorder that turns GS draws into a frame's commands, the SPU2 and IOP, the memory card, native overlays.
- **`host/pc`** is this port's: `main.c` (window, options, 59.94 Hz), `glr.c` (the recorder's commands drawn with
  OpenGL 3.3 or ES 3.0), `cg2glsl.c` (kh1-vita's generated Cg shaders as GLSL), `pad.c`, `audio.c`, `movie.c` (the PS2's
  own movie files, decoded as they play).
- **Windows** (`tools/pc/wincc.py`, `host/pc/win`): the C symbols have no leading underscore, since the game's names are
  used in assembly and linker scripts; `ctx.S` is the coroutine switch POSIX's ucontext gives elsewhere.

## 64 bits and Android

Many phones run 64-bit programs only, and the game's structures hold 32-bit pointers. As in the Tomba! 2 port, the same
sources are compiled for wasm32 (`tools/pc/wasmcc.py`), linked, and translated to C by wabt's wasm2c; that C, compiled
for any processor, keeps the game's memory as a block in which its 32-bit addresses are offsets.

- `tools/pc/wasm.py` does on the LLVM IR what the linker script and the assembler do elsewhere (names that are places
  inside other objects, overridden functions) and sends calls with other arguments than the function's through pointers,
  whose type the C does not check: the registers hold what they hold, as on the PS2.
- `host/pc/wasm/host.c` is the system under it: coroutines, OpenGL, window, pad, sound, files. `--wasm --native` links
  it for this machine as `out/pc-wasm/kh1w`, and `tests/pc/glr_wasm.py` runs the renderer's test through that path.
- There are no threads in it: the sound and the movies take their step once a frame (`audio.c`, `movie.c`).
- `port/android` is the app. CI starts it in an emulator (`tests/android/emulator.sh`).

## Still to do

- Run it with a real disc: nothing past the boot has been seen on PC.
- Android: how fast it runs on a phone is not known yet; published APKs need one signing key kept between versions.
- Texts of other languages from another region's disc: keep the disc's language separate from the disc the game runs
  from (`lang.c` reads both from one image today).
