/* The PC and Android front end's own names (host/pc).  Not part of the PS2 build. */
#ifndef KH1_PC_H
#define KH1_PC_H
#include "common.h"

typedef struct {
    char iso[1024];     /* iso=: the player's disc image; empty: the first *.iso / *.bin beside the program, else asked */
    int fullscreen;     /* fullscreen= */
    int width, height;  /* width= height=: the window */
    f32 scale;          /* scale=: the 3D's and the display's size, times the PS2's */
    int wide;           /* wide=: 0 4:3, 1 16:9 */
    int vsync;          /* vsync= */
    int volume;         /* volume=: 0 - 100 */
    int swapox;         /* swapox=: 1 cross confirms (the western layout), 0 circle (the Japanese disc's) */
    int rcam;           /* rcam=: 1 the right stick turns the camera freely, 0 it is the d-pad's, as on the PS2 */
    int rcam_invx, rcam_invy;
    int rumble;         /* rumble= */
    int skipscenes;     /* skipscenes=: START skips a scene or a movie */
    int movies;         /* movies= */
    int sound;          /* sound= */
    int audio_ms;       /* audioms=: how far the sound is mixed ahead */
} KH1PcConfig;
extern KH1PcConfig kh1_pc;

void kh1_pc_log(const char *fmt, ...);
void kh1_pc_poll(void);               /* main.c: the window's events */
void kh1_pc_pad_event(const void *e); /* pad.c: an SDL_Event */
void kh1_pc_pad_init(void);
void kh1_pc_audio_init(void);         /* audio.c: before the game's main */
void kh1_pc_audio_quit(void);
void kh1_pc_audio_lock(void);         /* the output's callback held off */
void kh1_pc_audio_unlock(void);
int kh1_pc_audio_on(void);            /* the output device runs: it is the movies' clock */
void kh1_pc_movie_init(void);         /* movie.c */
/* audio.c's callback: the movie's sound added to out (stereo pairs, 48 kHz) */
void kh1_pc_movie_mix(s16 *out, int frames);
/* the picture due now (RGBA8, *w x *h), 0 when no movie plays; *fresh: it is not the last call's */
const u32 *kh1_pc_movie_picture(int *w, int *h, int *fresh);
#endif
