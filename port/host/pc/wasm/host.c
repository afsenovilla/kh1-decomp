/* The system under the wasm32 build (docs/port.md "64 bits"): the translated module's memory is a window of 4 GB + 4 GB in
 * which the game's 32-bit addresses are offsets; here are its coroutines, its GL calls, its window, pad and sound (the
 * real SDL) and the WASI calls its C library makes.  x86-64 Linux (to test it) and arm64 / 32-bit ARM Android.
 * The coroutine switch is from 2Tombi2Decomp's port/wasm/host.c (MIT, same author). */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <SDL.h>
#ifdef __ANDROID__
#include <GLES3/gl3.h>
#include <android/log.h>
#else
#define GL_GLEXT_PROTOTYPES 1
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>
#endif
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
#include "kh1.h"
#include "host.h"

static w2c_kh1 inst;
#define MEM (inst.w2c_memory.data)
#define P(a) ((void *)(MEM + (u32)(a)))
#define PN(a) ((a) ? P(a) : NULL)
#if UINTPTR_MAX == 0xffffffffu
#define WINDOW inst_bytes               /* a 32-bit host: the module's memory and no more */
static size_t inst_bytes;
#else
#define WINDOW ((size_t)0x200000000)    /* a 32-bit address + a 32-bit offset */
#endif

static void say(const char *s) {
#ifdef __ANDROID__
    __android_log_write(ANDROID_LOG_INFO, "kh1", s); /* (not SDL_Log: it asks Java, and this runs on any stack) */
#endif
    fputs(s, stdout);
    fflush(stdout);
}
static void leave(int code) {
#ifdef __ANDROID__
    kh1_app_exit(code); /* back to the launcher */
#endif
    exit(code);
}
static void die(const char *what) {
    char b[300];
    snprintf(b, sizeof b, "host: %s: %s\n", what, strerror(errno));
    say(b);
    leave(3);
}
void kh1_w2c_trap(wasm_rt_trap_t t) {
    char b[200];
    snprintf(b, sizeof b, "host: trap: %s\n", wasm_rt_strerror(t));
    say(b);
    abort();
}
void *kh1_w2c_func(w2c_kh1 *instance, u32 x) {
    char b[200];
    (void)instance;
    snprintf(b, sizeof b, "host: a call to %08x, which is no function\n", x);
    say(b);
    abort();
}

/* ---- memory (instead of wabt's wasm-rt-mem-impl.c; the module's never grows) ---- */
void wasm_rt_allocate_memory(wasm_rt_memory_t *m, uint64_t pages, uint64_t max, bool is64) {
    uint8_t *p;
#if UINTPTR_MAX == 0xffffffffu
    inst_bytes = (size_t)pages * 65536;
#endif
    p = mmap(0, WINDOW, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED || mprotect(p, (size_t)pages * 65536, PROT_READ | PROT_WRITE)) die("no address space for the game");
    m->data = p;
    m->size = pages * 65536;
    m->pages = pages;
    m->max_pages = max;
    m->is64 = is64;
}
uint64_t wasm_rt_grow_memory(wasm_rt_memory_t *m, uint64_t pages) { return (uint64_t)-1; }
void wasm_rt_free_memory(wasm_rt_memory_t *m) { munmap(m->data, WINDOW); }

/* ---- coroutines ---- */
/* kh1_switch(save, to): the callee-saved registers on the old stack, *save = its sp, sp = to, restore, return */
void kh1_switch(void **save, void *to);
void kh1_call_on_stack(void (*fn)(void *), void *arg, void *sp);
#if defined(__x86_64__)
__asm__(".text\n.globl kh1_switch\n.type kh1_switch,@function\nkh1_switch:\n"
        "\tpushq %rbp\n\tpushq %rbx\n\tpushq %r12\n\tpushq %r13\n\tpushq %r14\n\tpushq %r15\n"
        "\tmovq %rsp, (%rdi)\n\tmovq %rsi, %rsp\n"
        "\tpopq %r15\n\tpopq %r14\n\tpopq %r13\n\tpopq %r12\n\tpopq %rbx\n\tpopq %rbp\n\tret\n"
        ".globl kh1_call_on_stack\n.type kh1_call_on_stack,@function\nkh1_call_on_stack:\n"
        "\tpushq %rbp\n\tmovq %rsp, %rbp\n\tmovq %rdx, %rsp\n\tmovq %rdi, %rax\n\tmovq %rsi, %rdi\n\tcall *%rax\n"
        "\tmovq %rbp, %rsp\n\tpopq %rbp\n\tret\n");
