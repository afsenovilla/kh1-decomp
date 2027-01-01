/* The PC and Android runner (docs/pc-port.md): a window, the player's disc image, the game's own main.
 *
 * The game's code runs on this thread; host/null/threads.c runs its two other threads as coroutines and calls
 * kh1_host_vblank when the main one waits for its frame.  There the frame's GS draws (host/null/pipes.c's recorder)
 * go to the GL renderer (glr.c), the picture is shown, and the PS2's 59.94 Hz is kept.  host/vita/main.c is the Vita's
 * form of the same.  The program holds no byte of a disc: everything is read from the image at run time.
 *
 *     kh1 [options] [DISC.iso]        options are the config file's keys: --scale=2 --fullscreen=1
 *
 * For tests: --frames=N stops after N frames, --shot=FILE.ppm writes the last picture, --state=2 answers the title
 * with a new game, --hidden=1 opens no visible window, --fast=1 does not wait for the clock.
 * Not part of the PS2 build. */
#define _FILE_OFFSET_BITS 64
#ifndef __ANDROID__
#define SDL_MAIN_HANDLED
#endif
#include <SDL.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#endif
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
#include "pc.h"
#include "platform/ovl.h"
#include "platform/thread.h"
#include "platform/cmdbuf.h"
#include "platform/target.h"
#include "platform/natdraw.h"
#include "gsmem.h"
#include "gsqueue.h"
#include "gsregs.h"
#include "dmawalk.h"
#include "present.h"
#include "glr.h"

/* ---- what host/null and host/port expect of a runner ---- */
int kh1_host_stop_at_cdread = 0;
int kh1_host_trace = 1;
unsigned int kh1_host_cd_reads, kh1_host_cd_sectors;
static unsigned long frames;
unsigned long kh1_host_frame(void) { return frames; }

void func_00100558(int argc, char **argv);
int func_00109558(int state);
int kh1_cd_image_open(const char *path);
int kh1_mc_prepare(const char *dir);
void kh1_view_init(f32 aspect);
void kh1_null_hud_wide(int side16);
void kh1_null_iop_frame(void);
void kh1_null_threads_run(int sema);
void kh1_counts_sample(void);
void kh1_pipes_start(void);
void kh1_pipes_frame(void);
const KH1CmdRec *kh1_pipes_recorder(void);
void kh1_pipes_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state);
void kh1_pipes_strip(u32 prim, const u32 *d, u32 n, u32 nq);
extern s32 kh1_view_side16;
extern void *kh1_vsync_cb;
extern const char *kh1_mc_root[2];
extern int kh1_disc_refused, kh1_disc_any;
extern char kh1_disc_why[160];
extern u32 kh1_texcache_budget, kh1_pipes_frame_arg, kh1_pipes_job_arg;
extern void (*kh1_pipes_frame_hook)(const KH1CmdRec *r);
extern int kh1_pipes_gxm_count, kh1_sampler_tile, kh1_sampler_remap, kh1_dma_native, kh1_dma_vu1, kh1_dma_quiet;
extern int kh1_cmd_natjc, kh1_cmd_shatlas;
extern void (*kh1_gs_store_hook)(u32, u32, u32, u32, u32, u32, u32, void *);
extern f32 kh1_render_scale;
extern volatile u32 kh1_scene_vblanks, kh1_scene_lost;
extern int kh1_skip_scenes;
extern unsigned char D_002A6890[]; /* brightfade.c's frame copy: the display buffer is a whole picture */
extern s32 D_00495258, D_00495260; /* thread.c: the worker thread's semaphore and its frame one */

KH1PcConfig kh1_pc = { "", 0, 1280, 720, 2.0f, 1, 1, 100, 0, 1, 0, 0, 1, 1, 1, 1, 45 };
#ifndef KH1_WASM
static SDL_Window *win;
static SDL_GLContext gl;
#endif
static char base[1024]; /* the folder of the config, the log and the saves */
static char mc_dir[1100];
static FILE *logfile;
static unsigned long max_frames;
static const char *shot;
static int title_state = -1, hidden, fast;

