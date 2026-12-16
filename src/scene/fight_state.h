#pragma once

// The live fight state (J6): an engine-owned byte image of EE RAM carrying the program's file-backed
// segments, two synthetic fighters and the round globals, run through the ported, diff-tested round
// state machine (fight/round.h) one tick per frame. The hooks stand in for the game's sound,
// announcer and sub-mode layers: they queue the hud.md §6 announcement slots and answer the few
// program-table lookups the round code asks for. Facts: docs/specs/round_flow.md, docs/specs/hud.md §6.
//
// The engine drives the sub-mode layer's side of the handshake: the round code requests sub-mode 0x16
// (first round) or 0xC (next round) at 0x357D48 and the engine answers with fight::round_start plus
// pending state 1 (the entrances); 0x1D/0x1E with the match over is the fight's end.

#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r {

class ElfImage;

class FightState {
public:
    // One announcement slot of hud.md §6 (16 x 0x74 in the game; we keep only the live ones).
    // (x, y) is the top-left the game queues (the callers centre the text themselves).
    struct Slot {
        std::string text;
        int x = 0, y = 0, colour = 0, font = 0, hold = 0;
        float start = 1.0f; // start scale; zooms to 1.0 in 8 frames, holds, zooms back as it fades
        int frame = 0;
    };

    // One text-queue record the printer flushed this frame (text.md §3.1): the live engine collects
    // them where the original's draw pass would draw them (the printer's tail 0x22B6A0).
    struct TextRun {
        int x = 0, y = 0, font = 0, colour = 0, alpha = 0;
        std::string text;
    };

    struct Options {
        u32 file[2] = {56, 13}; // character files (modes.md §4.2): KAZUYA, KING
        int timer_config = 2;   // 0x357D70: 0 = 30 s, 1 = 40 s, 2 = 60 s, 3 = 80 s, 4 = 99 s
    };

    bool init(const ElfImage&, const Options&, std::string& err);

    // One frame at 60 Hz. raw0/raw1 are the ports' game raw pad words (input.md): the engine
    // feeds them through the ported pad pipeline (fight/input.h) exactly like the original pump.
    void tick(uint32_t raw0, uint32_t raw1 = 0);

    // Demo aid: script a KO by zeroing a fighter's health (the round code ends the round itself).
    void set_health(int side, s32 hp) { wr32(ram_, fighter(side) + 0x6BC, u32(hp)); }

    // The fighter of a side: the game's own pointers (0x2A9420), which init points at kF0.
    u32 fighter(int side) const { return rd32(ram_, 0x2A9420 + 4 * u32(side & 1)); }
    const Bytes& ram() const { return ram_; } // the fight's EE RAM image (read-only, for presentation)
    // The RAM for the HUD list drawer, which resets the lists as the original's 0x1F1EF0 does.
    std::span<u8> ram_mut() { return ram_; }
    // Whether the last tick ran the real frame (seeded, T4R_LIVE_DISPATCH): the HUD lists and the
    // text runs are then the game's own.
    bool live() const { return live_; }
    const std::vector<TextRun>& text_runs() const { return text_runs_; }
    // Whether the fighters are real (T4R_FIGHT_SEED: a capture's whole RAM) rather than stand-ins.
    bool seeded() const { return seeded_; }
    s32 state() const { return s32(rd32(ram_, kState)); }
    s32 state_frames() const { return s32(rd32(ram_, 0x35606C)); }
    s32 timer() const { return s32(rd32(ram_, kTimer)); }
    s32 hp(int side) const { return s32(rd32(ram_, fighter(side) + 0x6BC)); }
    s32 maxhp(int side) const { return s32(rd32(ram_, fighter(side) + 0x6C0)); }
    int wins(int side) const { return s16(rd16(ram_, fighter(side) + 0x8E)); }
    int char_id(int side) const { return s16(rd16(ram_, fighter(side) + 0x42)); }
    int rounds_played() const { return int(rd32(ram_, 0x356078)); }
    int rounds_to_win() const { return int(rd32(ram_, 0x357D74)); }
    int elapsed() const { return int(rd32(ram_, kG + 0x38)); } // frames fought this round
    bool match_over() const { return match_over_; }
    int match_result() const { return int(rd8(ram_, kG + 0x2C)); } // 1 A won, 2 B won, 3 tie-break
    const std::vector<Slot>& slots() const { return slots_; }

    // The §6 animation of a slot at its current frame: scale and alpha (0x80 = opaque).
    // Returns false once the slot is spent (8 zoom-in + hold + 8 fade-out frames).
    static bool slot_anim(const Slot&, float& scale, int& alpha);

    // The round code's outside callee stand-in (public: the hook trampoline is a free function).
    u32 hook(u32 addr, const u32* args, u32 n);

    static constexpr u32 kF0 = 0x400000; // the two fighters, stride 0xF20 (round_action walks it)

private:
    void queue(std::string text, int x, int y, int colour, int font, int hold, float start);
    std::string cstr(u32 addr) const;
    void mini_printf(u32 dst, u32 fmt, const u32* args, u32 n);

    Bytes ram_;
    std::vector<Slot> slots_;
    std::string stackbuf_; // the intro's text buffer (fight::kRoundStackBuffer)
    bool match_over_ = false;
    int frame_ = 0;
    bool seeded_ = false;
    bool live_ = false;
    std::vector<TextRun> text_runs_;

    static constexpr u32 kG = 0x2A8BF8, kState = 0x357830, kPending = 0x357834, kTimer = 0x356064;
};

} // namespace t4r
