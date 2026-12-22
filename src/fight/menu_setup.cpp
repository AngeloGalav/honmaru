// The main menu's setup and background preloader (J8.5), ported from docs/specs/menus.md §2.2.

#include "fight/menu_setup.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kOne = 0x3F800000, k128 = 0x43000000;
constexpr u32 kSoundList = 0x356BD0;  // the menu's sound slots, ended by 0x7B
constexpr u32 kEntryTable = 0x30D4C8; // the program's 11 menu entries, 0x1C bytes each
constexpr u32 kEntrySize = 0x1C;
constexpr u32 kPanels = 0x1E36CE0;    // one 0xB0-byte panel per entry
constexpr u32 kTimers = 0x1E37470;    // 11 entrance timers
constexpr u32 kNotice = 0x1E374A0;    // the notice box: from, to, state
constexpr u32 kShown = 0x357724;      // what the menu shows: 1 first-boot list, 2 the menu, 3 the notice
constexpr u32 kVideoState = 0x35697C;
constexpr u32 kFade = 0x1CE6610;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

void fade_colour(std::span<u8> ram, u32 r, u32 g, u32 b) {
    ram[kFade + 0x14] = u8(r);
    ram[kFade + 0x15] = u8(g);
    ram[kFade + 0x16] = u8(b);
}

} // namespace

// ---- the preloader ------------------------------------------------------------------------------------

void preload_start(std::span<u8> ram, u32 list) { wr32(ram, 0x3564C0, list); }

u32 preload_advance(std::span<u8> ram, StepCall call, u32 list) {
    const Out out{ram, call};
    for (u32 check = rd32(ram, list); check && out(check); check = rd32(ram, list)) {
        const u32 request = rd32(ram, list + 4);
        list += 8;
        out(request);
    }
    return list;
}

void preload_frame(std::span<u8> ram, StepCall call) {
    wr32(ram, 0x3564C0, Out{ram, call}(0x1E0630, {rd32(ram, 0x3564C0)}));
}

void menu_request_sounds(std::span<u8> ram, StepCall call) { Out{ram, call}(0x202130, {kSoundList, 0, 3, 3}); }
u32 menu_sounds_loaded(std::span<u8> ram, StepCall call) { return Out{ram, call}(0x201F18, {kSoundList, 0}); }

void menu_release_sounds(std::span<u8> ram, StepCall call) {
    wr32(ram, 0x3579D0, 0);
    wr32(ram, 0x3579D4, 0);
    Out{ram, call}(0x202060, {kSoundList, 0});
}

void force_request_layout(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x1E2208) == 0)
        out(0x201AD0, {0x6B, 1, 1, out(0x205CE8, {0x54})});
}

u32 force_layout_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    return out(0x1E2208) == 0 ? out(0x201A88, {0x6B}) : 1;
}

void title_request(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x201AD0, {0x4C, 0, 0, out(0x205FC0, {0})});
    out(0x24F080);
    wr32(ram, 0x35689C, 0);
    wr32(ram, 0x3568A0, 0);
}

void front_release_layouts(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x215528, {0x4C});
    for (u32 slot = 99; slot <= 0x6B; slot++)
        out(0x215528, {slot});
    out(0x24F078);
    wr32(ram, 0x35689C, 0);
    wr32(ram, 0x3568A0, 0);
}

void video_request(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const s32 mode = s32(out(0x1978A0));
    if (mode == 6) {
        out(0x201AD0, {0x5E, 0, 0, out(0x205CE8, {0x8A})});
    } else if (mode == 1 || mode == 2 || mode == 5) {
        const u32 file = out(0x1EC558) ? 1 : 0; // everything unlocked: the other video
        out(0x201AD0, {0x5D, file, 0, out(0x205CE8, {0x77})});
    } else {
        return;
    }
    wr32(ram, kVideoState, 1);
}

