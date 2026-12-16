#include "scene/fight_state.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <map>
#include <utility>
#include <vector>

#include "disc/elf.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "fight/input.h"
#include "fight/round.h"

namespace t4r {

namespace {

// Program-table addresses the round code asks its outside callees about (modes.md §4.2, hud.md §6).
constexpr u32 kFiles = 0x30E100;        // 112 x 0x1C: {u16 c, u16 costume, u32 name index, ...}
constexpr u32 kShortNames = 0x31A5C8;   // 25 name string pointers
constexpr u32 kTimerTable = 0x2B8920;   // round-time config -> frames (0x1DDE30)
constexpr u32 kResultTable = 0x30B998;  // 12-byte rows {char *text, ?, voice} (hud.md §6)
constexpr u32 kResultLines = 0x356104;  // set by 0x1BB840: line count, then the text-set code
constexpr u32 kResultText = 0x361000;   // the formatted result line(s), second at +0x20
constexpr u32 kPlayerFile = 0x3578A0;   // int[2] per-player character file (modes.md §4.2)
constexpr u32 kSubRequest = 0x357D48;
constexpr u32 kPadEdge = 0x356028, kPadOn = 0x357D84;
constexpr u32 kEndAllowed = 0x357D8C;
constexpr u32 kMaxHealth = 10813440; // ko_match1 fact: a full health bar

FightState* s_self = nullptr;

u32 trampoline(std::span<u8> ram, u32 addr, const u32* args, u32 n) {
    (void)ram;
    return s_self->hook(addr, args, n);
}

// The frame spine's hooks carry the calling spine address too (frame.h); the interpreter call
// the engine makes does not care which spine routine asked.
u32 frame_trampoline(std::span<u8> ram, u32 from, u32 addr, const u32* args, u32 n) {
    (void)from;
    return trampoline(ram, addr, args, n);
}

// T4R_LIVE_DISPATCH=1 (J8.1.3, in progress): the spine's calls go through the port dispatcher
// (fight/dispatch.h): the ported routines run, everything else falls to the stand-ins above.
// T4R_OUTSIDE_LOG=1 (developer aid): count the live frame's calls that reach no port, printed at exit
// by address, most called first: the order in which the live fight needs its missing ports.
struct OutsideLog {
    std::map<u32, u64> calls;
    ~OutsideLog() {
        if (calls.empty())
            return;
        std::vector<std::pair<u64, u32>> v;
        for (const auto& [a, c] : calls)
            v.push_back({c, a});
        std::sort(v.rbegin(), v.rend());
        std::fprintf(stderr, "outside calls (no port): %zu routines\n", v.size());
        for (const auto& [c, a] : v)
            std::fprintf(stderr, "  %06X %llu\n", a, (unsigned long long)c);
    }
};
OutsideLog* s_outside_log = nullptr;

fight::Ret live_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32*, u32, u32) {
    if (s_outside_log)
        s_outside_log->calls[addr]++;
    return fight::Ret{trampoline(ram, addr, a, n), 0, false};
}
constexpr u32 kStackTop = 0x01FFFF00; // the EE's, as in the interpreter

} // namespace

