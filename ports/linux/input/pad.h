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

// The game's raw pad word from held kPad* bits plus stick axes (the fight code feeds this
// through the ported pad pipeline once per frame). Bit layout: docs/specs/input.md.
// The left stick folds into the direction bits — a port choice: the original read the DS2
// analog bytes through a separate path.
uint32_t pad_game_raw(uint32_t buttons, int16_t lx = 0, int16_t ly = 0);

struct PadState {
    uint32_t buttons = 0;
    int16_t lx = 0, ly = 0, rx = 0, ry = 0; // -32768..32767

    // The game's raw pad word (docs/specs/input.md): bit0 L1, bit1 L2, bit2 R1, bit3 R2,
    // bit4 Triangle, bit5 Circle, bit6 Cross, bit7 Square, bit8 Select, bit9 L3, bit10 R3,
    // bit11 Start, bit12 Up, bit13 Right, bit14 Down, bit15 Left.
    uint32_t game_raw() const { return pad_game_raw(buttons, lx, ly); }
};

class Pad {
public:
    // Attach to the first two gamepads SDL knows about, if any: the first is player one's, the second player two's.
    void open();
    // Feed one SDL event (call for every event the engine polls).
    void feed(const SDL_Event& ev);

    PadState state(int player) const;
    bool present(int player) const { return player == 0 || gamepad_[player] || keyboard == player; }

    int keyboard = 0; // whose the keyboard is

private:
    int slot(uint32_t id) const; // whose this gamepad is, or -1
    void* gamepad_[2] = {};      // SDL_Gamepad*
    PadState cur_[2];
    uint32_t keys_ = 0;
};

} // namespace t4r
