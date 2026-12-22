// The drawing: the routines that build the frame's display list (docs/specs/draw_pass.md), the original against the port
// from a RAM image (T4R_FIGHT_STATE), whole RAM and so the packets' ring compared. T4R_DRAW_OUT=<file> writes the original's
// RAM with the list closed by an END tag, for t4r_gsreplay.

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gs/gs.h"
#include "state_run.h"
#include "vu1.h"

namespace t4r::diff {

namespace {

constexpr u32 kFrom = 0x1000D000, kList = 0x1000A0;

// VU0's programs, uploaded by the chain at 0x3094F0 (0x18D4E8 sends it at the start of the pass).
struct Vu0 {
    gs::Gs none{1};
    Vu1Interp vu{none};
    explicit Vu0(ByteSpan ram) {
        for (u32 tag = 0x3094F0; (rd32(ram, tag) >> 28 & 7) == 1; tag += 16 + 16 * rd16(ram, tag))
            vu.feed(ram.data() + tag + 8, 8 + 16 * rd16(ram, tag));
    }
    void run(Ee& e, u32 pc) {
        for (u32 r = 0; r < 32; r++)
            for (u32 c = 0; c < 4; c++)
                vu.vf[r][c] = e.vf[r][c];
        for (u32 r = 0; r < 16; r++)
            vu.vi[r] = e.vi[r];
        for (u32 c = 0; c < 4; c++)
            vu.acc[c] = e.vacc[c];
        vu.q = e.vq, vu.i = e.vi_reg, vu.clip = e.vclip;
        vu.run(pc);
        for (u32 r = 1; r < 32; r++)
            for (u32 c = 0; c < 4; c++)
                e.vf[r][c] = vu.vf[r][c];
        for (u32 r = 1; r < 16; r++)
            e.vi[r] = vu.vi[r];
        for (u32 c = 0; c < 4; c++)
            e.vacc[c] = vu.acc[c];
        e.vq = vu.q, e.vclip = vu.clip;
    }
};

// The scratchpad's words and the channel's registers as they stand when the frame starts to draw.
void drawing_state(Ee& ee) {
    ee.dma = true;
    std::memset(ee.host_ptr(Ee::kScratchBase, 0x4000), 0, 0x4000);
    ee.w8(0x7000002F, 19);
    ee.w32(0x70000030, 0x7FFF);
    ee.w32(0x70000034, 0x10009000);
    ee.w32(0x10009030, 0x100000);
    ee.w32(kFrom, 0);
    ee.w32(kFrom + 0x10, kList);
}

struct PassEnd {};

} // namespace

DIFF_TEST(draw_trial, "the frame's drawing by the original alone, from the main loop; T4R_DRAW_OUT=<file>") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    Ee& ee = ctx.ee;
    ee.reset();
    ee.clear_hle();
    ee.clear_probes();
    ee.syscall_nop = true;
    std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
    drawing_state(ee);
    Vu0 vu0(state);
    ee.vu0_micro = [&](Ee& e, u32 pc) { vu0.run(e, pc); };
    for (u32 a : {0x29A660u, 0x229B60u, 0x286E60u, 0x22A0E8u, 0x2323A0u, 0x22A128u, 0x286EA8u, 0x22A140u})
        ee.hle(a, [](Ee& e) { e.set_v0(0); }, "wait");
    static constexpr u32 kSteps[] = {0x196A68, 0x196A78, 0x196A80, 0x196B00, 0x196B08, 0x196B10, 0x196B5C, 0x196B64, 0x196BB8, 0x196BC0, 0x196BC8,
                                     0x196BD0, 0x196BE8, 0x196BF0, 0x196BF8, 0x196C10, 0x196C18, 0x196C20, 0x196C38};
    std::string steps;
    u32 was = 0, at = 0;
    for (u32 a : kSteps)
        ee.probe(a, [&, a](Ee& e) {
            const u32 now = e.r32(kFrom + 0x10);
            if (at)
                steps += " " + hex32(at).substr(4) + "=" + std::to_string((now - was) / 16);
            was = now, at = a;
            if (a == 0x196C38)
                throw PassEnd{};
        });
    ee.call_stack.clear();
    try {
        ee.call(0x1969F8, {}, 400'000'000);
    } catch (const PassEnd&) {
    } catch (const EeTrap& x) {
        steps += std::string(" trap: ") + x.what() + " in";
        for (u32 a : ee.call_stack)
            steps += " " + hex32(a);
    }
    ctx.note("qwords by step:" + steps);
    const u32 end = ee.r32(kFrom + 0x10);
    ctx.note("list ends at " + hex32(end));
    ee.w64(end, 0x70000000);
    ee.w64(end + 8, 0);
    if (const char* to = std::getenv("T4R_DRAW_OUT"))
        if (FILE* f = std::fopen(to, "wb")) {
            std::fwrite(ee.host_ptr(0, Ee::kRamSize), 1, Ee::kRamSize, f);
            std::fclose(f);
        }
    ctx.sample();
    ee.clear_hle();
    ee.clear_probes();
    ee.dma = false;
    ee.vu0_micro = nullptr;
}

} // namespace t4r::diff