#define CTX_WORDS 8 /* 6 registers, the return address, a fake return address of the entry */
#define CTX_RET 6
#elif defined(__aarch64__)
/* AAPCS64: x19-x29, x30 (lr), d8-d15 are callee-saved: 176 bytes below the saved sp */
__asm__(".text\n.globl kh1_switch\n.type kh1_switch,%function\nkh1_switch:\n"
        "\tsub sp, sp, #176\n"
        "\tstp x19, x20, [sp, #0]\n\tstp x21, x22, [sp, #16]\n\tstp x23, x24, [sp, #32]\n\tstp x25, x26, [sp, #48]\n"
        "\tstp x27, x28, [sp, #64]\n\tstp x29, x30, [sp, #80]\n\tstp d8, d9, [sp, #96]\n\tstp d10, d11, [sp, #112]\n"
        "\tstp d12, d13, [sp, #128]\n\tstp d14, d15, [sp, #144]\n"
        "\tmov x2, sp\n\tstr x2, [x0]\n\tmov sp, x1\n"
        "\tldp x19, x20, [sp, #0]\n\tldp x21, x22, [sp, #16]\n\tldp x23, x24, [sp, #32]\n\tldp x25, x26, [sp, #48]\n"
        "\tldp x27, x28, [sp, #64]\n\tldp x29, x30, [sp, #80]\n\tldp d8, d9, [sp, #96]\n\tldp d10, d11, [sp, #112]\n"
        "\tldp d12, d13, [sp, #128]\n\tldp d14, d15, [sp, #144]\n"
        "\tadd sp, sp, #176\n\tret\n"
        ".globl kh1_call_on_stack\n.type kh1_call_on_stack,%function\nkh1_call_on_stack:\n"
        "\tstp x29, x30, [sp, #-16]!\n\tmov x29, sp\n\tmov sp, x2\n\tmov x3, x0\n\tmov x0, x1\n\tblr x3\n"
        "\tmov sp, x29\n\tldp x29, x30, [sp], #16\n\tret\n");
#define CTX_WORDS 22 /* 176 bytes */
#define CTX_RET 11   /* the x30 slot */
#elif defined(__arm__)
/* AAPCS32: r4-r11, lr, d8-d15 are callee-saved: 104 bytes (r3 fills up to 8-byte alignment) */
__asm__(".syntax unified\n.text\n.arm\n.balign 4\n.globl kh1_switch\n.type kh1_switch,%function\nkh1_switch:\n"
        "\tpush {r3-r11, lr}\n\tvpush {d8-d15}\n\tstr sp, [r0]\n\tmov sp, r1\n\tvpop {d8-d15}\n\tpop {r3-r11, lr}\n\tbx lr\n"
        ".globl kh1_call_on_stack\n.type kh1_call_on_stack,%function\nkh1_call_on_stack:\n"
        "\tpush {r4, lr}\n\tmov r4, sp\n\tmov sp, r2\n\tmov r3, r0\n\tmov r0, r1\n\tblx r3\n\tmov sp, r4\n\tpop {r4, lr}\n\tbx lr\n"
#ifdef __thumb__
        ".thumb\n"
#endif
);
#define CTX_WORDS 26
#define CTX_RET 25 /* the lr slot */
#else
#error "host/pc/wasm/host.c: no coroutine switch for this processor"
#endif