u32 video_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const s32 mode = s32(out(0x1978A0));
    u32 slot = 0;
    if (mode == 6)
        slot = 0x5E;
    else if (mode == 1 || mode == 2 || mode == 5)
        slot = 0x5D;
    if (!slot || !out(0x201A88, {slot}))
        return 0;
    wr32(ram, kVideoState, 2);
    return 1;
}

// ---- the menu's state ---------------------------------------------------------------------------------

u32 menu_build_entries(std::span<u8> ram, StepCall call, u32 to) {
    u32 n = 0;
    for (u32 i = 0; i < 11; i++) {
        const u32 from = kEntryTable + kEntrySize * i;
        if (ram[from + 4] == 0xC && Out{ram, call}(0x1EC490) == 0)
            continue; // THEATER, not unlocked yet
        for (u32 o = 0; o < kEntrySize; o += 4)
            wr32(ram, to + kEntrySize * n + o, rd32(ram, from + o));
        n++;
    }
    return n;
}

void menu_panels_init(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 layout = rd32(ram, out(0x27FBB0) + 0x14);
    u32 entry = out(0x1E0A60, {sp});
    u32 panel = kPanels;
    for (s32 i = 0; i < s32(rd32(ram, sp)); i++, entry += kEntrySize, panel += 0xB0) {
        const u32 id = rd32(ram, entry + 0x18);
        wr32(ram, panel, 0);
        wr32(ram, panel + 4, 0);
        wr32(ram, panel + 8, id);
        wr32(ram, panel + 0xC, layout);
        wr32(ram, panel + 0x10, out(0x27FBC0, {layout, id}));
        for (u32 o : {0x80u, 0x90u, 0x94u, 0x98u, 0x9Cu})
            wr32(ram, panel + o, kOne);
        wr32(ram, panel + 0xA0, 0);
    }
}

void menu_timers_init(std::span<u8> ram) {
    for (u32 i = 0; i < 11; i++)
        wr32(ram, kTimers + 4 * i, 2 * i);
}

void menu_show_first_boot(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x24CDD8);
    out(0x197660, {0xF});
    out(0x27CE18);
    out(0x248750, {0xC, 0});
    wr32(ram, kShown, 1);
}

void menu_show_list(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 entries = out(0x1E0A60, {sp});
    out(0x24CDD8);
    out(0x197660, {0xF});
    out(0x27CE18);
    out(0x248750, {rd32(ram, entries + kEntrySize * out(0x1E0A90) + 8), 0});
    out(0x2481F8, {1});
    wr32(ram, kShown, 2);
}

void menu_show_notice(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x24CDD8);
    out(0x248750, {0x10, 0});
    out(0x197660, {0xF});
    wr32(ram, kShown, 3);
}

void menu_notice_open(std::span<u8> ram) {
    for (u32 o : {0x0u, 0x4u, 0x10u, 0x14u}) // both corners start at the middle (12.4 fixed point)
        wr32(ram, kNotice + o, 0x8000);
    wr32(ram, kNotice + 0x20, 0x6E00);
    wr32(ram, kNotice + 0x24, 0x7840);
    wr32(ram, kNotice + 0x30, 0x9200);
    wr32(ram, kNotice + 0x34, 0x8C40);
    wr32(ram, kNotice + 0x40, 0);
    wr32(ram, kNotice + 0x44, 0);
    wr32(ram, kNotice + 0x48, 0x10);
    wr32(ram, kNotice + 0x4C, 0);
}

void menu_notice_close(std::span<u8> ram) {
    wr32(ram, kNotice + 0x40, 2);
    wr32(ram, kNotice + 0x44, 0);
    wr32(ram, kNotice + 0x48, 0x10);
}

void first_boot_choose(std::span<u8> ram, StepCall call, u32 choice) {
    if (ram[0x36C2EE])
        return;
    const u32 c = u8(choice) > 4 ? 4 : u8(choice);
    Out{ram, call}(0x197B08, {c});
    ram[0x36C2B8] = u8(c);
    ram[0x36C2EE] = 1;
}

