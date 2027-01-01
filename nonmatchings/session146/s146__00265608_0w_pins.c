/* sceGsDefDispEnv 0x265608, sdk/gcc991111, right size 884, session 146: 0 words off against shift/unmatched/func_00265608.s
   (tools/matching/noelf_check.py), not yet confirmed by make with the ELF. s21m1's 4w pins draft with the division written
   again in M and dw, as the SDK's display macro would expand: that puts the two off[] loads one cycle later in sched2, after
   `addiu a3,s2,-1`. FLAGGED: HH and X stay pinned (a3, a1) in both h0 != 1 blocks; the pin on M is no longer needed. */
#include "common.h"
typedef struct { s16 h0, h2, h4, h6; s32 x8; } GsState;
typedef struct { u64 pmode, smode2, dispfb, display, bgcolor; } DispEnv;
void *func_002654e0(void);
s32 func_00265558(void);
void func_002655f8(s32, s32 *, s32 *, s32 *, s32 *);
s32 scePrintf(const char *, ...);
extern char D_00492930[];

#define EXPR1(K) (((((u64)(magh - 1) << 23) | (((u64)((ox + dx * magh) & 0xfff)) | ((u64)(g->h4 ? h * 2 - 1 : h - 1) << 44))) | ((u64)((dy + off[1] + K) & 0xfff) << 12)) | ((u64)(dw) << 32))
void sceGsDefDispEnv(DispEnv *disp, s16 psm, s16 w, s16 h, s16 dx, s16 dy) {
    GsState *g = func_002654e0();
    s32 off[4];
    if (!(g->h2 == 2 || g->h2 == 3) && func_00265558()) {
        func_002655f8(g->h2, &off[0], &off[1], &off[2], &off[3]);
    } else {
        off[3] = 0;
        off[2] = 0;
        off[1] = 0;
        off[0] = 0;
    }
    disp->pmode = 0x66;
    if (g->h0) { if (g->h4) disp->smode2 = 3; else disp->smode2 = 1; } else disp->smode2 = 2;
    disp->dispfb = ((u64)(psm & 0xf) << 15) | ((u64)(((w + 63) >> 6) & 0x3f) << 9);
    if (g->h2 == 2) {
        if (g->h0 == 1) {
            s32 magh = (w + 2559) / w;
            s64 ox = off[0] + 636L;
            s32 dw = magh * w - 1;
            disp->display = EXPR1(50);
        } else {
            register u64 HH asm("$7");
            u64 M;
            register u64 X asm("$5");
            s32 magh;
            s64 ox;
            s32 dw;
            u64 W, Y, XH, MW;
            HH = (u64)(h - 1) << 44;
            magh = (w + 2559) / w;
            ox = off[0] + 636L;
            dw = (w + 2559) / w * w - 1;
            M = (u64)((w + 2559) / w - 1) << 23;
            X = (u64)((ox + dx * magh) & 0xfff);
            W = (u64)dw << 32;
            Y = (u64)((dy + off[1] + 25) & 0xfff) << 12;
            XH = X | HH;
            MW = M | W;
            disp->display = (MW | XH) | Y;
        }
    } else if (g->h2 == 3) {
        if (g->h0 == 1) {
            s32 magh = (w + 2559) / w;
            s64 ox = off[0] + 656L;
            s32 dw = magh * w - 1;
            disp->display = EXPR1(72);
        } else {
            register u64 HH asm("$7");
            u64 M;
            register u64 X asm("$5");
            s32 magh;
            s64 ox;
            s32 dw;
            u64 W, Y, XH, MW;
            HH = (u64)(h - 1) << 44;
            magh = (w + 2559) / w;
            ox = off[0] + 656L;
            dw = (w + 2559) / w * w - 1;
            M = (u64)((w + 2559) / w - 1) << 23;
            X = (u64)((ox + dx * magh) & 0xfff);
            W = (u64)dw << 32;
            Y = (u64)((dy + off[1] + 36) & 0xfff) << 12;
            XH = X | HH;
            MW = M | W;
            disp->display = (MW | XH) | Y;
        }
    } else if (g->h2 == 0x50) {
        s64 ox = (720 - w) / 2 * 2 + (s64)off[0]; s64 dd = dx * 2 + 232L;
        disp->display = ((((((u64)(h - 1) << 44) | ((u64)1 << 23)) | ((u64)((ox + dd) & 0xfff))) | ((u64)((dy + off[1] + 35) & 0xfff) << 12)) | ((u64)(w * 2 - 1) << 32));
    } else {
        scePrintf(D_00492930, g->h2);
    }
    disp->bgcolor = 0;
}
