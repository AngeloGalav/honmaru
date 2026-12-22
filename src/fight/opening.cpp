// The screens before the title (J8.5), ported from docs/specs/opening.md.

#include "fight/opening.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kFrames = 0x356008, kCount = 0x35689C;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    void state(u32 s) const { (*this)(0x197A18, {s}); }
    void run(std::initializer_list<u32> steps) const {
        for (u32 s : steps)
            (*this)(s);
    }
};

} // namespace

void opening_picture(std::span<u8> ram, StepCall call, u32 kind, u32 how, u32 x, u32 y, u32 z) {
    if (s32(rd32(ram, kCount)) >= 8 || kind >= 4)
        return;
    const u32 to = Out{ram, call}(0x205CE8, {0x76}) + 0x28 * rd32(ram, kCount);
    wr32(ram, kCount, rd32(ram, kCount) + 1);
    const u32 v[8] = {kind, how, x, y, z, 0x100, 0x100, 0x3F800000};
    for (u32 k = 0; k < 8; k++)
        wr32(ram, to + 4 * k, v[k]);
}

void opening_pictures_ready(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x24F0A0) == 0)
        return;
    const u32 space = out(0x205FC0, {0, 0x5100}); // the pictures' file unpacks there
    out(0x197CC8, {space, out(0x205CE8, {0x74})});
    const u32 a = out(0x205CE8, {0x74}), b = out(0x205CE8, {0x75});
    if (out(0x24F220, {a, b, 4}) != 0)
        return;
    wr32(ram, kCount, 0);
    wr32(ram, 0x3568A0, 0);
    out(0x24F090);
}

void logo_pictures(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 name = out(0x1EC558) == 0 ? 1 : 2;
    out(0x1F0198, {name, 1, 0x1480, 0x16E0, 0xFFFFFF0});
    out(0x1F0198, {3, 2, 0x1400, 0x1980, 0xFFFFFF0});
}

void start_prompt(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if ((out(0x1E9E20) & 0x30) == 0)
        return;
    const u32 one = out(0x221580, {0}) != ~0u, two = out(0x221580, {1}) != ~0u; // the pads that are there
    out(0x1E9C98, {one | two << 1, 0x30F3F8, 0x140, 0x13F, 6});
}

void logo_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto black_from = [&](u32 fade, u32 how) { // the ending comes back here out of black, the rest out of white
        const u32 c = out(0x1978C0) == 2 ? 0 : 0xFF;
        if (fade == 0x250D40)
            out(fade, {c, c, c}, {how});
        else
            out(fade, {how, c, c, c});
    };
    u32 add = 0;
    switch (out(0x197A28)) {
    case 0:
        out(0x22A030, {0});
        out(0x22A980, {0});
        out.run({0x1F0258, 0x1FE3C8, 0x1AAA40, 0x1AC580, 0x1BE528});
        black_from(0x250D40, 0x43000000);
        out(0x1E0688, {0x30D408});
        out.state(1);
        break;
    case 1:
        out(0x250D40, {0xFF, 0xFF, 0xFF}, {0x43000000});
        if (out(0x1F02A0) == 0 || out(0x1FE498) == 0)
            break;
        out.run({0x1F02C0, 0x1FE520});
        black_from(0x250CD8, 0x78);
        out.state(2);
        break;
    case 2:
        wr32(ram, kFrames, 0);
        out.state(3);
        [[fallthrough]];
    case 3:
        out.run({0x1E0690, 0x1FE668, 0x1E06C8});
        add = 1;
        if (s32(rd32(ram, kFrames)) >= 0x169) {
            out(0x250C78, {0x3C, 0, 0, 0});
            wr32(ram, kFrames, 0);
            out.state(4);
        }
        break;
    case 4:
        out.run({0x1E0690, 0x1FE668, 0x1E06C8});
        add = 1;
        if (s32(rd32(ram, kFrames)) > 0x3B) {
            out.run({0x1F0340, 0x213C78, 0x1FE5B8});
            out(0x1DD7F8, {1, 0}); // the demo
            return;
        }
        break;
    default: break;
    }
    wr32(ram, kFrames, rd32(ram, kFrames) + add);
    out(0x1E9DA8);
}

void notice_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto frames = [&] { return s32(rd32(ram, kFrames)); };
    switch (out(0x197A28)) {
    case 0:
        out(0x22A030, {0});
        out(0x22A980, {0});
        out(0x224C60, {1});
        out(0x1F0258);
        out(0x250D40, {0, 0, 0}, {0x43000000});
        out(0x1FEC88);
        out(0x1E0688, {0x30D640});
        out.state(1);
        break;
    case 1:
        out(0x250D40, {0, 0, 0}, {0x43000000});
        if (out(0x1F02A0) == 0)
            break;
        out(0x1F02C0);
        wr32(ram, kFrames, 0);
        out(0x250CD8, {60, 0, 0, 0});
        out.state(2);
        break;
    case 2:
        out.run({0x1E11D8, 0x1E0690});
        if (frames() >= 60) {
            wr32(ram, kFrames, 0);
            out.state(3);
        }
        wr32(ram, kFrames, u32(frames() + 1));
        break;
    case 3: {
        out.run({0x1E11D8, 0x1E0690});
        wr32(ram, kFrames, u32(frames() + 1));
        if (out(0x197C98) != 0 && out(0x229058) != 0) { // the memory card was asked for and is done
            out(0x229228);
            out(0x197CA8, {0});
        }
        const bool card = out(0x197C98) != 0;
        if (frames() < 180 || out(0x1E06B8) == 0 || (card && out(0x229058) == 0))
            break;
        wr32(ram, kFrames, 0);
        out(0x250C78, {0x3E, 0, 0, 0});
        out.state(4);
        break;
    }
    case 4:
        out.run({0x1E11D8, 0x1E0690});
        if (frames() < 60)
            wr32(ram, kFrames, u32(frames() + 1));
        else
            out(0x228580, {1, 0, 1, 0, 2, 0}); // the opening film
        break;
    default: break;
    }
}

} // namespace t4r::fight