bool FightState::init(const ElfImage& elf, const Options& opt, std::string& err) {
    // The image reaches past the memory-card byte at 0x1CD58C1, which round_match_end reads.
    ram_.assign(0x2000000, 0); // all of EE RAM: the dispatcher's stack sits at its top
    for (const ElfImage::Seg& s : elf.segments()) {
        if (s.vaddr < 0x8000 || u64(s.vaddr) + s.size > ram_.size())
            continue;
        ByteSpan sp = elf.at(s.vaddr, s.size);
        if (sp.size() == s.size)
            std::memcpy(ram_.data() + s.vaddr, sp.data(), s.size);
    }

    if (std::getenv("T4R_OUTSIDE_LOG")) {
        static OutsideLog log;
        s_outside_log = &log;
    }
    // T4R_FIGHT_SEED=<ee.bin> (developer aid until D18's fighter init lands): start from a capture's
    // whole EE RAM (the user's own save state, read at run time) instead of the synthetic fighters.
    if (const char* seed = std::getenv("T4R_FIGHT_SEED")) {
        std::FILE* fp = std::fopen(seed, "rb");
        const size_t got = fp ? std::fread(ram_.data(), 1, ram_.size(), fp) : 0;
        if (fp)
            std::fclose(fp);
        if (got != ram_.size()) {
            err = std::string("T4R_FIGHT_SEED: cannot read a 32 MiB EE RAM image from ") + seed;
            return false;
        }
        s_self = this;
        seeded_ = true;
        return true;
    }

    // The two fighters, contiguous at the 0xF20 stride round_action walks. Fields per round_flow.md §1.
    for (int i = 0; i < 2; i++) {
        const u32 f = kF0 + 0xF20 * u32(i);
        const u32 file = opt.file[i];
        wr16(ram_, f + 0x3C, u16(i));                              // side
        wr16(ram_, f + 0x3E, u16(i));                              // pad port
        wr16(ram_, f + 0x42, rd16(ram_, kFiles + 0x1C * file));    // character id
        wr8(ram_, f + 0x19D, u8(i));                               // P0 pad, P1 CPU
        wr32(ram_, f + 0x6BC, kMaxHealth);
        wr32(ram_, f + 0x6C0, kMaxHealth);
        wr32(ram_, f + 0x6C4, kMaxHealth);
        wr16(ram_, f + 0x6C8, 100);
    }
    wr32(ram_, 0x2A9420, kF0);
    wr32(ram_, 0x2A9424, kF0 + 0xF20);
    wr32(ram_, 0x3560E0, 0); // no extra roster (team members)
    // The move-done test (s16)f+0x94 + 1 >= u8 *(f+0xC0 + 0x1C): the fighters' move record is the null
    // pointer, so this byte decides whether a synthetic fighter's "move" is ever done. 0xFF = never;
    // the entrances advance on the Start edges the engine feeds instead.
    ram_[0x1C] = 0xFF;

    // Mode and game kind: mode 4 (fight), sub-mode 13 (live), kind 0 (arcade).
    wr32(ram_, 0x357D38, 4);
    wr32(ram_, 0x357D44, 13);
    wr8(ram_, kG + 0x27, 1); // one human player (round_flow.md §1)
    wr8(ram_, kG + 0x29, 0); // on side A
    wr32(ram_, kG + 0x30, 1); // first stage of the mode
    wr32(ram_, kPlayerFile, opt.file[0]);
    wr32(ram_, kPlayerFile + 4, opt.file[1]);

    // Round globals (round_flow.md §1): a fresh match, round states 0.
    wr32(ram_, 0x357D70, u32(opt.timer_config));
    wr32(ram_, 0x357D74, 2); // rounds to win
    wr32(ram_, 0x357D78, 3); // round limit
    wr32(ram_, kEndAllowed, 1);
    wr32(ram_, kPadOn, 1); // port 0 enabled
    wr32(ram_, kTimer, 3600);
    s_self = this;
    fight::round_start(ram_, fight::RoundHooks{trampoline}); // sets the intro flags (state stays 0)
    return true;
}

