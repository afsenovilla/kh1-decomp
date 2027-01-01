/* The GL renderer against the GS's formulas (no game data).  Every vertex variant compiles (kh1_glr_init), every fragment
 * key of a sweep links, then frames recorded through cmdbuf.c with real GS registers: a cover with a known destination
 * colour, then a triangle pair with a random state over it, its pixels read back from the target and compared with
 * blend.h's kh1_blend_gs (and atest.h's decision), texfunc.h's texture function for the textured ones.
 *   glr_test [gl | es [PART]]    a hidden SDL window; es: a GLES 3.0 context; PART 0 - 4: one of them alone */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "common.h"
#include "gsmem.h"
#include "platform/atest.h"
#include "platform/cmdbuf.h"
#include "platform/natdraw.h"
#include "platform/shadergen.h"
#include "platform/texfmt.h"
#include "platform/texfunc.h"
#include "platform/vertex.h"
#include "../../host/pc/glr.h"

int kh1_glr_program_ok(const KH1ShaderKey *k, u32 vi);
f32 kh1_render_scale = 1.0f;
u8 *kh1_natjc_dummy;
static u32 texels[64 * 64], palette[256];
const u32 *kh1_pipes_frame_texels(s32 slot) { return slot == 3 ? texels : 0; }
const u32 *kh1_pipes_frame_pal(s32 slot) { return slot == 2 ? palette : 0; }
void kh1_pc_log(const char *fmt, ...) { va_list v; va_start(v, fmt); vprintf(fmt, v); va_end(v); }

static u32 seed = 12345;
static u32 rnd(void) { seed = seed * 1664525 + 1013904223; return seed >> 8; }
static KH1CmdRec r;
static u32 shot[1024 * 1024];
static int fails;

static void quad(KH1GpuVert *v, f32 x0, f32 y0, f32 x1, f32 y1, f32 z, u32 c, f32 s1, f32 t1) {
    static const u8 k[6] = { 0, 1, 2, 2, 1, 3 };
    u32 i;
    memset(v, 0, 6 * sizeof *v);
    for (i = 0; i < 6; i++) {
        v[i].x = k[i] & 1 ? x1 : x0;
        v[i].y = k[i] & 2 ? y1 : y0;
        v[i].z = z;
        v[i].s = k[i] & 1 ? s1 : 0;
        v[i].t = k[i] & 2 ? t1 : 0;
        v[i].q = 1;
        memcpy(v[i].rgba, &c, 4);
        v[i].f = 255;
    }
}
static void regs0(KH1DrawRegs *d, u32 psm) {
    memset(d, 0, sizeof *d);
    d->prim = 3;
    d->frame_lo = 0xD0 | 8 << 16 | psm << 24; /* the 3D target */
    d->zbuf_lo = 0x70 | 1 << 24;
    d->test_lo = 1 << 16 | 1 << 17;           /* ZTE, ALWAYS */
    d->tex1_lo = 0;
}
static void pass_of(const KH1DrawRegs *d, KH1RenderPass *p) {
    KH1Canvas c;
    memset(&c, 0, sizeof c);
    c.vw = 8192;
    kh1_target_of(d->frame_lo, d->frame_hi, d->zbuf_lo, d->zbuf_hi, d->test_lo, 511 << 16, 383 << 16, 0, 0, &c, 1.0f, p);
}
static u32 diff(u32 a, u32 b) {
    u32 i, m = 0;
    for (i = 0; i < 24; i += 8) {
        s32 e = (s32)(a >> i & 255) - (s32)(b >> i & 255);
        if (e < 0) e = -e;
        if ((u32)e > m) m = (u32)e;
    }
    return m;
}