static void *pages(size_t size) {
    void *p = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) die("no memory for a stack");
    return p;
}
/* wasm/ucontext.h's ucontext_t */
typedef struct {
    u64 host_sp;
    u32 sp, fn, stack, stack_size, flags, link;
} Ctx;
#define NATIVE_STACK ((size_t)(sizeof(void *) == 8 ? 4 : 1) << 20)
static struct {
    u32 guest;
    void *native;
} stacks[64]; /* the native stack of each of the module's */
static Ctx *now; /* the one switched to */
static void co_entry(void) {
    Ctx *c = now;
    u32 link = c->link;
    void *none;
    ((void (*)(w2c_kh1 *))inst.w2c_T0.data[c->fn].func)(&inst);
    if (!link) leave(0);
    now = P(link);
    inst.w2c_0x5F_stack_pointer = now->sp;
    kh1_switch(&none, (void *)(uintptr_t)now->host_sp);
}
void w2c_env_kh1_ctx_make(struct w2c_env *e, u32 u) {
    Ctx *c = P(u);
    uintptr_t *s;
    int i;
    for (i = 0; i < 64 && stacks[i].guest && stacks[i].guest != c->stack; i++);
    if (i == 64) die("too many coroutines");
    if (!stacks[i].guest) {
        stacks[i].guest = c->stack;
        stacks[i].native = pages(NATIVE_STACK);
    }
    s = (uintptr_t *)((char *)stacks[i].native + NATIVE_STACK) - CTX_WORDS;
    memset(s, 0, CTX_WORDS * sizeof *s);
    s[CTX_RET] = (uintptr_t)co_entry;
    c->host_sp = (uintptr_t)s;
    c->sp = (c->stack + c->stack_size) & ~15u;
}
void w2c_env_kh1_ctx_switch(struct w2c_env *e, u32 save, u32 to) {
    void *sp, *dst;
    Ctx *c = P(to);
    now = c;
    dst = (void *)(uintptr_t)c->host_sp;
    if (save) {
        Ctx *old = P(save);
        old->sp = inst.w2c_0x5F_stack_pointer;
        inst.w2c_0x5F_stack_pointer = c->sp;
#if UINTPTR_MAX == 0xffffffffu
        old->host_sp = 0;
#endif
        kh1_switch((void **)&old->host_sp, dst);
        return;
    }
    inst.w2c_0x5F_stack_pointer = c->sp;
    kh1_switch(&sp, dst);
}

/* ---- OpenGL ---- */
#define GLFN(n) h##n
#define KH1_GL_LIST(X)                                                                                              \
    X(GetString) X(GetError) X(GetIntegerv) X(Enable) X(Disable) X(Viewport) X(Scissor) X(ClearColor) X(Clear)      \
    X(ClearStencil) X(ColorMask) X(DepthMask) X(DepthFunc) X(StencilFunc) X(StencilOp) X(StencilMask) X(CullFace)   \
    X(FrontFace) X(BlendFuncSeparate) X(BlendEquationSeparate) X(GenTextures) X(DeleteTextures) X(BindTexture)      \
    X(ActiveTexture) X(TexImage2D) X(TexSubImage2D) X(CopyTexSubImage2D) X(TexParameteri) X(PixelStorei)            \
    X(GenSamplers) X(BindSampler) X(SamplerParameteri) X(GenFramebuffers) X(DeleteFramebuffers) X(BindFramebuffer)  \
    X(FramebufferTexture2D) X(CheckFramebufferStatus) X(BlitFramebuffer) X(ReadPixels) X(GenBuffers) X(BindBuffer)  \
    X(BufferData) X(BufferSubData) X(BindBufferRange) X(GenVertexArrays) X(BindVertexArray)                         \
    X(EnableVertexAttribArray) X(VertexAttribPointer) X(DrawArrays) X(DrawElements) X(CreateShader) X(ShaderSource) \
    X(CompileShader) X(GetShaderiv) X(GetShaderInfoLog) X(DeleteShader) X(CreateProgram) X(AttachShader)            \
    X(BindAttribLocation) X(LinkProgram) X(GetProgramiv) X(GetProgramInfoLog) X(UseProgram) X(GetUniformLocation)   \
    X(Uniform1i) X(Uniform2f) X(Uniform4f) X(Uniform4fv) X(GetUniformBlockIndex) X(UniformBlockBinding) X(Finish)
#define X(n) static __typeof__(gl##n) *h##n;
KH1_GL_LIST(X)
#undef X
#include "glhost.h"
void w2c_env_glShaderSource(struct w2c_env *e, u32 shader, u32 n, u32 strings, u32 lengths) {
    const GLchar *s[16];
    u32 i, *a = P(strings);
    for (i = 0; i < n && i < 16; i++) s[i] = PN(a[i]);
    hShaderSource(shader, (GLsizei)i, s, PN(lengths));
}
void w2c_env_kh1_gl_string(struct w2c_env *e, u32 name, u32 buf, u32 n) {
    const char *s = (const char *)hGetString(name);
    snprintf(P(buf), n, "%s", s ? s : "");
}

