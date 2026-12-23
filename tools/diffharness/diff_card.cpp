// The memory card (docs/specs/saves.md §4, §7): whole jobs, a frame at a time, by the original's own driver and job
// runner against the port's, each with a card of its own on the PC (core/save/memory_card.h) in the place of the
// console's library; then each state from made-up statuses, and the driver on made-up answers of the library.

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <unistd.h>

#include "fight/card.h"
#include "fight/dispatch.h"
#include "common/files.h"
#include "save/memory_card.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

using namespace fight;

constexpr u32 kCompareEnd = 0x1F00000, kReent = 0x3048A8, kReentEnd = 0x304B94;
constexpr u32 kLibrary[] = {kMcInit, kMcOpen, kMcMkdir, kMcClose, kMcRead, kMcWrite, kMcSync, kMcGetInfo, kMcGetDir, kMcChdir, kMcFormat, kMcDelete, kMcUnformat, kLocalClock};
using Library = std::function<u32(std::span<u8>, u32, const u32*)>;

Ee* s_ee = nullptr;
const Library* s_library = nullptr;
std::string s_missing;

fight::Ret outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    if (std::find(std::begin(kLibrary), std::end(kLibrary), addr) != std::end(kLibrary))
        return fight::Ret{(*s_library)(ram, addr, a)};
    if (s_missing.find(hex32(addr)) == std::string::npos)
        s_missing += " " + hex32(addr);
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    const CallResult r = s_ee->call_nested(addr, args, sp);
    return fight::Ret{r.v0.lo, r.f0, false};
}

// Both sides of one call from `state`; the original's RAM is left in `state`.
void both(DiffContext& ctx, std::vector<u8>& state, u32 addr, const std::vector<u32>& a, const Library& theirs, const Library& ours, const std::string& what, bool result = true) {
    Ee& ee = ctx.ee;
    std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
    ee.reset();
    ee.clear_hle();
    ee.clear_probes();
    ee.syscall_nop = true;
    s_ee = &ee;
    std::memset(state.data() + kCompareEnd, 0, state.size() - kCompareEnd);
    std::memcpy(ram.data(), state.data(), state.size());
    for (u32 fn : kLibrary)
        ee.hle(fn, [&, fn](Ee& e) {
            u32 args[6];
            for (u32 i = 0; i < 6; i++)
                args[i] = e.g32(4 + i);
            e.set_v0(u64(s64(s32(theirs(ram, fn, args)))));
        }, "card_library");
    std::vector<Arg> args;
    for (u32 v : a)
        args.push_back(Arg::integer(s64(s32(v))));
    const u32 want = u32(ee.call(addr, args, 400'000'000).v0.lo);
    std::vector<u8> orig(ram.begin(), ram.end());
    std::memcpy(ram.data(), state.data(), state.size());
    ee.clear_hle();
    s_library = &ours;
    fight::dispatch_set_outside(outside);
    fight::dispatch_set_sp(Ee::kStackTop);
    const u32 got = u32(fight::dispatch(ram, addr, a.data(), u32(a.size())).v0);
    ctx.sample();
    if (result)
        ctx.expect_eq(u64(want), u64(got), [&] { return what + " v0"; });
    u32 bad = 0;
    for (u32 x = 0; x < kCompareEnd && bad < 6; x += 4)
        if (const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x); o != p && !(x >= kReent && x < kReentEnd)) {
            ++bad;
            ctx.expect_eq(u64(o), u64(p), [&] { return what + " ram @" + hex32(x); });
        }
    state.swap(orig);
}

struct Folder {
    std::filesystem::path at;
    explicit Folder(const char* name) : at(std::filesystem::temp_directory_path() / ("t4r_card_" + std::to_string(getpid()) + name)) { std::filesystem::create_directories(at); }
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(at, ec);
    }
};

Library of(MemoryCard& card) {
    return [&card](std::span<u8> ram, u32 addr, const u32* a) { return card.call(ram, addr, a).value_or(0); };
}

std::vector<std::pair<std::string, Bytes>> files(const std::filesystem::path& root) {
    std::vector<std::pair<std::string, Bytes>> all;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
        Bytes b;
        if (e.is_regular_file()) {
            std::ifstream in(e.path(), std::ios::binary);
            b.assign(std::istreambuf_iterator<char>(in), {});
        }
        all.push_back({std::filesystem::relative(e.path(), root).string(), b});
    }
    std::sort(all.begin(), all.end());
    return all;
}

} // namespace

