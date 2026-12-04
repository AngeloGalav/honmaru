// TEMPORARY VU0 probe - delete after use.
#include "harness.h"

#include "base/ee_float.h"

namespace t4r::diff {

DIFF_TEST(tmp_vu0_compose, "fn_1D5C60 step probe") {
    ctx.iterations = 1;
    ctx.ee.reset();
    ctx.ee.call(0x001D68C0, {Arg::ptr(0x1000), Arg::fbits(t4r::ee::from_host(0.5f))});
    for (u32 a = 0x001D5C60; a <= 0x001D5CCC; a += 4) {
        ctx.ee.add_probe(a, [](Ee& e) {
            std::fprintf(stderr, "@%08X vf28=(%08X,%08X,%08X,%08X) vf29=(%08X,%08X,%08X,%08X)\n",
                         e.cur_pc, e.vf[28][0], e.vf[28][1], e.vf[28][2], e.vf[28][3],
                         e.vf[29][0], e.vf[29][1], e.vf[29][2], e.vf[29][3]);
        });
    }
    for (u32 a = 0x001D5C90; a <= 0x001D5CB0; a += 4) {
        ctx.ee.add_probe(a, [](Ee& e) {
            std::fprintf(stderr, "@%08X acc=(%08X,%08X,%08X,%08X) vf4=(%08X,%08X,%08X,%08X)\n",
                         e.cur_pc, e.vacc[0], e.vacc[1], e.vacc[2], e.vacc[3], e.vf[4][0],
                         e.vf[4][1], e.vf[4][2], e.vf[4][3]);
        });
    }
    ctx.ee.call(0x001D5C60,
                {Arg::ptr(0x2000), Arg::ptr(0x1000), Arg::fbits(t4r::ee::from_host(0.5f))});
}

} // namespace t4r::diff
