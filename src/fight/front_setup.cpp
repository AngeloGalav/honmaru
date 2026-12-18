// The front end's setup after a load (J8.5), ported from docs/specs/loader.md §5.

#include "fight/front_setup.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "fight/frame.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.size() ? f.begin() : nullptr, u32(f.size()));
    }
};

} // namespace

// ---- the layout record ------------------------------------------------------------------------------

void layout_build_camera(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (rd32(ram, 0x357374) == 0) {
        const u32 t = out(0x297C20, {}, {rd32(ram, 0x355A74)}); // tanf
        wr32(ram, 0x357374, 1);
        wr32(ram, 0x357AE0, ee::div(0x43A00000, t)); // 320 / tan
    }
    out(0x235810, {0x1CE5060}, {rd32(ram, 0x357AE0)});
    wr32(ram, sp, rd32(ram, 0x355A78)); // the ninth float goes on the stack
    out(0x1D5EE0, {0x1CE50A0},
        {rd32(ram, 0x357AE0), 0x3F800000, rd32(ram, 0x355A7C), 0x45000000, 0x45000000, 0, rd32(ram, 0x355A80),
         0x43480000});
}

void layout_object_build(std::span<u8> ram, StepCall call, u32 obj, u32 L, u32 tim2) {
    const Out out{ram, call};
    wr16(ram, obj + 0x52, 1);
    const s32 parent = s32(rd32(ram, obj + 8));
    wr32(ram, obj + 0x5C, 0x3F800000);
    wr16(ram, obj + 0x50, 0);
    wr32(ram, obj + 8, parent < 0 ? 0 : rd32(ram, L + 0x30 + 4 * u32(parent)));
    s32 n = s32(rd32(ram, obj + 0xC));
    u32 g = obj + 0x60;
    while (n > 0) {
        const u32 d = rd32(ram, g + 8);
        s32 k = s32(rd32(ram, g + 0xC));
        u32 p = g + 0x10;
        wr32(ram, g + 4, p);
        wr32(ram, g + 8, g + d);
        for (; k > 0; k--, p += 0x10) {
            const u32 pic = rd32(ram, p + 4);
            wr32(ram, p + 8, rd32(ram, L + 0x2C) + (rd32(ram, p) << 5) + 0x10);
            wr32(ram, p + 0xC, out(0x1EE2D0, {tim2, pic}));
        }
        n--;
        s32 m = s32(rd32(ram, g));
        u32 a = rd32(ram, g + 8);
        for (; m > 0; m--)
            a += (rd32(ram, a + 4) << 4) + 0x30;
        g = a;
    }
}

void layout_relocate(std::span<u8> ram, StepCall call, u32 L, u32 tim2) {
    const Out out{ram, call};
    u32 n = rd32(ram, L + 0x28);
    if (n != 0) {
        u32 i = 0;
        do {
            wr32(ram, L + 0x30 + 4 * i, L + rd32(ram, L + 0x30 + 4 * i));
            i++;
            n = rd32(ram, L + 0x28);
        } while (i < n);
    }
    wr32(ram, L + 0x2C, L + rd32(ram, L + 0x2C));
    u32 at = L + 0x30;
    for (s32 k = s32(n); k > 0; k--, at += 4)
        out(0x236EE8, {rd32(ram, at), L, tim2});
}

void layout_record_build(std::span<u8> ram, StepCall call, u32 S, u32 data) {
    const Out out{ram, call};
    const u32 tim2 = data + rd32(ram, data + 4), L = data + rd32(ram, data + 0xC);
    out(0x2480C8);
    for (s32 i = 0; i < s32(rd16(ram, tim2 + 6)); i++)
        out(0x1DCC00, {out(0x1EE2D0, {tim2, u32(i)})});
    const s16 id = s16(rd16(ram, S));
    out(0x235850, {L, tim2});
    switch (id) {
    case 0x4A:
        out(0x2623C8, {L});
        out(0x249E78, {L});
        break;
    case 99: out(0x27D830, {tim2, L}); break;
    case 100: out(0x273930, {tim2, L}); break;
    case 0x65: out(0x273FB0, {tim2, L}); break;
    case 0x66: out(0x274DA8, {tim2, L}); break;
    case 0x67: out(0x276658, {tim2, L}); break;
    case 0x68: out(0x275998, {tim2, L}); break;
    case 0x69: out(0x277620, {tim2, L}); break;
    case 0x6A: out(0x277F10, {tim2, L}); break;
    case 0x6B:
        out(0x26F468, {tim2, L});
        out(0x272908, {tim2, L});
        break;
    case 0x6C:
        out(0x27DF50, {tim2, L});
        out(0x26D3B0, {tim2, L});
        out(0x24E338, {L});
        out(0x262470, {L});
        break;
    case 0x6D: out(0x24D1E8, {L}); break;
    case 0x6F: wr32(ram, 0x357370, L); break;
    default: break;
    }
}