DIFF_TEST(card_sessions, "fn_002315F8 and fn_0022E040: saves, loads, replays listed and deleted, by the original and by the port, a frame at a time (menu capture)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    Folder theirs("a"), ours("b");
    FolderSaves their_files(theirs.at), our_files(ours.at);
    MemoryCard one(their_files, 1'000'000'000), two(our_files, 1'000'000'000);
    const Library a = of(one), b = of(two);
    std::string story;
    const Bytes lists(state.begin() + 0x1D40E80, state.begin() + 0x1D40E8C); // the display lists, begun again each frame
    const auto call = [&](u32 addr, std::vector<u32> args, const std::string& what, bool result = true) { both(ctx, state, addr, args, a, b, what, result); };
    call(0x22ED20, {}, "reset", false);
    state[kCardJob] = 0;
    const u32 buffer = rd32(ByteSpan(state), 0x1B213C0 + 4 * 0x71), names = 0x1B34EC0, count = 0x1B34CE4;
    // A job from its start to its end; `answers` says what the box is told: YES (left, then a button) or NO.
    const auto run = [&](const char* name, u32 addr, std::vector<u32> args, bool yes) {
        call(addr, args, name);
        int frame = 0;
        for (; frame < 700 && state[kCardJob] != 0; frame++) {
            const bool press = frame % 40 == 39;
            wr32(std::span<u8>(state), 0x356020, press ? 0x20 : yes ? 0x8000 : 0x2000);
            wr32(std::span<u8>(state), 0x356028, press ? 0x20 : 0);
            wr32(std::span<u8>(state), 0x1CD07A0, 0x1CD07A8);
            std::copy(lists.begin(), lists.end(), state.begin() + 0x1D40E80);
            const std::string at = std::string(name) + " frame " + std::to_string(frame) + " state " + hex32(state[kCardJob]).substr(6);
            call(0x2315F8, {}, at + " jobs", false);
            call(0x22E040, {}, at + " driver", false);
        }
        story += std::string(" ") + name + "=" + std::to_string(state[kCardJob + 2]) + "/" + std::to_string(frame);
        ctx.check(state[kCardJob] == 0, std::string(name) + ": the job doesn't end");
        ctx.check(files(theirs.at) == files(ours.at), std::string(name) + ": the two cards differ");
    };
    run("load_none", 0x231C18, {}, true);
    run("boot_none", 0x231B70, {}, true);
    run("save_no", 0x231BC0, {}, false);
    run("save_new", 0x231BC0, {}, true);
    run("save_over", 0x231BC0, {}, true);
    const Bytes before(state.begin() + 0x36C2B8, state.begin() + 0x36C340);
    state[0x36C2E3] ^= 1;
    run("load", 0x231C18, {}, true);
    ctx.check(std::equal(before.begin(), before.end(), state.begin() + 0x36C2B8), "the options come back");
    run("boot", 0x231B70, {}, true);
    run("replays_none", 0x231EB0, {count, names, 0x200, 0}, true);
    for (u32 i = 0; i < 2; i++) { // two replays, with their marks
        for (u32 k = 0; k < 0x2000; k++)
            state[buffer + k] = u8(k * 7 + i);
        const u32 mark = 0x1B34A40;
        const u8 values[5] = {u8(i), 2, u8(3 + i), u8(1 + i), 9};
        std::copy_n(values, 5, state.begin() + mark + 0x10);
        run("replay_save", 0x231D08, {buffer, 0x2000, mark, 0}, true);
    }
    run("replays_two", 0x231EB0, {count, names, 0x200, 0}, true);
    ctx.check(rd32(ByteSpan(state), count) == 2, "two replays listed");
    run("replay_load", 0x231DE0, {buffer, 0x76F64, names + 0x20, 0}, true);
    ctx.check(state[buffer + 9] == 63 || state[buffer + 9] == 64, "the replay's bytes come back");
    run("delete_no", 0x231E48, {names + 0x20, 0x400, names + 0x20, 0}, false);
    run("delete", 0x231E48, {names + 0x20, 0x400, names + 0x20, 0}, true);
    run("replays_one", 0x231EB0, {count, names, 0x200, 0}, true);
    run("load_gone", 0x231DE0, {buffer, 0x76F64, names + 0x360, 0}, true);
    run("combo_save", 0x232018 - 0x70, {buffer, 0x54F0, 5, 0, 0}, true);
    run("combo_load", 0x232018, {buffer, 0x54F0, 5, 0, 0}, true);
    ctx.note("result/frames:" + story);
    ctx.note("called without a port:" + s_missing);
    for (const auto& [name, bytes] : files(ours.at))
        ctx.note(name + " " + std::to_string(bytes.size()));
}

