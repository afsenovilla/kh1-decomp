/* The movies on the PC (platform/movieplay.h, host/port/movie.c's back end; host/vita/movie.c is the Vita's): the
 * PS2's own movie files read from the player's disc image through a second reader, decoded by host/port/moviedec.c.
 * One thread reads the chunks in order, unpacks their sound into a ring and decodes their pictures ahead; audio.c's
 * callback plays the ring, and its samples are the clock the pictures follow (1,600 a picture, 30 a second); with no
 * sound device the wall clock is.  movies=0: each movie ends at once.  Not part of the PS2 build. */
#include <SDL.h>
#include <stdlib.h>
#include <string.h>
#include "pc.h"
#include "platform/movieplay.h"
#include "platform/moviedec.h"

void *func_00120190(s32 name); /* src/io/discfile.c: KINGDOM.IDX's entry for a name */
void *kh1_cd_image_reader_open(void);
int kh1_cd_image_reader_read(void *r, u32 lsn, u32 n, void *buf);
void kh1_cd_image_reader_close(void *r);

#define SLOTS 8
#define RING 131072 /* stereo samples */
#define PER_PIC (KH1_MVD_RATE / KH1_MVD_FPS)
enum { S_FREE, S_READY };

static struct { u8 *yuv; int state, index; } slot[SLOTS];
#ifdef KH1_WASM
#define SDL_LockMutex(m) ((void)0)
#define SDL_UnlockMutex(m) ((void)0)
#else
static SDL_mutex *lock;
static SDL_Thread *th;
#endif
static void *reader;
static KH1MvdHeader head;
static u32 file_lsn, file_size, *offs;
static u8 *chunk;
static s16 *ring;
static u32 *rgba;
static u32 ring_w, ring_r;      /* samples written, played */
static u32 clock_n;             /* the clock's samples */
static u32 fade_len, fade_at;   /* mv_fade: samples in all, done */
static Uint32 tick0;            /* the wall clock's start (no sound device) */
static int open_now, playing, paused, quit, failed, done, current;
static int last_poll_clock; static Uint32 stall;

static int due(void) { return (int)(clock_n / PER_PIC); }

static int at; /* the next picture to read */
/* one chunk read, unpacked and decoded: 0 when there is no room for it yet, -1 at the movie's end */
static int step(void) {
    static s16 pcm[KH1_MVD_SOUND_FRAMES * 2];
    int k = at, i, s, si = -1, stop;
    u32 a, b, first;
    KH1MvdChunk c;
    if (k >= head.pictures) return -1;
    a = head.data + offs[k], b = head.data + offs[k + 1], first = a >> 11;
    if (b <= a || b > file_size) return -1;
    SDL_LockMutex(lock);
    for (i = 0; i < SLOTS && si < 0; i++)
        if (slot[i].state == S_FREE) si = i;
    s = RING - (int)(ring_w - ring_r) >= KH1_MVD_MAX_SOUND * KH1_MVD_SOUND_FRAMES;
    stop = quit;
    SDL_UnlockMutex(lock);
    if (stop) return -1;
    if (si < 0 || !s) return 0;
    at++;
    if (!kh1_cd_image_reader_read(reader, file_lsn + first, ((b + 2047) >> 11) - first, chunk) ||
        kh1_mvd_chunk(chunk + (a - (first << 11)), (int)(b - a), &c)) {
        kh1_pc_log("movie: picture %d could not be read, the movie ends there\n", k);
        return -1;
    }
    for (s = 0; s < c.nsound; s++) {
        if (c.sound_mode[s] == 1 || kh1_mvd_sound(c.sound[s], c.sound_len[s], c.sound_mode[s], pcm)) continue;
        SDL_LockMutex(lock);
        for (i = 0; i < KH1_MVD_SOUND_FRAMES; i++) {
            u32 w = (ring_w + (u32)i) % RING * 2;
            ring[w] = pcm[2 * i];
            ring[w + 1] = pcm[2 * i + 1];
        }
        ring_w += KH1_MVD_SOUND_FRAMES;
        SDL_UnlockMutex(lock);
    }
    /* (a picture already late is not decoded, except the last one) */
    SDL_LockMutex(lock);
    s = due();
    SDL_UnlockMutex(lock);
    if (c.picture && (k + 2 >= s || k == head.pictures - 1)) {
        u8 *y = slot[si].yuv;
        int n = head.width * head.height;
        if (kh1_mvd_picture(c.picture, c.picture_len, head.width, head.height, y, head.width, y + n, y + n * 5 / 4,
                            head.width / 2) == 0) {
            SDL_LockMutex(lock);
            slot[si].index = k;
            slot[si].state = S_READY;
            SDL_UnlockMutex(lock);
        }
    }
    return 1;
}
static void ended(void) {
    SDL_LockMutex(lock);
    done = 1;
    SDL_UnlockMutex(lock);
}
#ifdef KH1_WASM /* no threads: a few pictures ahead each frame (audio.c's step calls it) */
void kh1_pc_movie_step(void) {
    int i, r = 1;
    if (!playing || done) return;
    for (i = 0; i < 2 && r > 0; i++) r = step();
    if (r < 0) ended();
}
#else
static int SDLCALL run(void *arg) {
    int r;
    (void)arg;
    while ((r = step()) >= 0)
        if (!r) SDL_Delay(2);
    ended();
    return 0;
}
#endif

