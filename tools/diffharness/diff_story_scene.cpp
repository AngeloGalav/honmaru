// Differential tests for Story mode's scenes, mode 4's states 25-28 (docs/specs/fight_states.md §5). Run on
// story_intro_law, whose scene is loaded; the texts then come from its file.

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 G = 0x2A8BF8, S = 0x2D6C18;

u32 slot(u32 n) { return 0x2C1148 + 0x54 * n; }

void scene(std::span<u8> ram, Rng& r) { // any moment of a scene
    const u32 story = u32(r.range(0, 22));
    ram[0x357881] = u8(story);
    ram[G + 0x1A] = u8(r.range(0, 1));
    wr32(ram, 0x357D38, r.chance(0.8) ? 4 : 13); // the fight mode, or the Theater
    for (u32 n : {0x60u, 0x61u, 0x62u, 0x77u})
        wr32(ram, slot(n) + 0x1C, r.chance(0.8) ? 3 : u32(r.range(0, 4)));
    wr32(ram, S + 0xB0, 0x329708 + 16 * u32(r.range(0, 3)));
    const auto pick = [&](std::initializer_list<int> v) { return u32(v.begin()[r.range(0, int(v.size()) - 1)]); };
    wr32(ram, S + 0xC0, u32(r.range(0, 4)));
    wr32(ram, S + 0xC4, u32(r.range(-1, 3)));
    if (s32(rd32(ram, S + 0xC4)) < 0 && rd32(ram, S + 0xC0) != 0)
        wr32(ram, S + 0xC4, 0);
    wr32(ram, S + 0xC8, u32(r.range(-1, 4)));
    wr32(ram, S + 0xCC, u32(r.range(0, 3)));
    wr32(ram, S + 0xD0, r.chance(0.5) ? pick({-1, 0, 1, 19, 20, 150, 151, 301, 599, 600}) : u32(r.range(0, 700)));
    wr32(ram, S + 0xD4, pick({0, 150, 600}));
    wr32(ram, S + 0xD8, pick({-1, 0, 1, 2, 3, 60}));
    wr32(ram, S + 0xDC, u32(r.range(0, 3)));
    wr32(ram, S + 0xE0, r.chance(0.5) ? rd32(ram, S + 0xDC) : u32(r.range(0, 3)));
    wr32(ram, S + 0xE4, pick({-1, 0, 1, 2, 30}));
    wr32(ram, S + 0xE8, s32(rd32(ram, S + 0xC4)) < 0 ? 1 : u32(r.range(0, 1))); // dark until the first picture
    if (s32(rd32(ram, S + 0xC4)) < 0)
        wr32(ram, S + 0xDC, 3), wr32(ram, S + 0xE0, 3);
    if (r.chance(0.3))
        wr32(ram, S + 0xEC, 0);
    wr32(ram, S + 0xF0, ee::from_host(float(r.uniform(0.0, 1.2))));
    wr32(ram, S + 0xF4, ee::from_host(float(r.uniform(-0.1, 0.1))));
    wr32(ram, 0x357AE4, ee::from_host(float(r.uniform(0, 130))));
    wr32(ram, 0x1CCA8F0, r.chance(0.5) ? 0x2000 : 0); // the voice is over
    for (u32 at : {0x356020u, 0x356024u, 0x356028u, 0x35602Cu, 0x356050u, 0x356054u, S + 0xB4, S + 0xB8})
        wr32(ram, at, r.chance(0.6) ? 0 : r.chance(0.6) ? 0x20 : 0x800);
}

// Only a capture with a scene's texts loaded (slot 0x62, kind 0x3E) can run these.
bool has_scene(DiffContext& ctx) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return false;
    const bool loaded = rd32(state, slot(0x62) + 0x1C) == 3 && rd16(state, slot(0x62) + 2) == 0x3E;
    if (!loaded)
        ctx.note("skipped: no story scene in this capture");
    return loaded;
}