void kh1_pc_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (logfile) {
        va_list b;
        va_copy(b, ap);
        vfprintf(logfile, fmt, b);
        fflush(logfile);
        va_end(b);
    }
#ifdef KH1_WASM
    {
        static char line[2048];
        vsnprintf(line, sizeof line, fmt, ap);
        kh1_host_log(line);
    }
#else
    vfprintf(stderr, fmt, ap);
#endif
    va_end(ap);
}

static void quit(int code) {
    kh1_pc_audio_quit();
#ifndef KH1_WASM
    if (gl) SDL_GL_DeleteContext(gl);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
#endif
    if (logfile) fclose(logfile);
    exit(code);
}
static void stop(const char *title, const char *text) {
    kh1_pc_log("%s: %s\n", title, text);
#ifdef KH1_WASM
    if (!hidden) kh1_host_message(title, text);
#else
    if (!hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, win);
#endif
    quit(1);
}

/* ---- the options ---- */
static int option(const char *k, const char *v) {
    static const struct { const char *name; int *at; } ints[] = {
        { "fullscreen", &kh1_pc.fullscreen }, { "width", &kh1_pc.width }, { "height", &kh1_pc.height },
        { "wide", &kh1_pc.wide }, { "vsync", &kh1_pc.vsync }, { "volume", &kh1_pc.volume }, { "swapox", &kh1_pc.swapox },
        { "rcam", &kh1_pc.rcam }, { "rcaminvx", &kh1_pc.rcam_invx }, { "rcaminvy", &kh1_pc.rcam_invy },
        { "rumble", &kh1_pc.rumble }, { "skipscenes", &kh1_pc.skipscenes }, { "movies", &kh1_pc.movies },
        { "sound", &kh1_pc.sound }, { "audioms", &kh1_pc.audio_ms }, { "discany", &kh1_disc_any },
        { "state", &title_state }, { "hidden", &hidden }, { "fast", &fast },
    };
    u32 i;
    for (i = 0; i < sizeof ints / sizeof *ints; i++)
        if (!strcmp(k, ints[i].name)) {
            *ints[i].at = atoi(v);
            return 1;
        }
    if (!strcmp(k, "scale")) kh1_pc.scale = (f32)atof(v);
    else if (!strcmp(k, "iso")) snprintf(kh1_pc.iso, sizeof kh1_pc.iso, "%s", v);
    else if (!strcmp(k, "frames")) max_frames = strtoul(v, 0, 0);
    else if (!strcmp(k, "shot")) shot = strdup(v);
    else return 0;
    return 1;
}

static const char first_cfg[] =
    "# Kingdom Hearts Final Mix, PC port: one key=value a line\n"
    "# iso=C:/Games/kh1fm.iso\n"
    "fullscreen=0\nwidth=1280\nheight=720\n"
    "# the picture's detail, times the PS2's (1 to 6)\nscale=2\n"
    "# 1: 16:9 with a wider view; 0: 4:3\nwide=1\n"
    "vsync=1\nvolume=100\n"
    "# 1: cross (A) confirms, as on western consoles; 0: circle (B), as on the Japanese disc\nswapox=0\n"
    "# 1: the right stick turns the camera; 0: it moves the command menu, as on the PS2\nrcam=1\nrcaminvx=0\nrcaminvy=0\n"
    "rumble=1\n"
    "# 1: START skips scenes\nskipscenes=1\n";

