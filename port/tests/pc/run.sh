#!/bin/sh
# the GL renderer's test on desktop GL 3.3 and GLES 3.0 (Mesa's llvmpipe does; needs 32-bit SDL2 and an X display)
set -e
cd "$(dirname "$0")/../.."
W=${W:-/tmp/kh1-pc-test}; mkdir -p "$W"; rm -f "$W/failed"
for c in host/null/gsregs.c host/null/gsmem.c host/null/gsqueue.c tests/host/vu1_none.c host/port/canvas.c host/port/batch.c \
  host/port/vertex.c host/port/target.c host/port/drawstate.c host/port/blend.c host/port/atest.c host/port/depth.c \
  host/port/sampler.c host/port/texfmt.c host/port/texfunc.c host/port/primasm.c host/port/ring.c \
  third_party/vita-port-kit/vita/runtime/ring/vpk_ring.c host/port/cmdbuf.c host/port/drawstat.c host/port/palcache.c \
  host/port/texcache.c host/port/shadergen.c host/port/gxmrec.c host/port/natdraw.c host/port/fog.c \
  host/pc/glr.c host/pc/cg2glsl.c tests/pc/glr_test.c; do
  echo "$c"
done | xargs -P 8 -I{} sh -c 'o="$1/$(echo {} | tr / _).o"; gcc -m32 -malign-double -msse2 -mfpmath=sse -ffunction-sections -O1 -g -w -DKH1_HOST -Iinclude -Ihost/include -Ihost/null -I/usr/include/SDL2 -c {} -o "$o"' sh "$W"
gcc -m32 -Wl,--gc-sections -o "$W/glr_test" "$W"/*.o -lSDL2 -lm
for p in gl:0 gl:1 gl:2 gl:3 gl:4 es:0 es:1 es:2 es:3 es:4; do echo "$p"; done |
  xargs -P "$(nproc)" -I{} sh -c 'p={}; LP_NUM_THREADS=1 "$1/glr_test" "${p%:*}" "${p#*:}" > "$1/$p.log" 2>&1 || touch "$1/failed"' sh "$W"
grep -H "^glr_test\|^  " "$W"/??:?.log | sed "s|$W/||"
[ ! -e "$W/failed" ]