DIFF_TEST(card_states, "the 89 states of the card's jobs (table 0x31F768) on made-up statuses vs t4r::fight::card_job_state (menu capture)") {
    std::vector<u8> base;
    if (!load_fight_state(ctx, base))
        return;
    const Library none = [](std::span<u8>, u32, const u32*) { return 0u; };
    Rng& r = ctx.rng;
    for (u32 state = 0; state < 0x59; state++)
        for (u32 it = 0; it < 14; it++) {
            std::vector<u8> st = base;
            std::span<u8> ram(st);
            constexpr u32 j = kCardJob;
            std::fill_n(ram.begin() + j, 0x190, u8(0));
            wr32(ram, 0x1CD07A0, 0x1CD07A8);
            const auto word = [&](u32 at, u32 v) { wr32(ram, at, v); };
            ram[j] = u8(state), ram[j + 2] = 0, ram[j + 3] = 1;
            word(j + 0xC, u32(r.range(1, 0x58)));
            ram[j + 0x10] = u8(r.range(0, 1)), ram[j + 0x14] = 0x11, ram[j + 0x15] = 3;
            const u32 bit = r.chance(0.35) ? 0 : 1u << r.range(0, 14);
            word(j + 4, bit | (r.chance(0.2) ? 0x8000 : 0) | (r.chance(0.2) ? 0x1000 : 0));
            word(j + 8, r.chance(0.4) ? 0 : r.chance(0.5) ? 0x808 : 1u << r.range(0, 11));
            word(j + 0x18, u32(r.range(0, 2)));
            word(j + 0xE4, u32(r.range(0, 0x20000)));
            word(j + 0xE8, 0x1B34EC0), word(j + 0xEC, 0x1B34CE4), word(j + 0xF0, 0x200);
            std::strcpy(reinterpret_cast<char*>(ram.data() + j + 0xF4), "BASLUS-20328");
            word(j + 0x188, r.chance(0.5) ? 0x20 : 0), word(j + 0x18C, r.chance(0.5) ? 0x8000 : 0x2000);
            fight::dispatch_set_outside(nullptr);
            hook_call_f(ram, 0x22EDC0, std::initializer_list<u32>{j + 0x190, 200}.begin(), 2, nullptr, 0);
            word(j + 0x1A4, r.chance(0.75) ? 0 : 5), word(j + 0x1A0, u32(r.range(0, 1)));
            word(kCardDriver + 0x84, r.chance(0.8) ? 0 : 1), word(kCardDriver + 0xC, r.chance(0.9) ? 0 : 1);
            word(kCardRequest + 0x2C, u32(r.range(0, 3)));
            for (u32 i = 0; i < 3; i++) { // what the card listed
                const u32 at = 0x1B34EC0 + 0x40 * i;
                for (u32 k = 0; k < 0x20; k++)
                    ram[at + k] = u8(r.range(0, 59));
                std::strcpy(reinterpret_cast<char*>(ram.data() + at + 0x20), r.chance(0.7) ? "BASLUS-20328A!bC9)x~" : r.chance(0.5) ? "BASLUS-20328Tekken-4" : "BESLES-50878");
            }
            both(ctx, st, rd32(ByteSpan(base), 0x31F768 + 4 * state), {j}, none, none, "state " + hex32(state).substr(6) + " iter " + std::to_string(it));
        }
}