static void config_load(void) {
    char p[1100], line[1200];
    FILE *f;
    snprintf(p, sizeof p, "%skh1.cfg", base);
    if (!(f = fopen(p, "r"))) {
        if ((f = fopen(p, "w"))) {
            fputs(first_cfg, f);
            fclose(f);
        }
        return;
    }
    while (fgets(line, sizeof line, f)) {
        char *k = line, *v, *e;
        while (*k == ' ' || *k == '\t') k++;
        if (*k == '#' || !(v = strchr(k, '='))) continue;
        for (e = v; e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) ;
        *e = 0;
        v++;
        while (*v == ' ' || *v == '\t') v++;
        for (e = v + strlen(v); e > v && strchr(" \t\r\n", e[-1]); e--) ;
        *e = 0;
        if (!option(k, v)) kh1_pc_log("kh1.cfg: no option named %s\n", k);
    }
    fclose(f);
}

/* ---- the disc image ---- */
static int ends(const char *s, const char *e) {
    size_t n = strlen(s), m = strlen(e);
    return n > m && !SDL_strcasecmp(s + n - m, e);
}
static int disc_beside(void) {
    DIR *d = opendir(*base ? base : ".");
    struct dirent *e;
    int ok = 0;
    if (!d) return 0;
    while (!ok && (e = readdir(d)))
        if (ends(e->d_name, ".iso") || ends(e->d_name, ".bin") || ends(e->d_name, ".img")) {
            snprintf(kh1_pc.iso, sizeof kh1_pc.iso, "%s%s", base, e->d_name);
            ok = kh1_cd_image_open(kh1_pc.iso);
        }
    closedir(d);
    return ok;
}
#ifdef _WIN32
static int disc_ask(void) {
    OPENFILENAMEA o;
    char file[1024] = "", p[1100];
    FILE *f;
    memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o;
    o.lpstrFilter = "Disc image (*.iso;*.bin)\0*.iso;*.bin;*.img\0All files\0*.*\0";
    o.lpstrFile = file;
    o.nMaxFile = sizeof file;
    o.lpstrTitle = "Kingdom Hearts Final Mix: choose your disc image";
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameA(&o)) quit(0);
    snprintf(kh1_pc.iso, sizeof kh1_pc.iso, "%s", file);
    if (!kh1_cd_image_open(file)) return 0;
    if (kh1_disc_refused) return 1;
    snprintf(p, sizeof p, "%skh1.cfg", base); /* kept for the next time */
    if ((f = fopen(p, "a"))) {
        fprintf(f, "iso=%s\n", file);
        fclose(f);
    }
    return 1;
}
#else
static int disc_ask(void) { return 0; }
#endif
static void disc_open(void) {
    char t[1600];
    int ok = *kh1_pc.iso ? kh1_cd_image_open(kh1_pc.iso) : disc_beside();
    if (!ok && !hidden) ok = disc_ask();
    if (!ok) {
        snprintf(t, sizeof t, "No disc image%s%s.\n\nPut the .iso of your own Kingdom Hearts Final Mix (Japan, PS2) disc in\n%s\n"
                 "or name it in kh1.cfg: iso=...", *kh1_pc.iso ? ": " : "", kh1_pc.iso, *base ? base : "this folder");
        stop("Kingdom Hearts Final Mix", t);
    }
    if (kh1_disc_refused) {
        snprintf(t, sizeof t, "This disc image is not one the port knows:\n%s\n\n%s\n\nIt needs Kingdom Hearts Final Mix (SLPS-25198), "
                 "as sold or with a supported translation.", kh1_pc.iso, kh1_disc_why);
        stop("Kingdom Hearts Final Mix", t);
    }
    kh1_pc_log("disc: %s\n", kh1_pc.iso);
}