/* on SDL's audio thread */
void kh1_pc_movie_mix(s16 *out, int frames) {
    int i;
#ifndef KH1_WASM
    if (!lock) return;
#endif
    SDL_LockMutex(lock);
    if (playing && !paused) {
        u32 have = ring_w - ring_r, n = have < (u32)frames ? have : (u32)frames;
        for (i = 0; i < (int)n; i++) {
            u32 at = (ring_r + (u32)i) % RING * 2;
            s32 l = ring[at], r = ring[at + 1];
            if (fade_len) {
                s32 g = fade_at < fade_len ? (s32)((u64)(fade_len - fade_at) * 32768 / fade_len) : 0;
                l = l * g >> 15;
                r = r * g >> 15;
                fade_at++;
            }
            l += out[2 * i];
            r += out[2 * i + 1];
            out[2 * i] = (s16)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
            out[2 * i + 1] = (s16)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
        }
        ring_r += n;
        clock_n += done ? (u32)frames : n; /* (a reader that is behind holds the clock) */
    }
    SDL_UnlockMutex(lock);
}

static void release(void) {
    int i;
    for (i = 0; i < SLOTS; i++) {
        free(slot[i].yuv);
        slot[i].yuv = 0;
    }
    free(offs), free(chunk), free(ring), free(rgba);
    offs = 0, chunk = 0, ring = 0, rgba = 0;
    if (reader) kh1_cd_image_reader_close(reader);
    reader = 0;
}

static void mv_close(void) {
    if (!open_now) return;
    SDL_LockMutex(lock);
    quit = 1;
    playing = 0;
    SDL_UnlockMutex(lock);
#ifndef KH1_WASM
    if (th) SDL_WaitThread(th, 0);
    th = 0;
#endif
    release();
    open_now = 0;
}

static int mv_open(const char *name) {
    const u32 *e;
    u8 sec[2048];
    u32 tab, i, max = 0;
    mv_close();
    e = (const u32 *)func_00120190((s32)(unsigned long)name);
    if (!e || e[1] & 1) {
        kh1_pc_log("movie: %s is not in KINGDOM.IDX\n", name);
        return -1;
    }
    file_lsn = e[2];
    file_size = e[3];
    reader = kh1_cd_image_reader_open();
    if (!reader || !kh1_cd_image_reader_read(reader, file_lsn, 1, sec) || kh1_mvd_header(sec, &head)) goto bad;
    tab = (0x30 + 4u * (u32)(head.pictures + 1) + 2047) & ~2047u;
    offs = malloc(tab);
    if (!offs || !kh1_cd_image_reader_read(reader, file_lsn, tab >> 11, offs)) goto bad;
    memmove(offs, (u8 *)offs + 0x30, 4u * (u32)(head.pictures + 1));
    for (i = 0; i < (u32)head.pictures; i++)
        if (offs[i + 1] > offs[i] && offs[i + 1] - offs[i] > max) max = offs[i + 1] - offs[i];
    if (!max || max > 1u << 20) goto bad;
    chunk = malloc(((max + 2047) & ~2047u) + 4096);
    ring = malloc(RING * 4);
    rgba = malloc((size_t)(head.width * head.height * 4));
    for (i = 0; i < SLOTS; i++) {
        slot[i].yuv = malloc((size_t)(head.width * head.height * 3 / 2));
        slot[i].state = S_FREE;
        if (!slot[i].yuv) goto bad;
    }
    if (!chunk || !ring || !rgba) goto bad;
    ring_w = ring_r = clock_n = fade_len = fade_at = 0;
    quit = failed = done = paused = playing = 0;
    current = -1;
    open_now = 1;
    kh1_pc_log("movie: %s, %d x %d, %d pictures\n", name, head.width, head.height, head.pictures);
    return 0;
bad:
    kh1_pc_log("movie: %s could not be opened\n", name);
    release();
    return -1;
}