static void links(void) {
    u32 i, n = 0, bad = 0;
    for (i = 0; i < 250; i++) {
        KH1DrawRegs d;
        KH1DrawState s;
        KH1VertKey vk;
        u32 q;
        regs0(&d, rnd() % 3 == 0);
        d.prim |= (rnd() & 1) << 4 | (rnd() & 1) << 5 | (rnd() & 1) << 6 | (rnd() & 1) << 8;
        d.alpha_lo = rnd() & 0xFF;
        if ((d.alpha_lo & 3) == 3) d.alpha_lo &= ~3u;
        d.alpha_hi = rnd() & 0xFF;
        d.test_lo |= rnd() & 0x7FFF;
        d.tex0_lo = 0x2000 | 1 << 14 | (const u32[]){ 0, 1, 2, 0x13, 0x14 }[rnd() % 5] << 20 | 6u << 26 | 2u << 30;
        d.tex0_hi = 1 | (rnd() & 1) << 2 | (rnd() & 3) << 3;
        d.clamp_lo = rnd() & 15;
        d.tex1_lo = (rnd() & 1) << 5;
        kh1_drawstate_of(&d, &s);
        for (q = 0; q < s.n; q++) {
            kh1_vertkey_of(&s.pipe[q], &vk);
            n++;
            bad += !kh1_glr_program_ok(&s.pipe[q].shader, kh1_vertkey_index(&vk));
        }
        if (s.setup) n++, bad += !kh1_glr_program_ok(&s.setup_pipe.shader, 0);
    }
    printf("glr_test: links: %u pipelines, %u failed, %u programs\n", n, bad, kh1_glr_programs);
    fails += bad != 0;
}

static void frame(void) {
    kh1_cmd_frame(&r);
    kh1_glr_frame(&r);
    kh1_cmd_reset_frame(&r);
}