DIFF_TEST(card_driver, "fn_0022E040 on made-up answers of the card's library vs t4r::fight::card_driver_step (menu capture)") {
    std::vector<u8> base;
    if (!load_fight_state(ctx, base))
        return;
    Rng& r = ctx.rng;
    for (u32 it = 0; it < 600; it++) {
        std::vector<u8> st = base;
        std::span<u8> ram(st);
        const auto d = [&](u32 k, u32 v) { wr32(ram, kCardDriver + k, v); };
        const auto q = [&](u32 k, u32 v) { wr32(ram, kCardRequest + k, v); };
        constexpr u32 kText = 0x1B34A40, kList = 0x1B34EC0;
        std::fill_n(ram.begin() + kCardDriver, 0xB0, u8(0));
        const u32 state = it % 31;
        d(0xC, state), d(0x10, u32(r.range(1, 30)));
        for (u32 k : {0x50u, 0x58u, 0x5Cu, 0x60u, 0x68u, 0x6Cu, 0x70u, 0x74u, 0x78u, 0x84u, 0x88u, 0x8Cu})
            d(k, r.chance(0.3));
        d(0x64, r.chance(0.5) ? 0 : 1u << r.range(0, 11));
        d(0x48, u32(r.range(1, 3))), d(0x4C, u32(r.range(0, 300))), d(0x20, 0x100), d(0x7C, u32(r.range(0, 1)));
        static constexpr u32 kWhat[] = {1, 2, 3, 5, 6, 0xB, 0xC, 0xD, 0xF, 0x10, 0x11};
        d(8, r.chance(0.3) ? 0 : kWhat[r.range(0, 10)]);
        d(0x14, kText), d(0x18, kText), d(0x1C, kList), d(0x24, 1), d(0x2C, kList), d(0x34, u32(r.range(0, 5)));
        std::strcpy(reinterpret_cast<char*>(ram.data() + kText), "BASLUS-20328Tekken-4");
        q(0, u32(r.range(0, 2))), q(4, kText), q(8, kText), q(0xC, 0x31F3A0), q(0x10, 0x10), q(0x14, kList), q(0x18, 0x100), q(0x1C, u32(r.range(0, 300)));
        q(0x24, kList), q(0x28, 0x200), q(0x30, 0), q(0x34, 0x3C4), q(0x38, 0x31F230), q(0x3C, 1), q(0x40, 0x3C90), q(0x44, 0x31F240);
        static const char* const kNames[] = {".", "..", "icon.sys", "system.ico", "BASLUS-20328Tekken-4"};
        for (u32 i = 0; i < 5; i++) {
            const u32 at = kList + 0x40 * i;
            for (u32 k = 0; k < 0x10; k++)
                ram[at + k] = u8(r.chance(0.7) ? k : r.range(0, 9));
            wr32(ram, at + 0x10, r.chance(0.6) ? 0x100 : u32(r.range(0, 0x200)));
            std::strcpy(reinterpret_cast<char*>(ram.data() + at + 0x20), r.chance(0.9) ? kNames[i] : "other");
        }
        static constexpr s32 kEnds[] = {0, 0, 0, 0x100, 5, -1, -2, -3, -4, -5, -6, -7, -8, -10};
        const u32 sync = r.chance(0.1) ? 0 : 1, end = u32(kEnds[r.range(0, 13)]), refuse = r.chance(0.1) ? ~0u : 0;
        const Library answers = [=](std::span<u8> to, u32 addr, const u32* a) {
            if (addr == kMcSync && sync == 1)
                wr32(to, a[2], end);
            return addr == kMcSync ? sync : refuse;
        };
        both(ctx, st, 0x22E040, {}, answers, answers, "state " + std::to_string(state) + " iter " + std::to_string(it), false);
    }
}

