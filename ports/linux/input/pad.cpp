#include "linux/input/pad.h"

#include <SDL3/SDL.h>

namespace t4r {

// Keyboard mapping (the fallback when no pad is plugged in): arrows = D-pad, Enter = Start,
// Backspace = Select, Z/X/A/S = Cross/Circle/Triangle/Square, Q/W = L1/R1, 1/2 = L2/R2.
// Gamepads use SDL's standard mapping (South = Cross, East = Circle, ...).

namespace {
struct KeyMap {
    SDL_Keycode key;
    uint32_t button;
};
constexpr KeyMap kKeys[] = {
    {SDLK_UP, kPadUp},           {SDLK_DOWN, kPadDown},
    {SDLK_LEFT, kPadLeft},       {SDLK_RIGHT, kPadRight},
    {SDLK_RETURN, kPadStart},    {SDLK_BACKSPACE, kPadSelect},
    {SDLK_Z, kPadCross},         {SDLK_X, kPadCircle},
    {SDLK_A, kPadTriangle},      {SDLK_S, kPadSquare},
    {SDLK_Q, kPadL1},            {SDLK_W, kPadR1},
    {SDLK_1, kPadL2},            {SDLK_2, kPadR2},
};

uint32_t gamepad_button(SDL_GamepadButton b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return kPadUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return kPadDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return kPadLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return kPadRight;
    case SDL_GAMEPAD_BUTTON_BACK: return kPadSelect;
    case SDL_GAMEPAD_BUTTON_START: return kPadStart;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return kPadL3;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return kPadR3;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return kPadL1;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return kPadR1;
    case SDL_GAMEPAD_BUTTON_WEST: return kPadSquare;     // PS Square, Xbox X
    case SDL_GAMEPAD_BUTTON_EAST: return kPadCircle;     // PS Circle, Xbox B
    case SDL_GAMEPAD_BUTTON_SOUTH: return kPadCross;     // PS Cross, Xbox A
    case SDL_GAMEPAD_BUTTON_NORTH: return kPadTriangle;  // PS Triangle, Xbox Y
    default: return 0;
    }
}
} // namespace

// kPad* bit -> game raw bit (docs/specs/input.md: the pad driver stores the DS2 button
// bytes byte-swapped, so the D-pad lands in the high nibble and Start is bit 11).
uint32_t pad_game_raw(uint32_t buttons, int16_t lx, int16_t ly) {
    static constexpr uint8_t kGameBit[16] = {12, 14, 15, 13, 8, 11, 9, 10, 0, 2, 1, 3, 4, 5, 6, 7};
    uint32_t raw = 0;
    for (int i = 0; i < 16; i++)
        if (buttons & (1u << i))
            raw |= 1u << kGameBit[i];
    constexpr int16_t kDead = 8000; // stick-to-direction dead zone (port choice)
    if (ly < -kDead)
        raw |= 1u << 12;
    if (ly > kDead)
        raw |= 1u << 14;
    if (lx < -kDead)
        raw |= 1u << 15;
    if (lx > kDead)
        raw |= 1u << 13;
    return raw;
}

int Pad::slot(uint32_t id) const {
    for (int i = 0; i < 2; i++)
        if (gamepad_[i] && SDL_GetGamepadID((SDL_Gamepad*)gamepad_[i]) == id)
            return i;
    return -1;
}

PadState Pad::state(int player) const {
    PadState s = cur_[player];
    if (player == keyboard)
        s.buttons |= keys_;
    return s;
}

void Pad::open() {
    // The devices SDL knows a gamepad mapping for (a bare joystick has no standard layout).
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++)
        if (void** to = !gamepad_[0] ? &gamepad_[0] : !gamepad_[1] ? &gamepad_[1] : nullptr; to && slot(ids[i]) < 0)
            *to = SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
}

void Pad::feed(const SDL_Event& ev) {
    const auto set = [](uint32_t& buttons, uint32_t which, bool down) { buttons = down ? buttons | which : buttons & ~which; };
    switch (ev.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        for (const auto& m : kKeys)
            if (ev.key.key == m.key)
                set(keys_, m.button, ev.type == SDL_EVENT_KEY_DOWN);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (const int i = slot(ev.gbutton.which); i >= 0)
            set(cur_[i].buttons, gamepad_button((SDL_GamepadButton)ev.gbutton.button), ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const int i = slot(ev.gaxis.which);
        if (i < 0)
            break;
        PadState& cur = cur_[i];
        switch (ev.gaxis.axis) {
        case SDL_GAMEPAD_AXIS_LEFTX: cur.lx = ev.gaxis.value; break;
        case SDL_GAMEPAD_AXIS_LEFTY: cur.ly = ev.gaxis.value; break;
        case SDL_GAMEPAD_AXIS_RIGHTX: cur.rx = ev.gaxis.value; break;
        case SDL_GAMEPAD_AXIS_RIGHTY: cur.ry = ev.gaxis.value; break;
        // SDL3 makes the triggers axes; the DS2 had them as buttons, so threshold them.
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: set(cur.buttons, kPadL2, ev.gaxis.value > 100); break;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: set(cur.buttons, kPadR2, ev.gaxis.value > 100); break;
        default: break;
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_ADDED:
        open(); // hot-plug: it goes to the first player without one
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (const int i = slot(ev.gdevice.which); i >= 0) {
            SDL_CloseGamepad((SDL_Gamepad*)gamepad_[i]);
            gamepad_[i] = nullptr;
            cur_[i] = {};
            open(); // another one may be there
        }
        break;
    default:
        break;
    }
}

} // namespace t4r
