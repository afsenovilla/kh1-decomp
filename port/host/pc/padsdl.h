/* The controller and the keyboard as the game's buttons, through SDL: pad.c's, and wasm/host.c's, which samples them
 * for the wasm32 module (the including file has u8 - u32 and platform/pad.h). */
static SDL_GameController *ctl;
static SDL_JoystickID ctl_id = -1;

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