void FightState::tick(uint32_t raw0, uint32_t raw1) {
    ++frame_;
    const s32 st = state();
    const s32 sf = state_frames();
    // The engine stands in for the walk-in and victory moves the fight core would play: Start edges
    // carry the entrances (states 1/2) and the between-round wait (0xB) along, and the match-end
    // state (0xA) gets its "victory move finished" (+0x272) once the result text has shown.
    // Real fighters (seeded) play their own walk-ins and victory moves: no stand-in edges.
    uint32_t force = 0;
    if (!seeded_ && ((st == 0 && frame_ == 2) || st == 1 || st == 2 || (st == 0xB && sf >= 0x82)))
        force = 0x800; // the Start bit in the game's raw layout (input.md)
    if (!seeded_ && st == 0xA && sf >= 0x82 + 30)
        for (int i = 0; i < 2; i++)
            wr8(ram_, fighter(i) + 0x272, 1);
    // The per-frame pad pump (fn 0x197800): raw/edge/pulse/on/mapped globals from the raw words.
    fight::input_frame(ram_, raw0, raw1);
    if (force) { // the synthetic entrance edges, on top of the real ones (edge semantics as before)
        wr32(ram_, kPadEdge, rd32(ram_, kPadEdge) | force);
        wr32(ram_, kPadEdge + 4, rd32(ram_, kPadEdge + 4) | force);
    }

    s_self = this;
    static const bool live = std::getenv("T4R_LIVE_DISPATCH") != nullptr;
    text_runs_.clear();
    live_ = live && seeded_;
    if (live && seeded_) {
        // The whole frame spine (fn 0x19AA48, frame_spine.md) every frame, as sub-mode 13 runs it:
        // it ticks the round state machine itself (0x19A3E8 -> 0x1BE1D0).
        fight::dispatch_set_outside(live_outside);
        fight::dispatch_set_sp(kStackTop);
        fight::fight_frame(ram_, fight::FrameHooks{fight::hook_call_from});
    } else {
        fight::round_tick(ram_, fight::RoundHooks{trampoline});
        // Stand-in fighters: the spine runs only in the live round, after the round tick above.
        if (state() == 5) {
            if (live) {
                fight::dispatch_set_outside(live_outside);
                fight::dispatch_set_sp(kStackTop);
                fight::fight_frame(ram_, fight::FrameHooks{fight::hook_call_from});
            } else {
                fight::fight_frame(ram_, fight::FrameHooks{frame_trampoline});
            }
        }
    }
    if (getenv("T4R_FIGHT_DEBUG")) {
        float x0, x1, z0, z1; // the fighters' world x / z (f+0x14 / +0x1C): proof that input moves them
        std::memcpy(&x0, &ram_[fighter(0) + 0x14], 4);
        std::memcpy(&x1, &ram_[fighter(1) + 0x14], 4);
        std::memcpy(&z0, &ram_[fighter(0) + 0x1C], 4);
        std::memcpy(&z1, &ram_[fighter(1) + 0x1C], 4);
        std::fprintf(stderr,
                     "f%d st=%d sf=%d sub=%d t=%d hp %d/%d pip %d/%d x %.1f/%.1f z %.1f/%.1f mp=%x in=%x "
                     "ctl=%d cpu=%d\n",
                     frame_, int(state()), int(state_frames()), int(rd32(ram_, kSubRequest)),
                     int(timer()), hp(0), hp(1), wins(0), wins(1), x0, x1, z0, z1, rd32(ram_, 0x356040),
                     rd32(ram_, fighter(0) + 0x6D4), rd32(ram_, fighter(0) + 0x6D0), ram_[fighter(0) + 0x19D]);
    }

    // The sub-mode handshake (the header comment).
    const u32 sub = rd32(ram_, kSubRequest);
    if (sub == 0x16 || sub == 0xC) {
        wr32(ram_, kSubRequest, 0);
        fight::round_start(ram_, fight::RoundHooks{trampoline});
        wr32(ram_, kPending, 1);
    } else if (sub == 0x14) {
        wr32(ram_, kSubRequest, 0);
        match_over_ = true;
    }
    if ((st == 0x1D || st == 0x1E) &&
        fight::round_match_over(ram_, rd32(ram_, 0x2A9420), rd32(ram_, 0x2A9424)))
        match_over_ = true;

    // Announcement slots (hud.md §6): cleared while the round is not running, stepped once per frame.
    if (!rd32(ram_, kEndAllowed))
        slots_.clear();
    for (Slot& s : slots_)
        s.frame++;
    slots_.erase(std::remove_if(slots_.begin(), slots_.end(),
                                [](const Slot& s) {
                                    float sc;
                                    int al;
                                    return !slot_anim(s, sc, al);
                                }),
                 slots_.end());
}

bool FightState::slot_anim(const Slot& s, float& scale, int& alpha) {
    scale = 1.0f;
    alpha = 128;
    if (s.frame < 8) { // zoom from the start scale to 1.0
        scale = s.start + (1.0f - s.start) * float(s.frame + 1) / 8.0f;
        return true;
    }
    if (s.frame < 8 + s.hold)
        return true;
    const int k = s.frame - 8 - s.hold; // zoom to the start scale, alpha -1/8 per frame
    if (k >= 8)
        return false;
    scale = 1.0f + (s.start - 1.0f) * float(k + 1) / 8.0f;
    alpha = int((1.0f - 0.125f * float(k + 1)) * 128);
    return true;
}

std::string FightState::cstr(u32 addr) const {
    std::string out;
    if (addr == fight::kRoundStackBuffer)
        return stackbuf_;
    for (u32 i = 0; i < 0x100 && addr + i < ram_.size() && ram_[addr + i]; i++)
        out += char(ram_[addr + i]);
    return out;
}

void FightState::mini_printf(u32 dst, u32 fmt, const u32* args, u32 n) {
    std::string out;
    const std::string f = cstr(fmt);
    u32 ai = 0;
    for (size_t i = 0; i < f.size(); i++) {
        if (f[i] != '%' || i + 1 >= f.size()) {
            out += f[i];
            continue;
        }
        const char c = f[++i];
        if (c == '%')
            out += '%';
        else if (c == 'd' && ai < n)
            out += std::to_string(s32(args[ai++]));
        else if (c == 's' && ai < n)
            out += cstr(args[ai++]);
        else if (c == 'c' && ai < n)
            out += char(args[ai++]);
        else if (c >= 'A' && c <= 'Z') // %F %C %H %V text-format codes: not carried over
            ;
        else {
            out += '%';
            out += c;
        }
    }
    if (dst == fight::kRoundStackBuffer) {
        stackbuf_ = out;
        return;
    }
    for (size_t i = 0; i < out.size() && dst + i < ram_.size(); i++)
        ram_[dst + i] = u8(out[i]);
    if (dst < ram_.size())
        ram_[std::min<u64>(dst + out.size(), ram_.size() - 1)] = 0;
}

