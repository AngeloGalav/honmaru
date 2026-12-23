// Differential tests for the game's side of the sound driver (docs/specs/sound.md §6.4, core/fight/sound_frame.cpp): from a
// fight's RAM with random voice lists, a random command buffer and a random reply. The call to the I/O processor is the
// only stub, the same on both sides: it answers from the command bytes it is given, so the bytes themselves are compared.

#include "state_run.h"

#include "fight/sound_frame.h"

namespace t4r::diff {

namespace {

constexpr u32 kBuffer = 0x1CCA040;

void stub_driver(Ee& ee) {
    ee.hle(fight::kRpcBusy, [](Ee& e) { e.set_v0(0); }, "rpc_busy");
    ee.hle(0x222788, [](Ee& e) { e.set_v0(0); }, "rpc_bind");
    ee.hle(0x280620, [](Ee& e) { e.set_v0(0); }, "cache_flush");
    ee.hle(fight::kRpcCall, [](Ee& e) {
        u32 h = 0x811C9DC5 ^ e.g32(5);
        const u32 from = e.g32(7), bytes = e.g32(8), to = e.g32(9), room = e.g32(10);
        for (u32 k = 0; k < bytes && (k == 0 || e.r8(from + k - 1) != 0xF0 || e.g32(5) != 0x100); k++)
            h = (h ^ e.r8(from + k)) * 0x01000193;
        for (u32 k = 0; k < room; k += 4)
            e.w32(to + k, h = h * 0x9E3779B1 + k);
        e.set_v0(0);
    }, "rpc_call");
}

void random_lists(std::span<u8> ram, Rng& r) {
    const u32 on = u32(r.range(0, 12)), vol = u32(r.range(0, 12)), off = u32(r.range(0, 12));
    for (u32 k = 0; k < 72; k++)
        wr32(ram, 0x1CCA4A8 + 4 * k, k % 6 == 0 ? u32(r.range(0, 35)) : k % 6 == 4 ? u32(r.range(0, 1)) : r.u32_());
    for (u32 k = 0; k < 24; k++)
        wr32(ram, 0x1CCA5C8 + 4 * k, r.u32_() & r.u32_() & 0xFFFFFF);
    for (u32 k = 0; k < 36; k++)
        wr32(ram, 0x1CCA628 + 4 * k, k % 3 == 0 ? u32(r.range(0, 35)) : r.u32_());
    for (u32 at = 0x1CCA8B8; at < 0x1CCA8C8; at += 4)
        wr32(ram, at, r.u32_() & 0xFFFFFF);
    wr32(ram, 0x1CCA8D4, on);
    wr32(ram, 0x1CCA8D8, off);
    wr32(ram, 0x1CCA8DC, vol);
    wr32(ram, 0x1CCA8EC, r.chance(0.5));
    const u32 said = u32(r.range(0, 0x20));
    for (u32 k = 0; k < said; k++)
        ram[kBuffer + k] = u8(r.range(0, 0xEF));
    wr32(ram, 0x357A00, kBuffer + said);
    wr32(ram, 0x357A04, said);
}

} // namespace

DIFF_TEST(sound_frame_steps, "0x222958, 0x223820, 0x223B08 and the command writers vs t4r::fight (sound_frame.cpp)") {
    const auto with = [&](u32 addr, std::function<std::vector<u32>(Rng&)> args, int runs = 20) { // (each run copies all of RAM)
        run_state(ctx, addr, runs, [&ctx, args](std::span<u8> ram, Rng& r) {
            stub_driver(ctx.ee);
            random_lists(ram, r);
            return args(r);
        });
    };
    const auto none = [](Rng&) { return std::vector<u32>{}; };
    const auto words = [](u32 n) {
        return [n](Rng& r) {
            std::vector<u32> a;
            for (u32 k = 0; k < n; k++)
                a.push_back(r.u32_());
            return a;
        };
    };
    const auto core = [](Rng& r) { return std::vector<u32>{u32(r.range(0, 1)), r.u32_()}; };
    const auto index = [](Rng& r) { return std::vector<u32>{u32(r.range(0, 3)), r.u32_()}; };
    with(0x223820, none, 150);
    with(0x222958, none, 100);
    with(0x222AD0, none);
    with(0x223B08, none);
    with(0x223540, words(5));
    with(0x223640, words(3));
    with(0x2236F8, words(2));
    with(0x2235F0, core);
    with(0x2236A8, core);
    with(0x223EA0, words(2));
    with(0x2153F8, words(2));
    with(0x225198, words(1));
    with(0x224FD0, index);
    with(0x228EA0, index);
    for (u32 addr : {0x2286D0u, 0x2286E0u, 0x222950u})
        with(addr, none);
    ctx.ee.clear_hle();
}

} // namespace t4r::diff
