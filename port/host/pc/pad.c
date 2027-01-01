/* platform/pad.h through SDL (docs/pc-port.md "Controls"): the first game controller and the keyboard, written in
 * libpad2's layout (host/vita/pad.c says how the game reads it).  L2 / R2 are the triggers, L3 / R3 the sticks.
 * rcam=1: the right stick turns the camera freely (PlatCamStick); the command menu stays on the d-pad.  swapox=1:
 * cross confirms and circle cancels, and the HUD's icons follow.  Not part of the PS2 build. */
#include <SDL.h>
#include "pc.h"
#include "platform/pad.h"

static int free_x, free_y;
#ifndef KH1_WASM
#include "padsdl.h"
#else /* the host samples them, touch screen included (wasm/host.c) */
void kh1_pc_pad_init(void) {}
static u32 sample(u8 *stick) { return kh1_host_pad(stick); }
#endif

static int dead(int v) {
    v -= 128;
    return v > 20 ? v - 20 : v < -20 ? v + 20 : 0;
}

/* full tilt: 2 degrees a time step across (the game's own L2 / R2 speed), 1.5 up and down (host/vita/pad.c) */
int PlatCamStick(f32 *yaw, f32 *pitch) {
    *yaw = (f32)free_x / 107.0f * 0.034906585f;
    *pitch = (f32)free_y / 107.0f * 0.026179939f;
    return free_x || free_y;
}

int PlatDbcInit(void) { return 0; }
int PlatPadInit(int mode) { return 0; }
int PlatPadCreateSocket(void *param, void *addr) { return 0; }
int PlatPadGetState(int socket) { return 1; } /* stable: the keyboard is always there */
int PlatPadGetButtonProfile(int socket, void *profile) {
    u8 *p = profile;
    p[0] = p[1] = p[2] = p[3] = 0xFF;
    return 4;
}

void kh1_sceneskip_pad(u8 *data); /* host/port/sceneskip.c: skipscenes=1's START */
extern int kh1_port_swap_ox;      /* host/ovr/hudicons.c: the HUD's icons */
int PlatPadRead(int socket, u8 *data) {
    u8 stick[4];
    u32 b;
    b = sample(stick);
    kh1_port_swap_ox = kh1_pc.swapox;
    if (kh1_pc.swapox)
        b = (b & ~(u32)(PAD_CIRCLE | PAD_CROSS)) | (b & PAD_CIRCLE ? PAD_CROSS : 0) | (b & PAD_CROSS ? PAD_CIRCLE : 0);
    free_x = free_y = 0;
    if (kh1_pc.rcam) {
        free_x = dead(stick[0]) * (kh1_pc.rcam_invx ? -1 : 1);
        free_y = dead(stick[1]) * (kh1_pc.rcam_invy ? -1 : 1);
        stick[0] = stick[1] = 128;
    }
    data[0] = ~b & 0xFF;
    data[1] = (~b >> 8) & 0xFF;
    data[2] = stick[0];
    data[3] = stick[1];
    data[4] = stick[2];
    data[5] = stick[3];
    kh1_sceneskip_pad(data);
    return 6;
}
/* the DualShock 2's two motors (padread.nostrict.c func_0011f668): bit 0 the small one, bits 1 - 8 the large one's
 * strength; given every frame, so each call lasts a little longer than one */
int PlatVibSetActParam(int socket, int psize, u8 *profile, int dsize, void *data) {
    static u32 last;
    static Uint32 at;
    const u8 *d = data;
    u32 v = d[0] | (u32)d[1] << 8;
    Uint32 now = SDL_GetTicks();
#ifndef KH1_WASM
    if (!ctl) return 0;
#endif
    if (!kh1_pc.rumble || (!v && !last) || (v == last && now - at < 50)) return 0;
#ifdef KH1_WASM
    kh1_host_rumble((v >> 1 & 0xFF) * 257, v & 1 ? 0xFFFF : 0, 120);
#else
    SDL_GameControllerRumble(ctl, (Uint16)((v >> 1 & 0xFF) * 257), v & 1 ? 0xFFFF : 0, 120);
#endif
    last = v;
    at = now;
    return 0;
}