static void blends(int tex, int native) {
    u32 i, j, worst = 0, off = 0, fetched = 0, w, h, big = 0;
    f32 mats[16];
    (void)native;
    for (i = 0; i < 16; i++) { /* 16 frames of 48 tiles (most states a new program) */
        u32 dst[48], src[48], want[48], fix[48], kind[48];
        KH1DrawRegs d;
        KH1DrawState s;
        KH1RenderPass p;
        KH1GpuVert v[6];
        u32 psm = i & 1;
        if (tex) {
            for (j = 0; j < 64 * 64; j++) texels[j] = tex == 2 ? rnd() & 255 : rnd() ^ rnd() << 16;
            for (j = 0; j < 256; j++) palette[j] = rnd() ^ rnd() << 16;
            kh1_cmd_texture(&r, 0x2000 | 1 << 14 | (tex == 2 ? 0x13 : 0) << 20 | 6u << 26 | 2u << 30, 1 | 1 << 2, 3, 1, 4096);
            if (tex == 2) kh1_cmd_clut(&r, 0x2000 | 1 << 14 | 0x13 << 20 | 6u << 26 | 2u << 30, 1 | 1 << 2, 2, 1);
        }
        for (j = 0; j < 48; j++) {
            f32 x = (f32)(j % 8 * 32), y = (f32)(j / 8 * 32);
            dst[j] = (rnd() ^ rnd() << 12) & 0xFFFFFF | (rnd() % 129) << 24;
            regs0(&d, psm);
            pass_of(&d, &p);
            kh1_drawstate_of(&d, &s);
            quad(v, x, y, x + 32, y + 32, 0.5f, dst[j], 0, 0);
            kh1_cmd_prim(&r, &s, &p, v, 6, 1);
        }
        for (j = 0; j < 48; j++) {
            f32 x = (f32)(j % 8 * 32), y = (f32)(j / 8 * 32);
            u32 at, as, ok, cs;
            regs0(&d, psm);
            d.prim |= 1 << 6;
            src[j] = rnd() ^ rnd() << 16;
            d.alpha_lo = (rnd() % 3) | (rnd() % 3) << 2 | (rnd() % 3) << 4 | (rnd() % 3) << 6;
            d.alpha_hi = fix[j] = rnd() % 129;
            if (rnd() & 1) src[j] = (src[j] & 0xFFFFFF) | (rnd() % 129) << 24;
            at = rnd() & 7;
            if (at == 0) at = 1;
            d.test_lo |= 1 | at << 1 | (rnd() & 0xFF) << 4;
            cs = src[j];
            if (tex) {
                u32 tfx = rnd() & 3, tcc = rnd() & 1, k = rnd() & 63, l = rnd() & 63, ct;
                f32 sc = k / 64.0f + 0.25f / 64, tc = l / 64.0f + 0.25f / 64;
                d.prim |= 1 << 4 | 1 << 8;
                d.tex0_lo = 0x2000 | 1 << 14 | (tex == 2 ? 0x13 : 0) << 20 | 6u << 26 | 2u << 30;
                d.tex0_hi = 1 | tcc << 2 | tfx << 3;
                kh1_drawstate_of(&d, &s);
                quad(v, x, y, x + 32, y + 32, 0.6f, src[j], 0, 0);
                for (at = 0; at < 6; at++) v[at].s = sc, v[at].t = tc;
                ct = texels[l * 64 + k];
                if (tex == 2) ct = palette[ct];
                cs = kh1_texfunc(tfx, tcc, ct, src[j]);
                kh1_cmd_texture(&r, s.tex0_lo, s.tex0_hi, 3, 0, 0);
                if (tex == 2) kh1_cmd_clut(&r, d.tex0_lo, d.tex0_hi, 2, 0);
            } else {
                kh1_drawstate_of(&d, &s);
                quad(v, x, y, x + 32, y + 32, 0.6f, src[j], 0, 0);
            }
            as = cs >> 24;
            at = d.test_lo >> 1 & 7;
            {
                u32 ref = d.test_lo >> 4 & 255;
                ok = at == 1 || at == 2 && as < ref || at == 3 && as <= ref || at == 4 && as == ref || at == 5 && as >= ref ||
                     at == 6 && as > ref || at == 7 && as != ref;
            }
            kind[j] = s.blend.kind;
            fetched += kind[j] == KH1_BLEND_FETCH;
            want[j] = ok ? kh1_blend_gs(d.alpha_lo, d.alpha_hi, cs, psm ? dst[j] & 0xFFFFFF | 0x80000000 : dst[j], psm) : dst[j];
            if (s.n) kh1_cmd_prim(&r, &s, &p, v, 6, 2);
            else want[j] = dst[j];
            /* a source alpha over 0x80 in a fixed-function form is clamped (blend.h KH1_BLEND_LE80): not compared */
            if (kind[j] == KH1_BLEND_LE80 && as > 0x80) kind[j] = 99;
        }
        frame();
        if (!kh1_glr_read(KH1_RT_MAIN, shot, 1024 * 1024, &w, &h)) { printf("glr_test: no target\n"); fails++; return; }
        for (j = 0; j < 48; j++) {
            u32 e;
            if (kind[j] == 99) continue;
            e = diff(shot[(j / 8 * 32 + 9) * w + j % 8 * 32 + 20], want[j]);
            off += e > 0;
            big += e > 2;
            if (e > worst) worst = e;
            if (e > 2 && big < 6)
                printf("  frame %u tile %u psm %u kind %u fix %u: dst %08x src %08x: got %08x, want %08x\n", i, j, psm, kind[j], fix[j],
                       dst[j], src[j], shot[(j / 8 * 32 + 9) * w + j % 8 * 32 + 20], want[j]);
        }
    }
    (void)mats;
    printf("glr_test: blend%s: 768 tiles (%u read the target): %u not equal to the GS, the most %u, %u over 2; %u draws skipped %s\n",
           tex == 2 ? " + P8 texture" : tex ? " + RGBA texture" : "", fetched, off, worst, big, kh1_glr_skipped, kh1_glr_why);
    fails += big != 0 || kh1_glr_skipped != 0;
}

