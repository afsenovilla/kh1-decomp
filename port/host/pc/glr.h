#ifndef KH1_PC_GLR_H
#define KH1_PC_GLR_H
#include "common.h"
#include "platform/cmdbuf.h"
/* the GL renderer (glr.c).  getproc: SDL_GL_GetProcAddress with a current context; es: it is GLES 3.  0 on success */
int kh1_glr_init(void *(*getproc)(const char *name), int es);
/* a frame of the recorder's commands (pipes.c kh1_pipes_frame_hook) */
void kh1_glr_frame(const KH1CmdRec *r);
/* the display target is a whole picture: what kh1_glr_present shows from here on */
void kh1_glr_latch(void);
/* the display target over a win_w x win_h window at aspect `aspect` (w / h) with black bars; 0 when there is none yet */
int kh1_glr_present(int win_w, int win_h, f32 aspect);
/* a movie's picture (RGBA8, w x h; fresh: new since the last call) the same way; par: its pixel's width / height */
void kh1_glr_picture(const u32 *px, int w, int h, f32 par, int fresh, int win_w, int win_h);
/* a target's pixels (RGBA8, GS row order) read back: its size, 0 when it is not there.  rt: target.h's KH1_RT_* */
int kh1_glr_read(u32 rt, u32 *out, u32 cap, u32 *w, u32 *h);
/* the window's pixels before the swap, bottom row first */
void kh1_glr_window(int w, int h, u8 *rgba);
/* GS local-to-host store from target ti (main.c) */
int kh1_glr_store(u32 ti, u32 psm, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst);
extern u32 kh1_glr_frames, kh1_glr_draws, kh1_glr_skipped, kh1_glr_programs;
extern char kh1_glr_why[256]; /* the last skip's reason */
void kh1_pc_log(const char *fmt, ...);
#endif