void run(DiffContext& ctx, u32 addr, int iters, u32 arg) {
    run_state(ctx, addr, iters, [arg](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        scene(ram, r);
        return {arg};
    });
}

} // namespace

DIFF_TEST(scene_states, "mode 4's states 25-27 (0x249B50, 0x249C50, 0x249D10): a story scene's files vs t4r::fight") {
    if (!has_scene(ctx))
        return;
    for (u32 addr : {0x249B50u, 0x249C50u, 0x249D10u})
        run(ctx, addr, 60, G);
    run_state(ctx, 0x224C60, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        for (u32 i = 0; i < 36; i++)
            wr16(ram, 0x1CCA6B8 + 12 * i, u16(r.chance(0.5) ? 0 : r.range(0, 4)));
        wr32(ram, 0x1CCA8D8, u32(r.range(9, 13)));
        return {u32(r.range(0, 1))};
    });
}

DIFF_TEST(scene_play, "mode 4's state 28 (0x249940): a frame of a story scene, any moment vs t4r::fight") {
    if (!has_scene(ctx))
        return;
    run(ctx, 0x249940, 400, G);
}

DIFF_TEST(scene_parts, "a story scene's steps, fade, time lines and subtitles (0x249480 and below) vs t4r::fight") {
    if (!has_scene(ctx))
        return;
    for (u32 addr : {0x249260u, 0x2490A8u, 0x249150u, 0x2493B0u, 0x2493F8u, 0x248CD0u, 0x248EC0u, 0x248F20u, 0x248DE0u,
                     0x248C98u, 0x248D88u})
        run_state(ctx, addr, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            scene(ram, r);
            if (s32(rd32(ram, S + 0xC4)) < 0)
                wr32(ram, S + 0xC4, 0);
            for (u32 k = 0; k < 4 && r.chance(0.4); k++) { // some rows go blank
                const u32 row = rd32(ram, S + 0x30 + 8 * u32(r.range(0, 11)));
                for (u32 i = 0; i < 3; i++)
                    ram[row + 0x18 + i] = i == 2 || r.chance(0.3) ? 0 : ' ';
            }
            return {S};
        });
}

DIFF_TEST(scene_text, "0x249808: a scene's texts laid out from their file vs t4r::fight") {
    if (!has_scene(ctx))
        return;
    run_state(ctx, 0x249808, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        for (u32 k = 0; k < 8; k++)
            wr32(ram, S + 8 + 4 * k, r.u32_());
        const u32 area = 0x1B3D6C0 + 12 * 3; // the area the pages go in, now and then too small
        wr32(ram, area + 8, rd32(ram, area + 4) + (r.chance(0.8) ? 0x100000 : u32(r.range(0, 0x2000))));
        return {rd32(ram, slot(0x62) + 0x34)};
    });
}

DIFF_TEST(scene_text_places, "0x234CA8, 0x234B20: a page of text broken into rows and placed in its box, every alignment vs t4r::fight") {
    const u32 kText = 0x1EF0000, kPlace = 0x1EF1000, kRows = 0x1EF2000, kPage = 0x1EF1100, kCursor = 0x1EF1200;
    const auto words = [=](std::span<u8> ram, Rng& r) {
        u32 at = kText;
        std::vector<u8> ends; // the bytes that end a word, a row, a page or the text
        for (u32 b = 1; b < 0x20; b++) {
            ram[kText] = u8(b);
            const u32 a[1] = {kText};
            if (const s32 c = s32(fight::dispatch(ram, 0x2349D8, a, 1).v0); c > 0 && c < 4)
                ends.push_back(u8(b));
        }
        const int n = int(r.range(1, 30));
        for (int i = 0; i < n; i++) {
            const int len = r.chance(0.05) ? 60 : int(r.range(1, 9));
            for (int k = 0; k < len; k++)
                ram[at++] = u8(r.range(0x41, 0x7A));
            ram[at++] = r.chance(0.8) ? 3 : ends[size_t(r.range(0, int(ends.size()) - 1))]; // 3 ends a word
        }
        ram[at] = 0;
        ram[at + 1] = 0;
        const s32 box[7] = {s32(r.range(0, 100)), s32(r.range(0, 300)), s32(r.range(60, 600)), s32(r.range(0, 200)),
                            s32(r.range(0, 4)), s32(r.range(0, 4)), s32(r.range(-3, 9))};
        for (u32 k = 0; k < 7; k++)
            wr32(ram, kPlace + 4 * k, u32(box[k]));
        wr32(ram, kCursor, kRows);
        for (u32 k = 0; k < 0x2000; k += 4)
            wr32(ram, kRows + k, 0);
    };
    run_state(ctx, 0x234CA8, 300, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        words(ram, r);
        return {kPage, kText, kPlace, u32(r.range(6, 8)), kCursor};
    });
    run_state(ctx, 0x234B20, 100, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        words(ram, r);
        return {kRows, kText, u32(r.range(6, 8)), u32(r.range(20, 400))};
    });
}