/* SDL's calls are made on the thread's own stack: on Android they reach Java, which refuses a stack it does not know (the
 * game's coroutines).  The game's frames are all on other stacks, so the thread's is free below kh1_host_main's */
static void *own_stack;
typedef struct {
    u32 (*fn)(const u32 *a);
    const u32 *a;
    u32 r;
} Call;
static void call_run(void *u) {
    Call *c = u;
    c->r = c->fn(c->a);
}
static u32 on_own(u32 (*fn)(const u32 *), const u32 *a) {
    Call c = { fn, a, 0 };
    if (own_stack) kh1_call_on_stack(call_run, &c, own_stack);
    else call_run(&c);
    return c.r;
}

/* ---- the window, the pad, the sound ---- */
#include "pad.inc"
void kh1_host_touch(unsigned buttons, int rx, int ry, int lx, int ly) {
    kh1_pc_touch_buttons = buttons;
    kh1_pc_touch_stick[0] = (u8)rx;
    kh1_pc_touch_stick[1] = (u8)ry;
    kh1_pc_touch_stick[2] = (u8)lx;
    kh1_pc_touch_stick[3] = (u8)ly;
}
static SDL_Window *win;
static SDL_GLContext gl;
enum { EV_NONE, EV_QUIT, EV_FULLSCREEN, EV_HIDE, EV_SHOW }; /* wasm/SDL.h KH1_EV_* */
static int gl_load(void) {
#define X(n) \
    if (!(h##n = (__typeof__(h##n))SDL_GL_GetProcAddress("gl" #n))) return 0;
    KH1_GL_LIST(X)
#undef X
    return 1;
}
static u32 do_window(const u32 *a) {
    const u32 w = a[0];
    const u32 h = a[1];
    u32 full = a[2];
    const u32 vsync = a[3];
    const u32 hidden = a[4];
    const u32 es_out = a[5];
    u32 fl = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    int es = 0;
#ifdef __ANDROID__
    es = 1;
    full = 1;
#endif
    if (getenv("KH1_GLES")) es = 1;
    if (hidden) fl |= SDL_WINDOW_HIDDEN;
    else if (full) fl |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    for (; es < 2; es++) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 3);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
        win = SDL_CreateWindow("Kingdom Hearts Final Mix", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, (int)w, (int)h, fl);
        if (win && (gl = SDL_GL_CreateContext(win)) && gl_load()) break;
        if (gl) SDL_GL_DeleteContext(gl);
        if (win) SDL_DestroyWindow(win);
        gl = 0;
        win = 0;
    }
    if (!win) return 0;
    SDL_GL_SetSwapInterval(vsync != 0);
    SDL_ShowCursor(full ? SDL_DISABLE : SDL_ENABLE);
    *(u32 *)P(es_out) = (u32)es;
    return 1;
}
static u32 do_fullscreen(const u32 *a) {
    const u32 on = a[0];
    SDL_SetWindowFullscreen(win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    SDL_ShowCursor(on ? SDL_DISABLE : SDL_ENABLE);
    return 0;
}
static u32 do_size(const u32 *a) {
    const u32 w = a[0];
    const u32 h = a[1];
    SDL_GL_GetDrawableSize(win, P(w), P(h));
    return 0;
}
static u32 do_swap(const u32 *a) {
    SDL_GL_SwapWindow(win);
    return 0;
}
static u32 do_poll(const u32 *a) {
    SDL_Event v;
    while (SDL_PollEvent(&v)) {
        kh1_pc_pad_event(&v);
        /* (Android: SDL holds the thread here while the app is in the background, and its sound with it) */
        if (v.type == SDL_QUIT) return EV_QUIT;
        if (v.type == SDL_KEYDOWN && !v.key.repeat &&
            (v.key.keysym.sym == SDLK_F11 || (v.key.keysym.sym == SDLK_RETURN && v.key.keysym.mod & KMOD_ALT)))
            return EV_FULLSCREEN;
        if (v.type == SDL_WINDOWEVENT && v.window.event == SDL_WINDOWEVENT_MINIMIZED) return EV_HIDE;
        if (v.type == SDL_WINDOWEVENT && (v.window.event == SDL_WINDOWEVENT_RESTORED || v.window.event == SDL_WINDOWEVENT_SHOWN))
            return EV_SHOW;
    }
    return EV_NONE;
}
static u32 do_pad(const u32 *a) {
    const u32 stick = a[0];
    return sample(P(stick));
}
static u32 do_rumble(const u32 *a) {
    const u32 large = a[0];
    const u32 small = a[1];
    const u32 ms = a[2];
    if (ctl) SDL_GameControllerRumble(ctl, (Uint16)large, (Uint16)small, ms);
    return 0;
}
static u32 do_message(const u32 *a) {
    const u32 title = a[0];
    const u32 text = a[1];
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, P(title), P(text), win);
    return 0;
}
void w2c_env_kh1_host_log(struct w2c_env *e, u32 s) { say(P(s)); }
static SDL_AudioDeviceID dev;
static u32 do_audio_open(const u32 *a) {
    SDL_AudioSpec want;
    memset(&want, 0, sizeof want);
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) || !(dev = SDL_OpenAudioDevice(0, 0, &want, 0, 0))) {
        say("audio: none\n");
        return 0;
    }
    SDL_PauseAudioDevice(dev, 0);
    return 1;
}
static u32 do_audio_queued(const u32 *a) {
    return SDL_GetQueuedAudioSize(dev) / 4;
}
static u32 do_audio_push(const u32 *a) {
    const u32 s = a[0];
    const u32 n = a[1];
    SDL_QueueAudio(dev, P(s), n * 4);
    return 0;
}