/* orientation, scissor, depth and upload: a target uploaded from GS memory, a near and a far quad */
static void geometry(void) {
    KH1DrawRegs d;
    KH1DrawState s;
    KH1RenderPass p;
    KH1GpuVert v[6];
    u32 w, h, x, y, bad = 0;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) kh1_gsmem_write_pixel(KH1_PSMCT32, 0xD0 * 32, 8, x + 64, y + 32, x | y << 8 | 0x40800000);
    regs0(&d, 0);
    d.test_lo = 1 << 16 | 2 << 17; /* GEQUAL */
    pass_of(&d, &p);
    kh1_drawstate_of(&d, &s);
    regs0(&d, 0);
    { KH1DrawState c; kh1_drawstate_of(&d, &c); quad(v, 0, 0, 512, 384, 0.0f, 0x80000000, 0, 0); kh1_cmd_prim(&r, &c, &p, v, 6, 1); }
    quad(v, 100, 50, 140, 70, 0.75f, 0x800000FF, 0, 0);
    kh1_cmd_prim(&r, &s, &p, v, 6, 1);
    quad(v, 120, 50, 160, 90, 0.25f, 0x8000FF00, 0, 0);
    kh1_cmd_prim(&r, &s, &p, v, 6, 1);
    frame();
    kh1_cmd_upload(&r, 0, 0, 0xD0 * 32 | 8 << 16, 0, 64 | 32 << 16, 64, 64);
    regs0(&d, 0);
    kh1_drawstate_of(&d, &s);
    quad(v, 0, 300, 8, 308, 0.1f, 0x80FFFFFF, 0, 0);
    kh1_cmd_prim(&r, &s, &p, v, 6, 1);
    frame();
    kh1_glr_read(KH1_RT_MAIN, shot, 1024 * 1024, &w, &h);
#define AT(x, y) (shot[(y) * w + (x)] & 0xFFFFFF)
#define IS(x, y, c) do { if (AT(x, y) != (c)) { bad++; printf("  (%d, %d): %06x, not %06x\n", x, y, AT(x, y), c); } } while (0)
    IS(130, 60, 0x0000FF); /* the nearer stays */
    IS(150, 60, 0x00FF00);
    IS(130, 80, 0x00FF00 * 0 + (130 - 64 < 64 && 80 - 32 < 64 ? 0 : 0x00FF00));
    IS(99, 60, 99 - 64 | (60 - 32) << 8 | 0x800000); /* uploaded over */
    IS(64, 32, 0x800000);
    IS(4, 304, 0xFFFFFF);
    IS(300, 200, 0);
    printf("glr_test: geometry: %u wrong\n", bad);
    fails += bad != 0;
}

#ifdef KH1_WASM /* (tests/pc/glr_wasm.py) */
#define main __attribute__((export_name("kh1_main"))) kh1_main
#endif
int main(int argc, char **argv) {
    int es = argc > 1 && !strcmp(argv[1], "es");
    static u8 vm[KH1_RING_FRAMES * 4 << 20], um[KH1_RING_FRAMES * 2 << 20];
#ifdef KH1_WASM
    argv++, argc--; /* --base= */
    es = argc > 1 && !strcmp(argv[1], "es");
    if (!kh1_host_window(640, 448, 0, 0, 1, &es) || kh1_glr_init(0, es)) return 1;
#else
    SDL_Window *win;
    setvbuf(stdout, 0, _IOLBF, 0);
    if (SDL_Init(SDL_INIT_VIDEO)) return printf("glr_test: %s\n", SDL_GetError()), 2;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 3);
    win = SDL_CreateWindow("glr_test", 0, 0, 640, 448, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!win || !SDL_GL_CreateContext(win)) return printf("glr_test: %s\n", SDL_GetError()), 2;
    if (kh1_glr_init(SDL_GL_GetProcAddress, es)) return 1;
#endif
    kh1_gsmem_reset();
    kh1_cmd_init(&r, vm, 4 << 20, um, 2 << 20);
    { /* the parts apart, so that run.sh has them side by side */
        int part = argc > 2 ? atoi(argv[2]) : -1, q;
        for (q = 0; q < 5; q++)
            if (part < 0 || part == q) {
                seed = 12345 + q;
                if (q == 0) links();
                else if (q == 4) geometry();
                else blends(q - 1, 0);
            }
    }
    printf("glr_test: %s\n", fails ? "FAIL" : "ok");
    fflush(stdout);
    return fails != 0;
}
