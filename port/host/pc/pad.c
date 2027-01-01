/* platform/pad.h through SDL (docs/pc-port.md "Controls"): the first game controller and the keyboard, written in
 * libpad2's layout (host/vita/pad.c says how the game reads it).  L2 / R2 are the triggers, L3 / R3 the sticks.
 * rcam=1: the right stick turns the camera freely (PlatCamStick); the command menu stays on the d-pad.  swapox=1:
 * cross confirms and circle cancels, and the HUD's icons follow.  Not part of the PS2 build. */
#include <SDL.h>
#include "pc.h"
#include "platform/pad.h"

static SDL_GameController *ctl;
static SDL_JoystickID ctl_id = -1;
static int free_x, free_y;

/* keyboard: kh1_pc_keys' order is the default layout's (README) */
static const struct { SDL_Scancode key; u16 button; } keys[] = {
    { SDL_SCANCODE_UP, PAD_UP }, { SDL_SCANCODE_DOWN, PAD_DOWN },
    { SDL_SCANCODE_LEFT, PAD_LEFT }, { SDL_SCANCODE_RIGHT, PAD_RIGHT },
    { SDL_SCANCODE_RETURN, PAD_START }, { SDL_SCANCODE_BACKSPACE, PAD_SELECT },
    { SDL_SCANCODE_K, PAD_CROSS }, { SDL_SCANCODE_L, PAD_CIRCLE },
    { SDL_SCANCODE_J, PAD_SQUARE }, { SDL_SCANCODE_I, PAD_TRIANGLE },
    { SDL_SCANCODE_SPACE, PAD_CROSS },
    { SDL_SCANCODE_Q, PAD_L1 }, { SDL_SCANCODE_E, PAD_R1 },
    { SDL_SCANCODE_1, PAD_L2 }, { SDL_SCANCODE_3, PAD_R2 },
    { SDL_SCANCODE_Z, PAD_L3 }, { SDL_SCANCODE_C, PAD_R3 },
};
static const struct { SDL_GameControllerButton b; u16 button; } btns[] = {
    { SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_DOWN },
    { SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_RIGHT },
    { SDL_CONTROLLER_BUTTON_START, PAD_START }, { SDL_CONTROLLER_BUTTON_BACK, PAD_SELECT },
    { SDL_CONTROLLER_BUTTON_A, PAD_CROSS }, { SDL_CONTROLLER_BUTTON_B, PAD_CIRCLE },
    { SDL_CONTROLLER_BUTTON_X, PAD_SQUARE }, { SDL_CONTROLLER_BUTTON_Y, PAD_TRIANGLE },
    { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PAD_L1 }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PAD_R1 },
    { SDL_CONTROLLER_BUTTON_LEFTSTICK, PAD_L3 }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, PAD_R3 },
};

/* the touch screen's (android): buttons and both sticks (right x / y, left x / y, 128 the centre) */
u32 kh1_pc_touch_buttons;
u8 kh1_pc_touch_stick[4] = { 128, 128, 128, 128 };

static void open_first(void) {
    int i;
    if (ctl) return;
    for (i = 0; i < SDL_NumJoysticks() && !ctl; i++)
        if (SDL_IsGameController(i)) ctl = SDL_GameControllerOpen(i);
    if (ctl) {
        ctl_id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(ctl));
        kh1_pc_log("pad: %s\n", SDL_GameControllerName(ctl) ? SDL_GameControllerName(ctl) : "a controller");
    }
}

void kh1_pc_pad_init(void) {
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER)) kh1_pc_log("pad: no controllers (%s)\n", SDL_GetError());
    open_first();
}

void kh1_pc_pad_event(const void *ev) {
    const SDL_Event *e = ev;
    if (e->type == SDL_CONTROLLERDEVICEADDED) open_first();
    else if (e->type == SDL_CONTROLLERDEVICEREMOVED && ctl && e->cdevice.which == ctl_id) {
        SDL_GameControllerClose(ctl);
        ctl = 0;
        open_first();
    }
}

static u8 axis(SDL_GameControllerAxis a) {
    int v = SDL_GameControllerGetAxis(ctl, a) / 256 + 128;
    return (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
}

static u32 sample(u8 *stick) {
    const Uint8 *k = SDL_GetKeyboardState(0);
    u32 b = kh1_pc_touch_buttons, i;
    int lx = 0, ly = 0, rx = 0, ry = 0;
    for (i = 0; i < 4; i++) stick[i] = kh1_pc_touch_stick[i];
    /* (Alt+Enter is the window's) */
    if (!(SDL_GetModState() & KMOD_ALT))
        for (i = 0; i < sizeof keys / sizeof *keys; i++)
            if (k[keys[i].key]) b |= keys[i].button;
    if (ctl) {
        for (i = 0; i < sizeof btns / sizeof *btns; i++)
            if (SDL_GameControllerGetButton(ctl, btns[i].b)) b |= btns[i].button;
        if (SDL_GameControllerGetAxis(ctl, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000) b |= PAD_L2;
        if (SDL_GameControllerGetAxis(ctl, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000) b |= PAD_R2;
        stick[0] = axis(SDL_CONTROLLER_AXIS_RIGHTX);
        stick[1] = axis(SDL_CONTROLLER_AXIS_RIGHTY);
        stick[2] = axis(SDL_CONTROLLER_AXIS_LEFTX);
        stick[3] = axis(SDL_CONTROLLER_AXIS_LEFTY);
    }
    lx = k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A];
    ly = k[SDL_SCANCODE_S] - k[SDL_SCANCODE_W];
    rx = k[SDL_SCANCODE_H] - k[SDL_SCANCODE_F];
    ry = k[SDL_SCANCODE_G] - k[SDL_SCANCODE_T];
    if (rx) stick[0] = rx > 0 ? 255 : 0;
    if (ry) stick[1] = ry > 0 ? 255 : 0;
    if (lx) stick[2] = lx > 0 ? 255 : 0;
    if (ly) stick[3] = ly > 0 ? 255 : 0;
    if (lx && ly) { /* a stick's reach on the diagonal */
        stick[2] = lx > 0 ? 218 : 37;
        stick[3] = ly > 0 ? 218 : 37;
    }
    return b;
}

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
    if (!ctl || !kh1_pc.rumble || (!v && !last) || (v == last && now - at < 50)) return 0;
    SDL_GameControllerRumble(ctl, (Uint16)((v >> 1 & 0xFF) * 257), v & 1 ? 0xFFFF : 0, 120);
    last = v;
    at = now;
    return 0;
}
