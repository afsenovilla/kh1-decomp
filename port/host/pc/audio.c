/* The sound's output through SDL (docs/sound-spec.md; host/vita/audio.c is the Vita's): once host/port/snd.c runs the
 * disc's own sound driver, one thread steps the driver's ticks and mixes them into a ring, and SDL's callback plays
 * the ring at 48 kHz and adds the movie's sound (movie.c).  Not part of the PS2 build. */
#include <SDL.h>
#include <string.h>
#include "pc.h"

int kh1_snd_tick_step(void);
int kh1_snd_mix_step(s16 *out);
void kh1_snd_threads_begin(void);
void kh1_snd_set_lock(void (*l)(void), void (*u)(void));
extern void (*kh1_snd_started)(void);
extern int kh1_snd_wanted;

#define RATE 48000
#ifdef KH1_WASM /* no threads: each frame mixes what the output has played since the last one (host/pc/main.c) */
static int on, started;
u32 kh1_pc_snd_short;
static void none(void) {}
static void start(void) {
    if (started) return;
    kh1_snd_threads_begin();
    started = 1;
}
void kh1_pc_movie_step(void);
void kh1_pc_audio_step(void) {
    static s16 tick[400], buf[400];
    u32 lead = (u32)(kh1_pc.audio_ms < 35 ? 35 : kh1_pc.audio_ms > 250 ? 250 : kh1_pc.audio_ms) * RATE / 1000, have, i;
    kh1_pc_movie_step();
    if (!on) return;
    have = kh1_host_audio_queued();
    if (!have && started) kh1_pc_snd_short++;
    for (; have < lead; have += 200) {
        int n = 0, tries;
        for (tries = 0; started && !n && tries < 8; tries++) {
            kh1_snd_tick_step();
            n = kh1_snd_mix_step(tick);
        }
        if (n > 0) memcpy(buf, tick, sizeof buf);
        else memset(buf, 0, sizeof buf);
        kh1_pc_movie_mix(buf, 200);
        if (kh1_pc.volume < 100)
            for (i = 0; i < 400; i++) buf[i] = (s16)(buf[i] * kh1_pc.volume / 100);
        kh1_host_audio_push(buf, 200);
    }
}
int kh1_pc_audio_on(void) { return on; }
void kh1_pc_audio_init(void) {
    if (!kh1_pc.sound || !(on = kh1_host_audio_open())) return;
    kh1_snd_set_lock(none, none);
    kh1_snd_started = start;
    kh1_snd_wanted = 1;
}
void kh1_pc_audio_quit(void) { on = 0; }
#else
#define RING 16384u /* stereo pairs, a power of two */
static s16 ring[RING * 2];
static SDL_atomic_t wr, rd, quit;
static SDL_mutex *lock;
static SDL_sem *room;
static SDL_Thread *mixer;
static SDL_AudioDeviceID dev;
static u32 lead = 2048;
u32 kh1_pc_snd_short; /* callbacks the ring could not fill */

static void l_lock(void) { SDL_LockMutex(lock); }
static void l_unlock(void) { SDL_UnlockMutex(lock); }

static u32 level(void) { return (u32)SDL_AtomicGet(&wr) - (u32)SDL_AtomicGet(&rd); }

static void SDLCALL play(void *user, Uint8 *stream, int len) {
    s16 *out = (s16 *)stream;
    u32 n = (u32)len / 4, have = level(), r = (u32)SDL_AtomicGet(&rd), i, k = have < n ? have : n;
    (void)user;
    for (i = 0; i < k; i++) {
        u32 at = (r + i) % RING * 2;
        out[i * 2] = ring[at];
        out[i * 2 + 1] = ring[at + 1];
    }
    memset(out + k * 2, 0, (n - k) * 4);
    if (k < n && mixer) kh1_pc_snd_short++;
    SDL_AtomicSet(&rd, (int)(r + k));
    if (mixer && !SDL_SemValue(room)) SDL_SemPost(room);
    kh1_pc_movie_mix(out, (int)n);
    if (kh1_pc.volume < 100)
        for (i = 0; i < n * 2; i++) out[i] = (s16)(out[i] * kh1_pc.volume / 100);
}

static int SDLCALL mix(void *arg) {
    static s16 buf[200 * 2] __attribute__((aligned(64)));
    (void)arg;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    while (!SDL_AtomicGet(&quit)) {
        int n, i, ticked;
        if (level() >= lead) {
            SDL_SemWaitTimeout(room, 20);
            continue;
        }
        ticked = kh1_snd_tick_step();
        n = kh1_snd_mix_step(buf);
        if (n > 0) {
            u32 w = (u32)SDL_AtomicGet(&wr);
            for (i = 0; i < n; i++) {
                u32 at = (w + (u32)i) % RING * 2;
                ring[at] = buf[i * 2];
                ring[at + 1] = buf[i * 2 + 1];
            }
            SDL_AtomicSet(&wr, (int)(w + (u32)n));
        } else if (!ticked)
            SDL_Delay(1);
    }
    return 0;
}

/* snd.c, once the game has bound the sound driver */
static void start(void) {
    if (mixer) return;
    kh1_snd_threads_begin();
    mixer = SDL_CreateThread(mix, "kh1_sound", 0);
    kh1_pc_log("sound: the disc's driver runs, mixed %u ms ahead\n", lead * 1000 / RATE);
}

int kh1_pc_audio_on(void) { return dev != 0; }

void kh1_pc_audio_init(void) {
    SDL_AudioSpec want, got;
    if (!kh1_pc.sound) return;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        kh1_pc_log("sound: none (%s)\n", SDL_GetError());
        return;
    }
    SDL_zero(want);
    want.freq = RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = play;
    lock = SDL_CreateMutex();
    room = SDL_CreateSemaphore(0);
    /* (no changes allowed: SDL converts when the device differs) */
    dev = SDL_OpenAudioDevice(0, 0, &want, &got, 0);
    if (!dev) {
        kh1_pc_log("sound: no device (%s)\n", SDL_GetError());
        return;
    }
    lead = (u32)(kh1_pc.audio_ms < 10 ? 10 : kh1_pc.audio_ms > 250 ? 250 : kh1_pc.audio_ms) * RATE / 1000;
    if (lead < (u32)got.samples * 2) lead = (u32)got.samples * 2;
    SDL_PauseAudioDevice(dev, 0);
    kh1_snd_set_lock(l_lock, l_unlock);
    kh1_snd_started = start;
    kh1_snd_wanted = 1;
}

void kh1_pc_audio_quit(void) {
    SDL_AtomicSet(&quit, 1);
    if (mixer) SDL_WaitThread(mixer, 0);
    mixer = 0;
    if (dev) SDL_CloseAudioDevice(dev);
    dev = 0;
}
#endif