/* ---- the window ---- */
static int lost_focus;
#ifdef KH1_WASM
static void window_open(void) {
    int es = 0;
    if (!kh1_host_window(kh1_pc.width, kh1_pc.height, kh1_pc.fullscreen, kh1_pc.vsync && !hidden && !fast, hidden, &es) ||
        kh1_glr_init(0, es))
        stop("Kingdom Hearts Final Mix", "The graphics hardware has no OpenGL 3.3 or OpenGL ES 3.0.");
}
void kh1_pc_poll(void) {
    int e;
    while ((e = kh1_host_poll())) {
        if (e == KH1_EV_QUIT) {
            kh1_pc_log("closed at frame %lu\n", frames);
            quit(0);
        }
        if (e == KH1_EV_FULLSCREEN) kh1_host_fullscreen(kh1_pc.fullscreen = !kh1_pc.fullscreen);
        if (e == KH1_EV_HIDE) lost_focus = 1;
        if (e == KH1_EV_SHOW) lost_focus = 0;
    }
}
#define window_size(w, h) kh1_host_size(w, h)
#define window_swap() kh1_host_swap()
#else
#define window_size(w, h) SDL_GL_GetDrawableSize(win, w, h)
#define window_swap() SDL_GL_SwapWindow(win)
static void window_open(void) {
    u32 fl = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    int es = 0;
    if (hidden) fl |= SDL_WINDOW_HIDDEN;
    else if (kh1_pc.fullscreen) fl |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#ifdef KH1_GLES
    es = 1;
#endif
    for (;; es = 1) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 3);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
        win = SDL_CreateWindow("Kingdom Hearts Final Mix", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kh1_pc.width,
                               kh1_pc.height, fl);
        if (win && (gl = SDL_GL_CreateContext(win)) && kh1_glr_init(SDL_GL_GetProcAddress, es) == 0) break;
        kh1_pc_log("video: no OpenGL%s 3 (%s; %s)\n", es ? " ES" : "", SDL_GetError(), kh1_glr_why);
        if (gl) SDL_GL_DeleteContext(gl);
        if (win) SDL_DestroyWindow(win);
        gl = 0;
        win = 0;
        if (es) stop("Kingdom Hearts Final Mix", "The graphics card has no OpenGL 3.3 or OpenGL ES 3.0.");
    }
    SDL_GL_SetSwapInterval(kh1_pc.vsync && !hidden && !fast);
    SDL_ShowCursor(kh1_pc.fullscreen ? SDL_DISABLE : SDL_ENABLE);
}

void kh1_pc_poll(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) {
            kh1_pc_log("closed at frame %lu\n", frames);
            quit(0);
        }
        if (e.type == SDL_KEYDOWN && !e.key.repeat &&
            (e.key.keysym.sym == SDLK_F11 || (e.key.keysym.sym == SDLK_RETURN && e.key.keysym.mod & KMOD_ALT))) {
            kh1_pc.fullscreen = !kh1_pc.fullscreen;
            SDL_SetWindowFullscreen(win, kh1_pc.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            SDL_ShowCursor(kh1_pc.fullscreen ? SDL_DISABLE : SDL_ENABLE);
        }
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_MINIMIZED) lost_focus = 1;
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_RESTORED || e.window.event == SDL_WINDOWEVENT_SHOWN))
            lost_focus = 0;
        kh1_pc_pad_event(&e);
    }
}
#endif

/* ---- the frame ---- */
static int copied; /* the frame copy was sent: the display target is a whole picture (host/vita/display.c) */
static void sent(u32 tadr) { if (tadr == (u32)(unsigned long)D_002A6890) copied = 1; }
static u32 pictures;

static void frame_hook(const KH1CmdRec *r) {
    kh1_glr_frame(r);
    if (kh1_pipes_job_arg) {
        kh1_glr_latch();
        pictures++;
    }
}
static void gpu_frame(int whole) {
    kh1_pipes_frame_arg = (u32)whole;
    kh1_pipes_frame();
}

/* a GS store from a GPU target's pages (host/vita/main.c gs_store: the field menu's background, the fade's frame): the
 * frame so far drawn, then the target's pixels read back */