void FightState::queue(std::string text, int x, int y, int colour, int font, int hold, float start) {
    if (text.empty())
        return;
    slots_.push_back({std::move(text), x, y, colour, font, hold, start, 0});
}

u32 FightState::hook(u32 addr, const u32* args, u32 n) {
    auto arg = [&](u32 i) { return i < n ? args[i] : 0u; };
    switch (addr) {
    case 0x2A2A00: // sprintf(dst, fmt, ...) into RAM or the intro's stack buffer
        mini_printf(arg(0), arg(1), args + 2, n >= 2 ? n - 2 : 0);
        return 0;
    case 0x22B6A0: { // the printer's tail: terminate, draw and rewind the text queue (text.md §3.1)
        constexpr u32 kQueue = 0x1CD07A0;
        const u32 end = rd32(ram_, kQueue);
        u32 r = kQueue + 8;
        while (r < end && r + 12 <= ram_.size()) {
            const u32 size = rd16(ram_, r);
            if (size == 0)
                break;
            TextRun t;
            t.x = s16(rd16(ram_, r + 2)), t.y = s16(rd16(ram_, r + 4));
            t.font = ram_[r + 8], t.colour = ram_[r + 9], t.alpha = ram_[r + 10];
            t.text = cstr(r + 11);
            text_runs_.push_back(std::move(t));
            r += 2 * size;
        }
        if (end + 2 <= ram_.size())
            wr16(ram_, end, 0);
        wr32(ram_, kQueue, kQueue + 8);
        return kQueue + 8;
    }
    case 0x1EFD20: { // the announcement queue: (x, y, colour, font, string, hold, scale)
        float scale;
        const u32 bits = arg(6);
        std::memcpy(&scale, &bits, 4);
        queue(cstr(arg(4)), s32(arg(0)), s32(arg(1)), s32(arg(2)), s32(arg(3)), s32(arg(5)), scale);
        return 0;
    }
    case 0x1BB7B0: { // the round-result announcement (hud.md §6)
        const u32 code = fight::round_result_code(ram_);
        const u32 str = rd32(ram_, kResultTable + 12 * code);
        const std::string text = cstr(str);
        const int colour = code == 1 ? 14 : 7; // TIME UP is the pale one
        queue(text, (640 - 52 * int(text.size())) / 2, 194, colour, 3, 60, 2.0f);
        return 0;
    }
    case 0x1BB9F0: { // the result text (YOU WIN / YOU LOSE / DRAW / name + WINS)
        const u32 lines = rd32(ram_, kResultLines + 4); // the text-set code at 0x356108
        const int colour = lines == 0xD ? 13 : (lines == 6 ? 6 : 5);
        const std::string l1 = cstr(kResultText), l2 = cstr(kResultText + 0x20);
        if (!l2.empty()) {
            queue(l1, (640 - 52 * int(l1.size())) / 2, 164, colour, 3, 120, 1.25f);
            queue(l2, (640 - 52 * int(l2.size())) / 2, 224, colour, 3, 120, 1.25f);
        } else {
            queue(l1, (640 - 52 * int(l1.size())) / 2, 194, colour, 3, 120, 1.25f);
        }
        return 0;
    }
    case 0x1E2E80: // character file -> short name string
        return rd32(ram_, kShortNames + 4 * rd16(ram_, kFiles + 0x1C * arg(0) + 4));
    case 0x1E2FF8: // character file -> character id (the plate index, hud.md §3.4)
        return rd16(ram_, kFiles + 0x1C * arg(0));
    case 0x1DDE30: // round-time config -> frames
        return rd32(ram_, kTimerTable + 4 * std::min<u32>(arg(0), 4));
    case 0x1E5070: // per-player character file
        return rd32(ram_, kPlayerFile + 4 * arg(0));
    case 0x1F0F50: // the HUD pip flag (round_flow.md §5.2)
        wr32(ram_, 0x392E70 + 0x1C * (arg(0) & 1) + 0xC, 1);
        return 0;
    case 0x2684F0: // *ptr = value (the round object's event word)
        if (arg(0) + 4 <= ram_.size())
            wr32(ram_, arg(0), arg(1));
        return 0;
    case 0x1A8F70:
        return (rd32(ram_, 0x3580A0) | rd32(ram_, 0x3580AC)) ? 1u : 0u;
    case 0x1978A0:
        return rd32(ram_, 0x357D38);
    default:
        return 0; // sound, camera, effects, sub-mode noise
    }
}

} // namespace t4r