/* ---- time ---- */
static u64 clock_ns(clockid_t c) {
    struct timespec t;
    clock_gettime(c, &t);
    return (u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec;
}
u64 w2c_env_kh1_host_ns(struct w2c_env *e) { return clock_ns(CLOCK_MONOTONIC); }
static u32 do_delay(const u32 *a) {
    const u32 ms = a[0];
    SDL_Delay(ms);
    return 0;
}

u32 w2c_env_kh1_host_window(struct w2c_env *e, u32 w, u32 h, u32 full, u32 vsync, u32 hidden, u32 es_out) { return on_own(do_window, (const u32[]) { w, h, full, vsync, hidden, es_out }); }
void w2c_env_kh1_host_fullscreen(struct w2c_env *e, u32 on) { on_own(do_fullscreen, (const u32[]) { on }); }
void w2c_env_kh1_host_size(struct w2c_env *e, u32 w, u32 h) { on_own(do_size, (const u32[]) { w, h }); }
void w2c_env_kh1_host_swap(struct w2c_env *e) { on_own(do_swap, 0); }
u32 w2c_env_kh1_host_poll(struct w2c_env *e) { return on_own(do_poll, 0); }
u32 w2c_env_kh1_host_pad(struct w2c_env *e, u32 stick) { return on_own(do_pad, (const u32[]) { stick }); }
void w2c_env_kh1_host_rumble(struct w2c_env *e, u32 large, u32 small, u32 ms) { on_own(do_rumble, (const u32[]) { large, small, ms }); }
void w2c_env_kh1_host_message(struct w2c_env *e, u32 title, u32 text) { on_own(do_message, (const u32[]) { title, text }); }
u32 w2c_env_kh1_host_audio_open(struct w2c_env *e) { return on_own(do_audio_open, 0); }
u32 w2c_env_kh1_host_audio_queued(struct w2c_env *e) { return on_own(do_audio_queued, 0); }
void w2c_env_kh1_host_audio_push(struct w2c_env *e, u32 s, u32 n) { on_own(do_audio_push, (const u32[]) { s, n }); }
void w2c_env_kh1_host_delay(struct w2c_env *e, u32 ms) { on_own(do_delay, (const u32[]) { ms }); }

/* ---- WASI: what the module's C library asks for.  File 3 is the folder "/"; the host's file n is its n + 1 ---- */
#define W(name) w2c_wasi__snapshot__preview1_##name
#define WE struct w2c_wasi__snapshot__preview1 *e
#define H(fd) ((int)(fd) < 3 ? (int)(fd) : (int)(fd) - 1)
static u32 err(void) {
    switch (errno) {
    case 0: return 0;
    case EACCES: case EPERM: return 2;
    case EBADF: return 8;
    case EEXIST: return 20;
    case EINVAL: return 28;
    case EISDIR: return 31;
    case ENOENT: return 44;
    case ENOSPC: return 51;
    case ENOTDIR: return 54;
    case ENOTEMPTY: return 55;
    }
    return 29;
}
static u32 ret(long r) { return r < 0 ? err() : 0; }
/* a file the app was given open (android/: the ISO the player chose) is "/kh1fd/N"; files are read by position, each of
 * the module's with its own, because N's copies share the system's */
static struct {
    u8 positioned;
    s64 at;
} files[256];
static const char *path(u32 p, u32 n, char *b) {
    snprintf(b, 4096, "/%.*s", (int)n, (const char *)P(p));
    return b;
}
static u32 kind(mode_t m) { return S_ISDIR(m) ? 3 : S_ISREG(m) ? 4 : S_ISCHR(m) ? 2 : 0; }
static void put_stat(u32 out, const struct stat *st) {
    u64 *o = P(out);
    memset(o, 0, 64);
    o[0] = st->st_dev;
    o[1] = st->st_ino;
    *(u8 *)(o + 2) = (u8)kind(st->st_mode);
    o[3] = st->st_nlink;
    o[4] = (u64)st->st_size;
    o[5] = (u64)st->st_atime * 1000000000u;
    o[6] = (u64)st->st_mtime * 1000000000u;
    o[7] = (u64)st->st_ctime * 1000000000u;
}
u32 W(clock_time_get)(WE, u32 id, u64 precision, u32 out) {
    *(u64 *)P(out) = clock_ns(id == 0 ? CLOCK_REALTIME : id == 2 ? CLOCK_PROCESS_CPUTIME_ID : CLOCK_MONOTONIC);
    return 0;
}
extern char **environ;
static int env_ours(const char *s) { return !strncmp(s, "KH1_", 4) || !strncmp(s, "TZ=", 3); }
u32 W(environ_sizes_get)(WE, u32 count, u32 bytes) {
    u32 n = 0, b = 0, i;
    for (i = 0; environ && environ[i]; i++)
        if (env_ours(environ[i])) n++, b += (u32)strlen(environ[i]) + 1;
    *(u32 *)P(count) = n;
    *(u32 *)P(bytes) = b;
    return 0;
}
u32 W(environ_get)(WE, u32 list, u32 buf) {
    u32 *l = P(list), i, n = 0;
    for (i = 0; environ && environ[i]; i++)
        if (env_ours(environ[i])) {
            l[n++] = buf;
            strcpy(P(buf), environ[i]);
            buf += (u32)strlen(environ[i]) + 1;
        }
    return 0;
}
u32 W(fd_close)(WE, u32 fd) {
    if (fd == 3) return 0;
    if (fd < 256) files[fd].positioned = 0;
    return ret(close(H(fd)));
}
u32 W(fd_fdstat_get)(WE, u32 fd, u32 out) {
    struct stat st;
    u64 *o = P(out);
    int fl;
    memset(o, 0, 24);
    if (fd == 3) *(u8 *)o = 3;
    else {
        if (fstat(H(fd), &st)) return err();
        *(u8 *)o = (u8)kind(st.st_mode);
        fl = fcntl(H(fd), F_GETFL);
        ((u16 *)o)[1] = fl & O_APPEND ? 1 : 0;
    }
    o[1] = o[2] = ~(u64)0;
    return 0;
}
u32 W(fd_fdstat_set_flags)(WE, u32 fd, u32 flags) { return ret(fcntl(H(fd), F_SETFL, flags & 1 ? O_APPEND : 0)); }
u32 W(fd_prestat_get)(WE, u32 fd, u32 out) {
    if (fd != 3) return 8;
    ((u32 *)P(out))[0] = 0;
    ((u32 *)P(out))[1] = 1;
    return 0;
}
u32 W(fd_prestat_dir_name)(WE, u32 fd, u32 buf, u32 n) {
    if (fd != 3) return 8;
    if (n) *(char *)P(buf) = '/';
    return 0;
}
static u32 rw(u32 fd, u32 iov, u32 n, u32 out, int write_it) {
    u32 *v = P(iov), i, total = 0;
    int pos = fd < 256 && files[fd].positioned;
    for (i = 0; i < n; i++) {
        u32 left = v[2 * i + 1];
        u8 *b = P(v[2 * i]);
        while (left) {
            ssize_t r = pos ? (write_it ? pwrite64(H(fd), b, left, files[fd].at) : pread64(H(fd), b, left, files[fd].at))
                            : (write_it ? write(H(fd), b, left) : read(H(fd), b, left));
            if (r < 0 && errno == EINTR) continue;
            if (r < 0) return total ? (*(u32 *)P(out) = total, 0) : err();
            if (r == 0) goto end;
            if (pos) files[fd].at += r;
            b += r;
            left -= (u32)r;
            total += (u32)r;
            if (!pos && !write_it) goto end;
        }
    }
end:
    *(u32 *)P(out) = total;
    return 0;
}
u32 W(fd_read)(WE, u32 fd, u32 iov, u32 n, u32 out) { return rw(fd, iov, n, out, 0); }
u32 W(fd_write)(WE, u32 fd, u32 iov, u32 n, u32 out) { return rw(fd, iov, n, out, 1); }
u32 W(fd_seek)(WE, u32 fd, u64 off, u32 whence, u32 out) {
    s64 r;
    if (fd < 256 && files[fd].positioned) {
        struct stat st;
        s64 base = whence == 1 ? files[fd].at : 0;
        if (whence == 2) {
            if (fstat(H(fd), &st)) return err();
            base = st.st_size;
        }
        if (base + (s64)off < 0) return 28;
        r = files[fd].at = base + (s64)off;
    } else if ((r = lseek64(H(fd), (off64_t)off, whence == 1 ? SEEK_CUR : whence == 2 ? SEEK_END : SEEK_SET)) < 0)
        return err();
    *(s64 *)P(out) = r;
    return 0;
}
u32 W(fd_readdir)(WE, u32 fd, u32 buf, u32 cap, u64 cookie, u32 used) {
    int f = dup(H(fd));
    DIR *d = f < 0 ? 0 : fdopendir(f);
    struct dirent *x;
    u64 i = 0;
    u32 o = 0;
    u8 *b = P(buf);
    if (!d) return err();
    rewinddir(d);
    while (o < cap && (x = readdir(d))) {
        u8 h[24] = { 0 };
        u32 n = (u32)strlen(x->d_name), k;
        if (i++ < cookie) continue;
        memcpy(h, &i, 8);
        memcpy(h + 16, &n, 4);
        h[20] = x->d_type == DT_DIR ? 3 : x->d_type == DT_REG ? 4 : 0;
        k = cap - o < 24 ? cap - o : 24;
        memcpy(b + o, h, k);
        o += k;
        k = cap - o < n ? cap - o : n;
        memcpy(b + o, x->d_name, k);
        o += k;
    }
    closedir(d);
    *(u32 *)P(used) = o;
    return 0;
}
u32 W(path_open)(WE, u32 dir, u32 look, u32 p, u32 n, u32 oflags, u64 rights, u64 inherit, u32 fdflags, u32 out) {
    char b[4096];
    struct stat st;
    int fd, k, fl = rights >> 6 & 1 ? (rights >> 1 & 1 ? O_RDWR : O_WRONLY) : O_RDONLY;
    path(p, n, b);
    if (sscanf(b, "/kh1fd/%d", &k) == 1) fd = dup(k);
    else {
        if (oflags & 1) fl |= O_CREAT;
        if (oflags & 2) fl = O_RDONLY | O_DIRECTORY;
        if (oflags & 4) fl |= O_EXCL;
        if (oflags & 8) fl |= O_TRUNC;
        if (fdflags & 1) fl |= O_APPEND;
        fd = open(b, fl | O_CLOEXEC, 0644);
    }
    if (fd < 0) return err();
    if (fd + 1 < 256) {
        files[fd + 1].at = 0;
        files[fd + 1].positioned = !(fdflags & 1) && !fstat(fd, &st) && S_ISREG(st.st_mode);
    }
    *(u32 *)P(out) = (u32)fd + 1;
    return 0;
}
u32 W(path_filestat_get)(WE, u32 dir, u32 look, u32 p, u32 n, u32 out) {
    char b[4096];
    struct stat st;
    int k;
    if (sscanf(path(p, n, b), "/kh1fd/%d", &k) == 1 ? fstat(k, &st) : stat(b, &st)) return err();
    put_stat(out, &st);
    return 0;
}
u32 W(path_create_directory)(WE, u32 dir, u32 p, u32 n) { char b[4096]; return ret(mkdir(path(p, n, b), 0755)); }
u32 W(path_remove_directory)(WE, u32 dir, u32 p, u32 n) { char b[4096]; return ret(rmdir(path(p, n, b))); }
u32 W(path_unlink_file)(WE, u32 dir, u32 p, u32 n) { char b[4096]; return ret(unlink(path(p, n, b))); }
u32 W(path_rename)(WE, u32 dir, u32 p, u32 n, u32 dir2, u32 p2, u32 n2) {
    char a[4096], b[4096];
    return ret(rename(path(p, n, a), path(p2, n2, b)));
}
u32 W(poll_oneoff)(WE, u32 in, u32 out, u32 n, u32 done) { /* a sleep */
    u8 *s = P(in), *o = P(out);
    u64 t;
    u32 i;
    for (i = 0; i < n; i++)
        if (!s[48 * i + 8]) {
            memcpy(&t, s + 48 * i + 24, 8);
            if (s[48 * i + 40] & 1) {
                u64 c = clock_ns(CLOCK_MONOTONIC);
                t = t > c ? t - c : 0;
            }
            struct timespec w = { (time_t)(t / 1000000000u), (long)(t % 1000000000u) };
            nanosleep(&w, 0);
            memset(o, 0, 32);
            memcpy(o, s + 48 * i, 8);
            *(u32 *)P(done) = 1;
            return 0;
        }
    return 28;
}
void W(proc_exit)(WE, u32 code) { leave((int)code); }

/* ---- start ---- */
static void on_fault(int sig, siginfo_t *si, void *uc) {
    char b[160];
    signal(sig, SIG_DFL);
    snprintf(b, sizeof b, "host: signal %d at game address %llx\n", sig, (unsigned long long)((uint8_t *)si->si_addr - MEM));
    say(b); /* then the instruction faults again: the system's report */
}
static u32 g_argc, g_argv;
static int g_result;
static void start(void *u) { g_result = (int)w2c_kh1_kh1_main(&inst, g_argc, g_argv); }
int kh1_host_main(int argc, char **argv, const char *base) {
    static char alt[1 << 16], first[1100];
    stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt };
    struct sigaction sa = { .sa_sigaction = on_fault, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER };
    u32 i, *v;
#if defined(__SSE__)
    _mm_setcsr(_mm_getcsr() | 0x8040); /* denormals to zero, as the EE */
#elif defined(__aarch64__)
    { unsigned long f; __asm__ volatile("mrs %0, fpcr" : "=r"(f)); f |= 1ul << 24; __asm__ volatile("msr fpcr, %0" : : "r"(f)); }
#elif defined(__arm__)
    { unsigned f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f)); f |= 1u << 24; __asm__ volatile("vmsr fpscr, %0" : : "r"(f)); }