static void gs_store(u32 psm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 w, u32 h, void *dst) {
    const KH1CmdRec *r;
    u32 i, page = sbp >> 5;
    if ((psm != KH1_PSMCT32 && psm != KH1_PSMCT24) || (sbp & 31) || !sbw ||
        kh1_target_id(page, sbw, KH1_PSMCT24) == KH1_RT_OTHER)
        return;
    gpu_frame(0);
    r = kh1_pipes_recorder();
    for (i = 0; i < r->ntgt; i++)
        if ((r->tgt[i] >> 8 & 0xFFF) == page && (r->tgt[i] >> 20 & 63) == sbw) break;
    if (i < r->ntgt) kh1_glr_store(i, psm, sx, sy, w, h, r->tsw[i], sbw * 64, dst);
}

static void write_shot(void) {
    int w, h, x, y;
    u8 *p;
    FILE *f;
    window_size(&w, &h);
    if (!(p = malloc((size_t)w * h * 4)) || !(f = fopen(shot, "wb"))) return;
    kh1_glr_window(w, h, p);
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (y = h - 1; y >= 0; y--)
        for (x = 0; x < w; x++) fwrite(p + ((size_t)y * w + x) * 4, 1, 3, f);
    fclose(f);
    free(p);
}

static void show(void) {
    int w, h, mw, mh, fresh;
    const u32 *m = kh1_pc_movie_picture(&mw, &mh, &fresh);
    window_size(&w, &h);
    if (m) kh1_glr_picture(m, mw, mh, 448.0f / 480.0f, fresh, w, h);
    else kh1_glr_present(w, h, kh1_pc.wide ? 16.0f / 9.0f : 4.0f / 3.0f);
    if (shot && max_frames && frames >= max_frames) write_shot();
    window_swap();
}

static void vblank_tick(void) {
    frames++;
    kh1_scene_vblanks++;
    kh1_counts_sample();
    kh1_null_iop_frame();
    if (kh1_vsync_cb) ((int (*)(int))kh1_vsync_cb)(2);
}

/* host/null/threads.c, when the game's main thread waits for its frame: one vblank, and one more for each the last
 * step was late (the game scales its next step by them, so its speed holds; a load's long stall is dropped) */
#define LATE_MAX 4
void kh1_host_vblank(void) {
    static int in;
    static u64 next, period, freq;
    u64 now;
    int n = 1, i;
    if (in) return;
    in = 1;
    if (!freq) {
        freq = SDL_GetPerformanceFrequency();
        period = freq * 1001 / 60000;
        next = SDL_GetPerformanceCounter();
    }
    now = SDL_GetPerformanceCounter();
    if (!fast && now > next + period) {
        int late = (int)((now - next) / period);
        n = late + 1 > LATE_MAX ? LATE_MAX : late + 1;
        kh1_scene_lost += (u32)(late + 1 - n);
        next += (u64)late * period;
    }
    vblank_tick();
    for (i = 1; i < n; i++) {
        PlatSignalSema(D_00495260);
        kh1_null_threads_run(D_00495258);
        vblank_tick();
    }
    i = copied;
    copied = 0;
    gpu_frame(i);
    show();
    kh1_pc_poll();
#ifdef KH1_WASM
    kh1_pc_audio_step();
#endif
    while (lost_focus) { /* minimised: the game waits */
        SDL_Delay(50);
        kh1_pc_poll();
        next = SDL_GetPerformanceCounter();
    }
    if (!fast) {
        next += period;
        for (;;) {
            now = SDL_GetPerformanceCounter();
            if (now >= next) break;
            if (next - now > freq / 500) SDL_Delay(1);
            else SDL_Delay(0);
        }
    }
    in = 0;
    if (frames % 3600 < (unsigned long)n)
        kh1_pc_log("frame %lu: %u pictures, %u disc reads, %u programs, %u draws left out%s%s\n", frames, pictures,
                   kh1_host_cd_reads, kh1_glr_programs, kh1_glr_skipped, kh1_glr_skipped ? ": " : "",
                   kh1_glr_skipped ? kh1_glr_why : "");
    if (max_frames && frames >= max_frames) {
        kh1_pc_log("%lu frames, %u pictures, %u disc reads, %u draws (%u left out), %u programs: stop\n", frames, pictures,
                   kh1_host_cd_reads, kh1_glr_draws, kh1_glr_skipped, kh1_glr_programs);
        quit(0);
    }
}