DIFF_TEST(card_playback, "fn_0019C028, fn_0019BCA8, fn_0019B068, fn_001AC4A0: a replay's inputs and breakables played back (fight capture)") {
    std::vector<u8> base;
    if (!load_fight_state(ctx, base))
        return;
    Rng& r = ctx.rng;
    const Library none = [](std::span<u8>, u32, const u32*) { return 0u; };
    constexpr u32 kList = 0x1B34EC0, kInputs = 0x1B34A40, kRound = 0x1B34B00, kEventList = 0x1B34C00, kThings = 0x1B35400, kEach = 0x1B35500, kTo = 0x1B35900;
    for (u32 it = 0; it < 200; it++) {
        std::vector<u8> st = base;
        std::span<u8> ram(st);
        const std::string what = " iter " + std::to_string(it);
        const u32 fighter = rd32(ram, 0x2A9420 + 4 * u32(r.range(0, 1)));
        for (u32 who = 0; who < 2; who++) {
            const u32 at = kInputs + 0x10 * who;
            wr32(ram, rd32(ram, 0x2A9420 + 4 * who) + 0xD80, at);
            wr32(ram, at, u32(r.range(0, 3))), wr32(ram, at + 4, u32(r.range(0, 8))), wr32(ram, at + 8, 9), wr32(ram, at + 0xC, kList + 0x100 * who);
        }
        for (u32 k = 0; k < 0x200; k++)
            ram[kList + k] = u8(k % 4 == 2 ? r.range(0, 4) : r.range(0, 255));
        for (u32 k = 0x273; k < 0x277; k++)
            ram[fighter + k] = u8(r.range(0, 255));
        wr32(ram, 0x2AE618, r.chance(0.5)), wr32(ram, 0x35601C, r.chance(0.3) ? u32(r.range(28, 32)) : 100), wr32(ram, 0x2AC860, r.chance(0.2));
        for (u32 frame = 0; frame < 4; frame++)
            both(ctx, st, 0x19C028, {fighter}, none, none, "input" + what);
        ram = st;
        wr32(ram, 0x3577C0, kRound), wr16(ram, kRound + 4, u16(r.range(0, 0xFFFF)));
        const u32 events = u32(r.range(0, 5)), things = u32(r.range(0, 5));
        wr32(ram, kRound + 0x68, events), wr32(ram, kRound + 0x6C, kEventList);
        wr32(ram, 0x1B33B08, r.chance(0.9) ? kThings : 0), wr32(ram, kThings + 0x50, things), wr32(ram, kThings + 0x54, kEach);
        for (u32 k = 0; k < 5; k++) {
            wr32(ram, kEventList + 8 * k, u32(r.range(0, 4))), wr32(ram, kEventList + 8 * k + 4, u32(r.range(0, 1000)));
            wr32(ram, kEach + 0x70 * k + 0x60, u32(r.range(0, 4))), wr32(ram, kEach + 0x70 * k + 0x6C, kTo + 0x20 * k);
        }
        wr32(ram, 0x2A8BF8, r.chance(0.2) ? 7 : 1), wr32(ram, 0x2AC864, r.chance(0.8));
        both(ctx, st, 0x19BCA8, {}, none, none, "round" + what, false);
        both(ctx, st, 0x19BC88, {}, none, none, "seed" + what, false);
        ram = st;
        wr32(ram, 0x3577B8, u32(r.range(0, 100)));
        both(ctx, st, 0x19B068, {}, none, none, "ring" + what, false);
        ram = st;
        wr32(ram, 0x2AF1F8, r.chance(0.3)), wr32(ram, 0x2A8BF8, r.chance(0.7) ? 7 : 1), wr16(ram, 0x2AF228, u16(r.range(1, 3)));
        both(ctx, st, 0x1AC4A0, {}, none, none, "final" + what);
    }
    if (!s_missing.empty())
        ctx.note("called without a port:" + s_missing);
}

DIFF_TEST(card_boot, "fn_00229C38 in each sub-state, and what it asks: the start, up to the notice (fight capture)") {
    std::vector<u8> base;
    if (!load_fight_state(ctx, base))
        return;
    Rng& r = ctx.rng;
    const Library none = [](std::span<u8>, u32, const u32*) { return 0u; };
    for (u32 it = 0; it < 40; it++) {
        std::vector<u8> st = base;
        std::span<u8> ram(st);
        const u32 state = it % 4;
        fight::dispatch(ram, 0x197A18, &state, 1);
        ram[kCardJob] = u8(r.chance(0.3) ? r.range(1, 30) : 0);
        ram[0x36EFA0] = u8(r.chance(0.3) ? 6 : 0);
        ram[0x1CCAFB5] = u8(r.range(0, 1));
        const std::string what = " state " + std::to_string(state) + " iter " + std::to_string(it);
        both(ctx, st, 0x229C38, {}, none, none, "boot" + what, false);
        both(ctx, st, 0x1EDC10, {}, none, none, "asked" + what);
        wr32(std::span<u8>(st), 0x3577F0, u32(r.range(0, 3)));
        both(ctx, st, 0x1AA0C0, {}, none, none, "kind" + what);
    }
    if (!s_missing.empty())
        ctx.note("called without a port:" + s_missing);
}

} // namespace t4r::diff
