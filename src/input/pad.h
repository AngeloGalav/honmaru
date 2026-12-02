#pragma once

// A virtual DualShock 2 (docs/ARCHITECTURE.md): the engine only ever sees this state, never a raw device.
// Filled from SDL keyboard and gamepad events; the fight code will read it exactly like the original
// reads the pad (button bits + two analog sticks).

#include <cstdint>

union SDL_Event;

namespace t4r {

enum PadButton : uint32_t {
    kPadUp = 1u << 0,
    kPadDown = 1u << 1,
    kPadLeft = 1u << 2,
    kPadRight = 1u << 3,
    kPadSelect = 1u << 4,
    kPadStart = 1u << 5,
    kPadL3 = 1u << 6,
    kPadR3 = 1u << 7,
    kPadL1 = 1u << 8,
    kPadR1 = 1u << 9,
    kPadL2 = 1u << 10,
    kPadR2 = 1u << 11,
    kPadTriangle = 1u << 12,
    kPadCircle = 1u << 13,
    kPadCross = 1u << 14,
    kPadSquare = 1u << 15,
};

struct PadState {
    uint32_t buttons = 0;
    int16_t lx = 0, ly = 0, rx = 0, ry = 0; // -32768..32767
};

class Pad {
public:
    // Attach to the first gamepad SDL knows about, if any.
    void open();
    // Feed one SDL event (call for every event the engine polls).
    void feed(const SDL_Event& ev);

    const PadState& state() const { return cur_; }
    // Buttons pressed since the last call to latch() (call once per frame, after feed).
    uint32_t edges();

private:
    void* gamepad_ = nullptr; // SDL_Gamepad*
    PadState cur_, prev_;
};

} // namespace t4r