// Options page 6 (MEMORY CARD): its objects sorted into six lists by id (loader.md §5.2).
void options_page6_lists(std::span<u8> ram, u32 tim2, u32 L) {
    constexpr u32 kList = 0x1E34E00, kStride = 0x4F0;
    for (u32 k = 0; k < 6; k++)
        wr32(ram, kList + kStride * k + 0x28, 0);
    wr32(ram, 0x1E36B98, tim2);
    wr32(ram, 0x1E36B9C, L);
    u32 at = L + 0x30;
    for (s32 n = s32(rd32(ram, L + 0x28)); n != 0; n--, at += 4) {
        const u32 o = rd32(ram, at);
        const s32 id = s32(rd32(ram, o + 0x54));
        const u32 u = u32(id);
        s32 list = -1;
        if (id == 7 || id == 0x7E7 || u - 0x78 < 0xAE || u - 0x2774 < 0xE3 || u - 10000 < 4)
            list = 0;
        else if (id > 49999)
            list = 5;
        else if (id > 39999)
            list = 4;
        else if (id == 0x7535 || u - 0x1838 < 0x834)
            list = 3;
        else if (id == 0x4E25 || u - 0x1004 < 0x834)
            list = 2;
        else if (id == 5)
            list = 1;
        else if (u - 2000 < 0x834)
            list = id % 100 < 40 ? 0 : 1;
        if (list < 0)
            continue;
        const u32 B = kList + kStride * u32(list), c = rd32(ram, B + 0x28);
        if (c < 300) {
            wr32(ram, B + 0x30 + 4 * c, o);
            wr32(ram, B + 0x28, c + 1);
        }
    }
    u32 most = rd32(ram, kList + 0x28);
    for (u32 k = 1; k < 6; k++)
        if (most < rd32(ram, kList + kStride * k + 0x28))
            most = rd32(ram, kList + kStride * k + 0x28);
    wr32(ram, 0x357C80, most);
    wr32(ram, 0x3576CC, 0);
    wr32(ram, 0x3576D8, 0);
    wr32(ram, 0x3576E0, 0);
    wr32(ram, 0x3576E4, 0);
}

// ---- small setters --------------------------------------------------------------------------------

void set_35600c(std::span<u8> ram, u32 v) { wr32(ram, 0x35600C, v); }
void set_1ccafb6(std::span<u8> ram, u32 v) { ram[0x1CCAFB6] = u8(v); }
void clear_357724(std::span<u8> ram) { wr32(ram, 0x357724, 0); }

void clear_2d8790(std::span<u8> ram) {
    for (u32 o : {0u, 4u, 8u, 0xCu, 0x10u})
        wr32(ram, 0x2D8790 + o, 0);
    for (u32 o : {0x14u, 0x15u, 0x16u})
        ram[0x2D8790 + o] = 0;
}

void clear_1ce6610(std::span<u8> ram, StepCall call) {
    for (u32 o : {0u, 4u, 8u, 0xCu, 0x10u})
        wr32(ram, 0x1CE6610 + o, 0);
    for (u32 o : {0x14u, 0x15u, 0x16u})
        ram[0x1CE6610 + o] = 0;
    Out{ram, call}(0x251690);
}

// ---- the screens' requests --------------------------------------------------------------------------

void menu_request_layout(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x201AD0, {99, 0, 0, out(0x205CE8, {0x4C})});
}

void menu_block_reset(std::span<u8> ram, StepCall call) {
    const u32 b = Out{ram, call}(0x27FBB0);
    wr32(ram, b + 8, 1);
    wr32(ram, b, 0);
    wr32(ram, b + 0xC, 0);
}

void options_request_hub(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x201AD0, {100, 4, 4, out(0x205CE8, {0x4D})});
}

void options_request_pages(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 k = 0; k < 6; k++)
        out(0x201AD0, {0x65 + k, 5 + k, 5 + k, out(0x205CE8, {0x4E + k})});
}

bool options_pages_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 k = 0; k < 6; k++)
        if (out(0x201A88, {0x65 + k}) == 0)
            return false;
    return true;
}

} // namespace t4r::fight