DIFF_TEST(pad_icons, "0x1DC3A8: the pad-button icons' pictures from their file vs t4r::fight") {
    run_state(ctx, 0x1DC3A8, 12, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 data = rd32(ram, slot(0x3F) + 0x34);
        const int bad = int(r.range(0, 3));
        const u32 tim = data + rd32(ram, data + 4);
        if (bad == 1)
            ram[tim] = 0;
        if (bad == 2)
            wr16(ram, tim + 6, 4);
        for (u32 k = 0; k < 0x230 * 5; k += 4)
            wr32(ram, 0x36B550 + k, r.u32_());
        wr32(ram, 0x356264, 0);
        return {bad == 3 ? 0 : data};
    });
}

DIFF_TEST(pad_icons_packets, "0x1DC508: the packets that send the pad-button icons' pictures vs t4r::fight") {
    run_state(ctx, 0x1DC508, 12, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x356264, rd32(ram, 0x36B550 + 0x20C) != 0 && r.range(0, 5) != 0); // the image's own pictures
        for (u32 set = 0; set < 5; set++)
            for (u32 k = 0; k < 0x204; k += 4)
                wr32(ram, 0x36B550 + 0x230 * set + k, 0);
        return {u32(r.range(0, 0x3FFF - 0x200))};
    });
}

// What it draws isn't compared (the port draws icons as they come): its callees do nothing here.
DIFF_TEST(icons_empty, "0x1DCA28: the icon sets start again after their drawing vs t4r::fight (its drawing left out)") {
    Ee* ee = &ctx.ee;
    run_state(ctx, 0x1DCA28, 300, [ee](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        for (u32 callee : {0x2320E0u, 0x1801F8u, 0x180368u, 0x180470u, 0x1803B0u, 0x1D6EB0u, 0x1D6F80u, 0x1D6F10u, 0x1D6E50u, 0x1D6FF0u, 0x1D9410u, 0x1D7060u, 0x1D6DF8u})
            ee->hle(callee, [](Ee&) {}, "drawing");
        wr32(ram, 0x356268, r.range(0, 5) != 0);
        const u32 parts = u32(r.range(0, 14)); // clips since the last frame
        for (u32 set = 0x36B550; set < 0x36B550 + 5 * 0x230; set += 0x230) {
            const u32 cells = 0x1000000 + 0x10 * u32(r.range(0, 0xFFF));
            wr32(ram, set + 0x20C, 0x1100000), wr32(ram, set + 0x204, cells);
            wr32(ram, set + 0x208, cells + 0x50 * (r.chance(0.3) ? 0 : u32(r.range(1, 40))));
            for (u32 k = 0; k < 16; k++)
                ram[set + 0x210 + k] = u8(r.range(0, 9));
            wr32(ram, set + 0x220, set + 0x210 + parts);
        }
        return {};
    });
}

} // namespace t4r::diff