/* the overlays' entry (host/vita/main.c): a native one, else answered 0 */
int kh1_ovl_entry(int cmd, int arg) {
    int ret;
    if (PlatOvlCall(cmd, arg, &ret)) return ret;
    kh1_pc_log("frame %lu: overlay entry (%d, %d) has no native code: answered 0\n", frames, cmd, arg);
    if (title_state >= 0 && cmd == 0) {
        func_00109558(title_state);
        title_state = -1;
    }
    return 0;
}

#ifdef KH1_WASM
/* host.c calls it with the options and, before them, --base=DIR/ */
__attribute__((export_name("kh1_main"))) int kh1_main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
    int i;
    char p[1100], *b;
#ifdef KH1_WASM
    if (argc > 1 && !strncmp(argv[1], "--base=", 7)) {
        snprintf(base, sizeof base, "%s", argv[1] + 7);
        argv++, argc--;
    }
#else
#if defined(__SSE__)
    _mm_setcsr(_mm_getcsr() | 0x8040); /* denormals to zero, as the EE (before the coroutines copy it) */
#endif
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    if ((b = SDL_GetBasePath())) {
        snprintf(base, sizeof base, "%s", b);
        SDL_free(b);
    }
#endif
    for (b = base; *b; b++)
        if (*b == '\\') *b = '/';
    snprintf(p, sizeof p, "%skh1.log", base);
    logfile = fopen(p, "w");
    config_load();
    for (i = 1; i < argc; i++) {
        char *v;
        if (!strncmp(argv[i], "--", 2) && (v = strchr(argv[i], '='))) {
            *v = 0;
            if (!option(argv[i] + 2, v + 1)) kh1_pc_log("no option named %s\n", argv[i]);
            *v = '=';
        } else if (argv[i][0] != '-') snprintf(kh1_pc.iso, sizeof kh1_pc.iso, "%s", argv[i]);
    }
    if (kh1_pc.scale < 1.0f) kh1_pc.scale = 1.0f;
    if (kh1_pc.scale > 6.0f) kh1_pc.scale = 6.0f;
    snprintf(mc_dir, sizeof mc_dir, "%ssave", base);
    if (!kh1_mc_prepare(mc_dir)) kh1_pc_log("saves: %s cannot be made: no memory card\n", mc_dir);
    kh1_mc_root[0] = mc_dir;
    disc_open();
    window_open();

    kh1_host_trace = 2; /* the chain walk feeds the GS memory model */
    kh1_dma_quiet = 1;
    kh1_dma_vu1 = 1;
    KH1_DMA_GRID_CHAINS();
    kh1_cmd_rbjoin = 1;
    kh1_texcache_budget = 64u << 20;
    kh1_sampler_tile = kh1_sampler_remap = 1;
    kh1_natvb = kh1_cmd_natjc = kh1_cmd_shatlas = 0; /* (the Vita's caches of GPU memory) */
    kh1_render_scale = kh1_pc.scale;
    kh1_skip_scenes = kh1_pc.skipscenes;
    if (kh1_pc.wide) {
        kh1_view_init(16.0f / 9.0f);
        kh1_null_hud_wide(kh1_view_side16);
    }
    kh1_pipes_start();
    kh1_gs_prim_hook = kh1_pipes_prim;
    kh1_gs_strip_hook = kh1_pipes_strip;
    kh1_pipes_frame_hook = frame_hook;
    kh1_pipes_gxm_count = 0;
    kh1_gs_store_hook = gs_store;
    kh1_dma_after_send = sent;
    kh1_dma_after_send_reads = 0;
    kh1_dma_native = 1;
    kh1_pc_pad_init();
    kh1_pc_audio_init();
    kh1_pc_movie_init();
    func_00100558(argc, argv);
    quit(0);
    return 0;
}