// ---- resets for the fight -----------------------------------------------------------------------------

void pose_timers_reset(std::span<u8> ram, StepCall call) {
    wr32(ram, 0x2AE63C, 0);
    Out{ram, call}(0x1AA9F0);
}

void fight_2af20c_reset(std::span<u8> ram) {
    wr32(ram, 0x2AF20C, 1);
    wr32(ram, 0x2AF250, 1);
    for (u32 a : {0x2AF210u, 0x2AF214u, 0x2AF218u, 0x2AF248u, 0x2AF24Cu})
        wr32(ram, a, 0);
}

void player_name_reset(std::span<u8> ram, StepCall call, u32 i, u32 full) {
    const u32 at = 0x1CE5D20 + 0x50 * i;
    wr32(ram, at, full ? 0 : rd32(ram, at + 4));
    for (u32 o : {0xCu, 0x10u, 0x14u})
        wr32(ram, at + o, 0);
    if (full)
        for (u32 o : {0x4u, 0x8u, 0x18u})
            wr32(ram, at + o, 0);
    Out{ram, call}(0x24CDD8);
}

void players_names_reset(std::span<u8> ram, StepCall call, u32 force) {
    const Out out{ram, call};
    if (force) {
        wr32(ram, 0x2AE630, 0);
        wr32(ram, 0x2AE62C, 0);
        out(0x24A690, {0, 1});
        out(0x24A690, {1, 1});
        return;
    }
    const auto file = [&](u32 i) { return rd16(ram, rd32(ram, 0x2A9420 + 4 * i) + 0x40); };
    for (u32 i = 0; i < 2; i++)
        if (rd16(ram, 0x2AE634 + 2 * i) != file(i)) {
            wr32(ram, 0x2AE62C + 4 * i, 0);
            out(0x24A690, {i, 1});
        }
    for (u32 i = 0; i < 2; i++)
        wr16(ram, 0x2AE634 + 2 * i, file(i));
}

// ---- the fade -------------------------------------------------------------------------------------------

void front_fade_hold(std::span<u8> ram, u32 level, u32 r, u32 g, u32 b) {
    if (ee::compare(level, 0) < 0)
        level = 0;
    if (ee::compare(k128, level) < 0)
        level = k128;
    wr32(ram, kFade, 1);
    wr32(ram, kFade + 4, level);
    wr32(ram, kFade + 8, 0);
    wr32(ram, kFade + 0xC, 0);
    wr32(ram, kFade + 0x10, 1);
    fade_colour(ram, r, g, b);
}

void front_fade_step(std::span<u8> ram, StepCall call) {
    if (rd32(ram, kFade) != 1)
        return;
    call(ram, 0x250AC0, nullptr, 0, nullptr, 0); // over the whole screen, at the level it has now
    u32 level = ee::add(rd32(ram, kFade + 4), rd32(ram, kFade + 8));
    if (ee::compare(level, 0) <= 0)
        level = 0;
    if (ee::compare(level, k128) >= 0)
        level = k128;
    wr32(ram, kFade + 4, level);
    const u32 n = rd32(ram, kFade + 0xC) + 1;
    wr32(ram, kFade + 0xC, n);
    if (s32(n) >= s32(rd32(ram, kFade + 0x10)))
        wr32(ram, kFade, 0);
}

void front_fade_in(std::span<u8> ram, u32 n, u32 r, u32 g, u32 b) {
    if (n == 0)
        return;
    wr32(ram, kFade, 1);
    wr32(ram, kFade + 4, k128);
    wr32(ram, kFade + 8, ee::neg(ee::div(k128, ee::from_int(s32(n)))));
    wr32(ram, kFade + 0xC, 0);
    wr32(ram, kFade + 0x10, n);
    fade_colour(ram, r, g, b);
}

} // namespace t4r::fight
