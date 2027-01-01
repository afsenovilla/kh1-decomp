/* The part of SDL 2 that host/pc uses, for the wasm32 build: what needs the system is asked of the host (host.c, with
 * the real SDL); the rest is here.  One thread: no locks; audio.c and movie.c work a step a frame. */
#ifndef KH1_WASM_SDL_H
#define KH1_WASM_SDL_H
#include <stdint.h>
#include <string.h>
#include <strings.h>
typedef uint8_t Uint8;
typedef uint16_t Uint16;
typedef int16_t Sint16;
typedef uint32_t Uint32;
typedef int32_t SDL_JoystickID;
typedef struct SDL_Window SDL_Window;
typedef void *SDL_GLContext;
#define SDLCALL
#define SDL_strcasecmp strcasecmp
#define SDL_KMOD_ALT 1
typedef struct { Uint32 type, a, b; } SDL_Event; /* type: kh1_host_poll's KH1_EV_* */
enum { KH1_EV_NONE, KH1_EV_QUIT, KH1_EV_FULLSCREEN, KH1_EV_HIDE, KH1_EV_SHOW };
int KH1_IMPORT(kh1_host_poll)(void);
unsigned long long KH1_IMPORT(kh1_host_ns)(void);
void KH1_IMPORT(kh1_host_delay)(Uint32 ms);
/* es <- 1 for an OpenGL ES context; 0: none */
int KH1_IMPORT(kh1_host_window)(int w, int h, int fullscreen, int vsync, int hidden, int *es);
void KH1_IMPORT(kh1_host_fullscreen)(int on);
void KH1_IMPORT(kh1_host_size)(int *w, int *h);
void KH1_IMPORT(kh1_host_swap)(void);
/* the pad: PAD_* bits, and the sticks as libpad2 has them (right x / y, left x / y) */
Uint32 KH1_IMPORT(kh1_host_pad)(Uint8 *stick);
void KH1_IMPORT(kh1_host_rumble)(Uint32 large, Uint32 small, Uint32 ms);
int KH1_IMPORT(kh1_host_audio_open)(void);          /* 48 kHz stereo */
Uint32 KH1_IMPORT(kh1_host_audio_queued)(void);     /* stereo pairs not played yet */
void KH1_IMPORT(kh1_host_audio_push)(const short *s, int frames);
void KH1_IMPORT(kh1_host_message)(const char *title, const char *text);
void KH1_IMPORT(kh1_host_log)(const char *s);
static inline Uint32 SDL_GetTicks(void) { return (Uint32)(kh1_host_ns() / 1000000u); }
static inline uint64_t SDL_GetPerformanceCounter(void) { return kh1_host_ns(); }
static inline uint64_t SDL_GetPerformanceFrequency(void) { return 1000000000u; }
static inline void SDL_Delay(Uint32 ms) { kh1_host_delay(ms); }
#endif