static int mv_ready(void) { return failed ? -1 : 1; }
static void mv_start(void) {
    at = 0;
#ifndef KH1_WASM
    th = SDL_CreateThread(run, "kh1_movie", 0);
    if (!th) failed = 1;
#endif
    SDL_LockMutex(lock);
    tick0 = stall = SDL_GetTicks();
    last_poll_clock = -1;
    playing = 1;
    SDL_UnlockMutex(lock);
}
static void mv_pause(int on) {
    SDL_LockMutex(lock);
    paused = on;
    SDL_UnlockMutex(lock);
    stall = SDL_GetTicks();
}
static void mv_fade(int frames) {
    SDL_LockMutex(lock);
    fade_at = 0;
    fade_len = (u32)(frames > 0 ? frames : 1) * (KH1_MVD_RATE / 60);
    SDL_UnlockMutex(lock);
}

static int mv_poll(unsigned *ms, unsigned *len) {
    int i, waiting = 0, end;
    Uint32 now = SDL_GetTicks();
    if (!open_now || failed) return 1;
    SDL_LockMutex(lock);
    if (!kh1_pc_audio_on()) { /* no sound device: the wall clock, and the sound let go */
        if (!paused) clock_n += (now - tick0) * (KH1_MVD_RATE / 1000);
        ring_r = (s32)(clock_n - ring_w) < 0 ? clock_n : ring_w;
        tick0 = now;
    }
    for (i = 0; i < SLOTS; i++)
        if (slot[i].state == S_READY && slot[i].index > due()) waiting = 1;
    *len = (unsigned)((u64)head.pictures * 1000 / KH1_MVD_FPS);
    *ms = (unsigned)((u64)clock_n * 1000 / KH1_MVD_RATE);
    end = done && !waiting && ring_r == ring_w && due() >= head.pictures - 1;
    i = (int)clock_n;
    SDL_UnlockMutex(lock);
    if (i != last_poll_clock || paused) {
        last_poll_clock = i;
        stall = now;
    } else if (now - stall > 5000) {
        kh1_pc_log("movie: stalled at picture %d, ended\n", i / PER_PIC);
        return 1;
    }
    return end || (done && due() >= head.pictures);
}

static u8 clamp8(s32 v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
/* BT.601, video range */
static void to_rgba(const u8 *y, int w, int h, u32 *out) {
    const u8 *cb = y + w * h, *cr = y + w * h * 5 / 4;
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            s32 l = 298 * (y[j * w + i] - 16), u = cb[j / 2 * (w / 2) + i / 2] - 128, v = cr[j / 2 * (w / 2) + i / 2] - 128;
            out[j * w + i] = (u32)clamp8((l + 409 * v + 128) >> 8) | (u32)clamp8((l - 100 * u - 208 * v + 128) >> 8) << 8 |
                             (u32)clamp8((l + 516 * u + 128) >> 8) << 16 | 0xFF000000u;
        }
}

const u32 *kh1_pc_movie_picture(int *w, int *h, int *fresh) {
    int i, best = -1;
    *fresh = 0;
    if (!playing) return 0;
    SDL_LockMutex(lock);
    for (i = 0; i < SLOTS; i++)
        if (slot[i].state == S_READY && slot[i].index <= due() && (best < 0 || slot[i].index > slot[best].index)) best = i;
    SDL_UnlockMutex(lock);
    if (best >= 0) { /* (the slot stays ours: only this thread frees a ready one) */
        to_rgba(slot[best].yuv, head.width, head.height, rgba);
        SDL_LockMutex(lock);
        current = slot[best].index;
        for (i = 0; i < SLOTS; i++)
            if (slot[i].state == S_READY && slot[i].index <= current) slot[i].state = S_FREE;
        SDL_UnlockMutex(lock);
        *fresh = 1;
    }
    *w = head.width;
    *h = head.height;
    return current >= 0 ? rgba : 0;
}

static const KH1MoviePlayer player = { mv_open, mv_ready, mv_start, mv_pause, mv_fade, mv_poll, mv_close };
void kh1_pc_movie_init(void) {
    if (!kh1_pc.movies) return;
#ifndef KH1_WASM
    lock = SDL_CreateMutex();
#endif
    kh1_movie_player = &player;
}
