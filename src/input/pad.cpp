#include "input/pad.h"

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

void Pad::open() {
    // The first device SDL knows a gamepad mapping for (a bare joystick has no standard layout).
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n && !gamepad_; i++)
        gamepad_ = SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
}

void Pad::feed(const SDL_Event& ev) {
    switch (ev.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        bool down = ev.type == SDL_EVENT_KEY_DOWN;
        for (const auto& m : kKeys)
            if (ev.key.key == m.key) {
                if (down)
                    cur_.buttons |= m.button;
                else
                    cur_.buttons &= ~m.button;
            }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        if (!gamepad_ || ev.gbutton.which != SDL_GetGamepadID((SDL_Gamepad*)gamepad_))
            break;
        uint32_t b = gamepad_button((SDL_GamepadButton)ev.gbutton.button);
        if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
            cur_.buttons |= b;
        else
            cur_.buttons &= ~b;
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (!gamepad_ || ev.gaxis.which != SDL_GetGamepadID((SDL_Gamepad*)gamepad_))
            break;
        switch (ev.gaxis.axis) {
        case SDL_GAMEPAD_AXIS_LEFTX: cur_.lx = ev.gaxis.value; break;
        case SDL_GAMEPAD_AXIS_LEFTY: cur_.ly = ev.gaxis.value; break;
        case SDL_GAMEPAD_AXIS_RIGHTX: cur_.rx = ev.gaxis.value; break;
        case SDL_GAMEPAD_AXIS_RIGHTY: cur_.ry = ev.gaxis.value; break;
        // SDL3 makes the triggers axes; the DS2 had them as buttons, so threshold them.
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
            if (ev.gaxis.value > 100)
                cur_.buttons |= kPadL2;
            else
                cur_.buttons &= ~kPadL2;
            break;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
            if (ev.gaxis.value > 100)
                cur_.buttons |= kPadR2;
            else
                cur_.buttons &= ~kPadR2;
            break;
        default: break;
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_ADDED:
        if (!gamepad_)
            gamepad_ = SDL_OpenGamepad(ev.gdevice.which); // hot-plug: take the first pad that appears
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (gamepad_ && ev.gdevice.which == SDL_GetGamepadID((SDL_Gamepad*)gamepad_)) {
            SDL_CloseGamepad((SDL_Gamepad*)gamepad_);
            gamepad_ = nullptr;
            cur_ = {};
            open(); // fall back to another pad that is still connected
        }
        break;
    default:
        break;
    }
}

uint32_t Pad::edges() {
    uint32_t e = cur_.buttons & ~prev_.buttons;
    prev_.buttons = cur_.buttons;
    return e;
}

} // namespace t4r