#endif
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        say(SDL_GetError());
        return 1;
    }
    kh1_pc_pad_init();
    wasm_rt_init();
    wasm2c_kh1_instantiate(&inst, 0, 0);
    sigaltstack(&ss, 0);
    sigaction(SIGSEGV, &sa, 0);
    sigaction(SIGBUS, &sa, 0);
    w2c_kh1_0x5Finitialize(&inst); /* the C library's start */
    g_argv = w2c_kh1_malloc(&inst, 4 * 66 + 8192);
    v = P(g_argv);
    snprintf(first, sizeof first, "--base=%s", base);
    {
        u32 o = g_argv + 4 * 66, end = o + 8192;
        for (i = 0; i < (u32)argc + 1 && g_argc < 64; i++) {
            const char *s = i == 0 ? argv[0] : i == 1 ? first : argv[i - 1];
            u32 n = (u32)strlen(s) + 1;
            if (n > end - o) break;
            memcpy(P(o), s, n);
            v[g_argc++] = o;
            o += n;
        }
        v[g_argc] = 0;
    }
    own_stack = (void *)(((uintptr_t)__builtin_frame_address(0) - 65536) & ~(uintptr_t)15);
    kh1_call_on_stack(start, 0, (char *)pages(8 << 20) + (8 << 20));
    return g_result;
}
#ifndef __ANDROID__
/* relative paths are the module's "/": make them whole */
int main(int argc, char **argv) {
    char base[1024], *a[64];
    int i, n = 0;
    char *b = SDL_GetBasePath();
    snprintf(base, sizeof base, "%s", b ? b : "/");
    for (i = 0; i < argc && n < 63; i++) {
        a[n] = argv[i];
        if (i && argv[i][0] != '-' && argv[i][0] != '/') {
            char *r = realpath(argv[i], 0);
            if (r) a[n] = r;
        }
        n++;
    }
    return kh1_host_main(n, a, base);
}
#endif
