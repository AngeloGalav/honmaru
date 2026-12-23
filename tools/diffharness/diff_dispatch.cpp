// Consistency of the port table (core/fight/dispatch_table.cpp): sorted, unique, inside the program's
// text, frames a multiple of 8, and every entry found by find_port. The entries themselves are
// verified in place by the whole-frame test fight_frame_spine (diff_frame.cpp installs the table).

#include "harness.h"

#include "fight/dispatch.h"

namespace t4r::diff {

DIFF_TEST(fight_dispatch_table, "the port table of fight/dispatch.h is well formed") {
    constexpr u32 kTextBegin = 0x180080, kTextEnd = 0x2A85B8; // SLUS_203.28 (the harness banner)
    const auto t = fight::port_table();
    u32 prev = 0;
    for (const fight::Port& p : t) {
        ctx.check(p.addr > prev, "entry " + hex32(p.addr) + ": not sorted or duplicated");
        ctx.check(p.addr >= kTextBegin && p.addr < kTextEnd && p.addr % 4 == 0,
                  "entry " + hex32(p.addr) + ": not a text address");
        ctx.check(p.frame % 8 == 0, "entry " + hex32(p.addr) + ": frame not a multiple of 8");
        ctx.check(p.fn && p.name && *p.name, "entry " + hex32(p.addr) + ": no function or name");
        ctx.check(fight::find_port(p.addr) == &p, "entry " + hex32(p.addr) + ": find_port misses it");
        ctx.check((p.result == fight::Result::real) == fight::returns_float(p.addr),
                  "entry " + hex32(p.addr) + ": result kind disagrees with returns_float");
        prev = p.addr;
    }
    ctx.check(fight::find_port(0x180080) == nullptr, "find_port invents an entry");
    ctx.note(std::to_string(t.size()) + " ports in the table");
}

} // namespace t4r::diff
