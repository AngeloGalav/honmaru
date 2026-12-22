#include "fight/pause_page.h"

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kOne = 0x3F800000;
constexpr u32 kPage = 0x1E346B0, kList = kPage + 4;
constexpr u32 kLine = kPage + 0xE, kLast = kPage + 0xF, kMoved = kPage + 0xD, kSaid = kPage + 0x10;
constexpr u32 kPlain = kPage + 0x24, kKeys = kPage + 0x28, kOpening = kPage + 0x30, kMenu = kPage + 0x3C;
constexpr u32 kFrame = 0x1E34700, kPanel = 0x1E34740; // the slide's matrices
constexpr u32 kReady = 0x357670, kAnswer = 0x357674, kAsking = 0x357678, kSlide = 0x357690, kHelp = 0x35765C;
constexpr u32 kParts = 0x2E1470, kRows = 0x2E1588, kKeyIds = 0x32D328, kNames = 0x32D2F0, kRumble = 0x357650;
constexpr u32 kKeyAsk = 0x357680, kKeyNo = 0x357688, kPicked = 0x357C18, kBefore = 0x357C20, kChanged = 0x357C28;
constexpr u32 kBright = 0x2E15C0, kDim = 0x2E15D0, kMark = 0x2E15E0, kOn = 0x2E15F0, kOff = 0x2E1600, kRed = 0x2E1610,
              kRedOff = 0x2E1620, kWhite = 0x2E1630, kGrey = 0x2E1640, kGone = 0x2E1650;
constexpr u32 kHeld = 0x356020, kEdges = 0x356028, kRepeats = 0x356030;

struct Page {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 list() const { return rd32(ram, kList); }
    u32 find(u32 id) const { return (*this)(0x2358F8, {list(), id}); }
    void show(u32 id, u32 on) const { wr16(ram, find(id) + 0x52, u16(on)); }
    void colour(u32 id, u32 from) const { (*this)(0x2368E8, {find(id), from}); }
    void picture(u32 id, u32 of) const {
        const u32 o = find(id);
        (*this)(0x236848, {o, find(of)});
    }
    void sound(u32 id) const { (*this)(0x2248A0, {id, 0, 0x100}); }
    bool loaded() const { return (*this)(0x201A88, {0x6B}) != 0; }
    bool no_pad(u32 p) const { return (*this)(0x275F08, {p}) != 0; }
    bool rumbles(u32 p) const { return (*this)(0x221560, {p}) == 2; }
    u32 kind() const { return rd32(ram, 0x2A8BF8); }
    void rumble_mark(u32 p) const {
        const u32 o = find(rd32(ram, kRumble + 4 * p));
        if ((*this)(0x1E20F0, {p}) == 1) {
            (*this)(0x236848, {o, find(0x5DD)});
            (*this)(0x2368E8, {o, kWhite});
        } else {
            (*this)(0x236848, {o, o});
            (*this)(0x2368E8, {o, kGrey});
        }
    }
    void no_rumble(u32 p) const {
        const u32 row = find(rd32(ram, kRows + 0x10 * p + 4)), mark = find(rd32(ram, kRumble + 4 * p));
        (*this)(0x2368E8, {row, kGone});
        wr16(ram, mark + 0x52, 0);
    }
};

u32 part(std::span<u8> ram, u32 p, u32 i) { return rd32(ram, kParts + 0x7C * p + 4 * i); }

} // namespace

void pause_keys_show(std::span<u8> ram, u32 p, u32 on, u32 list, StepCall call) {
    const Page c{ram, call};
    for (u32 i = 0; i < 31; i++)
        wr16(ram, c(0x2358F8, {list, part(ram, p, i)}) + 0x52, u16(on));
}

void pause_page_open(std::span<u8> ram, StepCall call) {
    const Page c{ram, call};
    wr32(ram, kPage + 0x44, 0x3F000000);
    wr32(ram, kOpening, 1);
    ram[kPage + 8] = 0;
    wr32(ram, kPage + 0x48, kOne);
    wr32(ram, kPage + 0x4C, 0);
    wr32(ram, 0x357C30, c(0x1AC2C8));
    if (!c.loaded())
        return;
    const u32 list = c.list();
    for (u32 i = 0; i < rd32(ram, list + 0x28); i++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * i), id = rd32(ram, o + 0x54);
        if (id == 0x4B0 || id == 0x4B1 || id == 0x4B4 || id == 0x898 || id == 0x899 || id == 0x89B)
            c(0x2368E8, {o, kDim});
        wr32(ram, o + 0x5C, kOne);
    }
    for (u32 p = 0; p < 2; p++)
        c(0x2712B0, {p, !c.no_pad(p), c.list()});
    for (u32 p = 0; p < 2; p++)
        if (!c.rumbles(p))
            c.no_rumble(p);
    c(0x197660, {0xF});
}

void pause_keys_in(std::span<u8> ram, u32 from, u32 to, u32 now, StepCall call) {
    const Page c{ram, call};
    if (from > now || now > to)
        return;
    const u32 at = now - from, all = to - from, step = at * 4 / all, list = c.list();
    for (u32 i = 0; i < rd32(ram, list + 0x28); i++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * i), id = rd32(ram, o + 0x54);
        wr16(ram, o + 0x52, 0);
        for (u32 p = 0; p < 2; p++) {
            if (c.no_pad(p))
                continue;
            if (id == part(ram, p, step + 0x11) || id == part(ram, p, step + 0x15))
                wr16(ram, o + 0x52, 1);
            else if (id == rd32(ram, 0x2E15A8 + 8 * p) || id == rd32(ram, 0x2E15AC + 8 * p))
                wr16(ram, o + 0x52, 0);
            for (u32 k = 0; k < 31; k++)
                if (part(ram, p, k) == id) {
                    wr32(ram, o + 0x5C, ee::div(ee::from_int(s32(at)), ee::from_int(s32(all))));
                    wr16(ram, o + 0x52, 1);
                }
        }
        for (u32 hidden : {0x514u, 0x8FCu, 0x5E6u, 0x5E7u, 0x9CEu, 0x9CFu, 0x456u, 0x83Eu, 0x5DCu, 0x9C4u})
            if (id == hidden)
                wr16(ram, o + 0x52, 0);
    }
}

void pause_lines_in(std::span<u8> ram, u32 from, u32 to, u32 now, u32 sp, StepCall call) {
    const Page c{ram, call};
    if (from > now || now >= to)
        return;
    const bool four = ram[kMenu] == 2;
    const u32 i = (now - from) * (four ? 4 : 5) / (to - from);
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, sp + k, rd32(ram, 0x32D2E0 + k));
    if (four && i >= 2)
        c.picture(200 + i, 201 + i);
    c.show(200 + i, 1);
    c.colour(200 + i, sp);
    c.show((four ? 0x67 : 0x68) - i, 1);
}

void pause_text_in(std::span<u8> ram, u32 from, u32 to, u32 now, StepCall call) {
    const Page c{ram, call};
    if (from > now || now > to)
        return;
    const u32 level = ee::div(ee::from_int(s32(now - from)), ee::from_int(s32(to - from)));
    for (u32 id : {0xD52u, 0xD4Au, 0xD4Cu, 0xC1Du, 0xC1Eu, 0xC1Fu})
        wr32(ram, c.find(id) + 0x5C, level);
    for (u32 id : {0xD52u, 0xD4Au, 0xD4Cu, 0xC1Cu, 0xC1Du, 0xC1Eu, 0xC1Fu})
        c.show(id, 1);
}

u32 pause_page_slide(std::span<u8> ram, StepCall call) {
    const Page c{ram, call};
    if (!c.loaded())
        return 1;
    wr32(ram, 0x357C30, c(0x1AC2C8));
    if (rd32(ram, kOpening) == 1) {
        if (rd32(ram, kKeys) == 0) {
            const bool plain = rd32(ram, kPlain) != 0;
            c(0x2700C0, {kPage, plain ? 0xBBDu : 5u, plain ? 0xBBFu : 7u, kFrame});
        } else {
            c(0x2700C0, {kPage, 0x3ED, 0x3EF, kFrame});
            for (u32 p = 0; p < 2; p++)
                c(0x2712B0, {p, !c.no_pad(p), c.list()});
            c.show(0x3F0, 0);
        }
        wr32(ram, 0x357C34, kOne);
        for (u32 id = 100; id < 106; id++)
            c.show(id, 0);
        if (const u32 menu = ram[kMenu]; menu == 2) {
            c.picture(0xCA, 0xCB), c.picture(0xCB, 0xCC);
        } else if (menu == 1) {
            c.picture(0xC9, 0xCD), c.picture(0xCA, 0xC9);
        } else {
            c.picture(0xCA, 0xCA), c.picture(0xCB, 0xCB);
        }
        for (u32 p = 0; p < 2; p++)
            c.rumble_mark(p);
        for (u32 id = 200; id < 206; id++)
            c.show(id, 0);
        for (u32 id = 400; id < 405; id++)
            c.show(id, 0);
        for (u32 id : {500u, 0x6Eu, 300u})
            c.show(id, 0);
        wr32(ram, kSlide, 0);
        c(0x248750, {0xE4, 0});
        wr32(ram, kOpening, 0);
    }
    const u32 now = rd32(ram, kSlide);
    if (now > 16) {
        if (rd32(ram, kKeys) != 0)
            c.show(0x3F0, 1);
        wr32(ram, kReady, 1);
        return 0;
    }
    constexpr u32 kFrom = 0xC2880000, kTo = 0xC34C0000; // -68, -204
    if (rd32(ram, kKeys) != 0) {
        c(0x272EF0, {0, 10, now, 0x3ED, c.list(), kFrame}, {kFrom, kTo});
        c(0x273220, {0, 10, now, 0x3EF, c.list(), kFrame}, {0x41000000});
        c(0x272138, {0, 10, now});
    } else if (rd32(ram, kPlain) != 0) {
        c(0x272EF0, {0, 10, now, 0xBBD, c.list(), kFrame}, {kFrom, kTo});
        c(0x273220, {0, 10, now, 0xBBF, c.list(), kFrame}, {0x41880000});
        c(0x273468, {0, 16, now});
    } else {
        c(0x272EF0, {0, 6, now, 5, c.list(), kFrame}, {kFrom, kTo});
        c(0x273220, {0, 6, now, 7, c.list(), kFrame}, {0x41000000});
        c(0x2730B8, {6, 16, now});
    }
    wr32(ram, kReady, 0);
    wr32(ram, kSlide, now + 1);
    return 1;
}

void pause_page_colours(std::span<u8> ram) {
    u32 from = 0;
    switch (rd32(ram, 0x2A8BF8)) {
    case 0: case 5: from = 0x32D240; break;
    case 2: from = 0x32D1E0; break;
    case 3: from = 0x32D1F0; break;
    case 4: from = 0x32D200; break;
    case 6: from = 0x32D210; break;
    case 7: from = 0x32D1D0; break;
    case 8: from = 0x32D220; break;
    case 9: from = 0x32D230; break;
    default: return;
    }
    for (u32 k = 0; k < 16; k += 4) {
        const u32 v = rd32(ram, from + k);
        wr32(ram, kMark + k, v);
        wr32(ram, kOn + k, k == 12 ? 0x3F000000 : v);
        wr32(ram, kOff + k, v);
    }
}

void pause_page_lines(std::span<u8> ram, u32 sp, StepCall call) {
    const Page c{ram, call};
    if (!c.loaded() || rd32(ram, kOpening) != 0)
        return;
    c(0x1E21B0, {c(0x197B18)});
    const u32 marker = c.find(0x6E);
    wr16(ram, marker + 0x52, 1);
    wr32(ram, marker + 0x44, ee::add(rd32(ram, c.find(ram[kLine] + 100u) + 0x44), 0x40A00000)); // 5 below its line
    c(0x2368E8, {marker, kMark});
    wr32(ram, marker + 0x5C, c(0x2481F8, {ram[kMoved]}));
    c.show(300, ram[kLine] == 2);
    for (u32 id = 400; id < 404; id++)
        c.show(id, 1);
    const u32 menu = ram[kMenu];
    c.colour(400, kOff), c.colour(0x191, kOff);
    if (menu == 2) {
        c.colour(0x192, kRed), c.colour(0x193, kOff);
    } else {
        c.colour(0x192, kOff), c.colour(0x193, kRed), c.colour(0x194, kOff);
    }
    const auto help = [&](u32 id) { wr32(ram, kHelp, id); };
    const auto quit = [&] { help(rd32(ram, kAsking) != 1 ? 0x9D : rd32(ram, kAnswer) == 1 ? 0xA0 : 0x9F); };
    switch (ram[kLine]) {
    case 0:
        help(0x95);
        c.colour(400, kOn), c.colour(0x191, kOff);
        c.colour(menu == 2 ? 0x192 : 0x193, kRed);
        break;
    case 1:
        c.colour(0x191, kOn);
        if (menu == 2) {
            help(0x96);
            c.colour(0x193, kOff), c.colour(400, kOff);
        } else {
            c.colour(400, kOff);
            if (menu == 0)
                help(0x96), c.colour(0x192, kOff);
            else if (menu == 1)
                help(0x9E), c.colour(0x194, kOff);
        }
        break;
    case 2:
        if (menu == 2) {
            help(0x9C);
            c.colour(0x193, kOn), c.colour(0x191, kOff), c.colour(0x192, kRed);
            break;
        }
        c.colour(0x191, kOff), c.colour(0x192, kOff);
        if (menu == 1)
            help(0x96), c.colour(0x194, kOn);
        else if (const u32 level = c(0x1E21F0); level < 5)
            help(0x97 + level);
        break;
    case 3:
        if (menu == 2) {
            quit();
            c.colour(0x192, kRedOff), c.colour(0x191, kOff), c.colour(0x193, kOff);
        } else {
            help(0x9C);
            c.colour(0x192, kOn), c.colour(0x193, kRed);
            if (menu < 2)
                c.colour(menu == 0 ? 0x191 : 0x194, kOff);
        }
        break;
    case 4:
        if (menu != 2) {
            quit();
            c.colour(0x193, kRedOff), c.colour(0x192, kOff), c.colour(400, kOff);
        }
        break;
    }
    const auto say = [&](u32 id, u32 box) {
        c(0x248758, {id, sp});
        c(0x234710, {box, sp, 6, 7});
    };
    if (rd32(ram, kPlain) == 0 || rd32(ram, kKeys) != 0) {
        const u32 id = rd32(ram, kHelp);
        if (s32(id) != s32(s16(rd16(ram, kSaid))) && ram[kMoved] != 0) {
            c(0x248750, {id, 0});
            wr16(ram, kSaid, u16(id));
        }
        say(id, 0x1E34250);
    } else {
        say(0xE4, 0x1E341F0);
        say(0xE3, 0x1E341D0);
    }
    c.colour(ram[kLine] + 200u, kBright);
    c.colour(ram[kLast] + 200u, kDim);
    if (ram[kLast] == ram[kLine])
        c.colour(ram[kLast] + 200u, kBright);
    constexpr u32 kLevels[5] = {0x1F5, 500, 0x1F6, 0x1F7, 0x1F8};
    const u32 level = c(0x1E21F0), name = level < 5 ? c.find(kLevels[level]) : marker;
    c(0x236848, {c.find(500), name});
    c.colour(500, c(0x1E21F0) == 1 ? kGrey : kWhite);
    c.show(500, 1);
    if (menu == 2) {
        c.show(0xCC, 0), c.show(0x68, 0), c.show(300, 0);
        c.picture(0xCA, 0xCB), c.picture(0xCB, 0xCC);
        c.show(500, 0);
    } else if (menu == 1) {
        c.picture(0xC9, 0xCD), c.picture(0xCA, 0xC9);
        c.show(300, 0), c.show(500, 0), c.show(0x194, 1);
    } else {
        c.picture(0xCA, 0xCA), c.picture(0xCB, 0xCB);
        c.show(500, 1);
    }
}

void pause_page_frame(std::span<u8> ram, StepCall call) {
    const Page c{ram, call};
    c(0x2707C0);
    if (rd32(ram, kKeys) != 0) {
        c(0x271AA0);
        return;
    }
    c(0x2708A0);
    c(0x270648, {0});
    c(0x270648, {1});
    c(0x1E2B30);
}

void pause_yes_no(std::span<u8> ram, u32 x, u32 y, u32 list, u32 which, u32 sp, StepCall call) {
    const Page c{ram, call};
    const u32 yes = c(0x2358F8, {list, 0x5E6}), no = c(0x2358F8, {list, 0x5E7});
    c(0x1D5990, {sp, yes + 0x10});
    c(0x1D5990, {sp + 0x40, no + 0x10});
    wr32(ram, sp + 0x70, ee::add(x, ee::sub(rd32(ram, sp + 0x70), rd32(ram, sp + 0x30))));
    wr32(ram, sp + 0x30, x);
    wr32(ram, sp + 0x34, y), wr32(ram, sp + 0x74, y);
    c(0x2368E8, {yes, which == 1 ? 0x2E3090u : 0x2E3080u});
    c(0x2368E8, {no, which == 1 ? 0x2E3080u : 0x2E3090u});
    c(0x2367E8, {yes, sp});
    c(0x2367E8, {no, sp + 0x40});
}

// 0x2735F0, once Tekken Force's page is in: its two texts into their boxes.
void force_page_text(std::span<u8> ram, u32 sp, StepCall call) {
    const Page c{ram, call};
    for (const auto& [text, box] : {std::pair{0xE4u, 0x1E341F0u}, std::pair{0xE3u, 0x1E341D0u}}) {
        c(0x248758, {text, sp});
        c(0x234710, {box, sp, 6, 7});
    }
}

void pause_page_draw(std::span<u8> ram, u32 sp, StepCall call) {
    const Page c{ram, call};
    if (!c.loaded())
        return;
    const u32 view = c(0x248160);
    c(0x235610, {view, c(0x248170)});
    if (ram[kPage + 9] != 1)
        return;
    c(0x24CB90, {}, {kOne});
    if (c(0x1978A0) == 2)
        c(0x24CC60, {}, {kOne});
    c(0x24CD40, {0x1E34840, 2}, {kOne});
    c(0x24CD40, {0x1E347C0, 3}, {kOne});
    c(0x24CD40, {0x1E34800, 4}, {kOne});
    if (rd32(ram, kReady) == 1)
        c(0x24CD40, {0x1E34780, 6}, {kOne});
    if (const u32 o = c.find(900); o != 0)
        wr16(ram, o + 0x52, 0);
    const u32 list = c.list(), menu = ram[kMenu];
    const bool keys = rd32(ram, kKeys) != 0, plain = !keys && rd32(ram, kPlain) != 0;
    const auto on = [&](u32 o) { return rd16(ram, o + 0x52) == 1; };
    for (u32 i = 0; i < rd32(ram, list + 0x28); i++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * i), id = rd32(ram, o + 0x54);
        if (keys || plain) { // these pages lie one and two screens above
            const bool frame = id == (keys ? 0x3EDu : 0xBBDu), panel = id == (keys ? 0x3EFu : 0xBBFu);
            if (plain && (id == 0xD4A || id == 0xD4C))
                wr32(ram, o + 0x5C, c(0x2481F8, {0}));
            c(0x1D5990, {sp, frame ? kFrame : panel ? kPanel : o + 0x10});
            wr32(ram, sp + 0x34, ee::add(rd32(ram, sp + 0x34), keys ? 0x43E00000u : 0x44600000u));
            if (frame || panel || on(o))
                c(0x2367E8, {o, sp});
        } else if (id == 5 || id == 7) {
            c(0x2367E8, {o, id == 5 ? kFrame : kPanel});
        } else if ((id == 0x193 && menu == 2) || (id == 0x194 && menu == 1)) { // takes the difficulty's place
            c(0x1D5990, {sp + 0x40, o + 0x10});
            const u32 at = c.find(300);
            for (u32 k = 0; k < 16; k += 4)
                wr32(ram, sp + 0x70 + k, rd32(ram, at + 0x40 + k));
            if (on(o))
                c(0x2367E8, {o, sp + 0x40});
        } else {
            c(0x236EB8, {o});
        }
    }
    if (rd32(ram, kAsking) == 1)
        c(0x27C358, {list, rd32(ram, kAnswer)}, {0x433E0000, menu == 2 ? 0x42700000u : 0x42100000u});
    ram[kPage + 9] = 0;
}

void pause_keys_read(std::span<u8> ram, u32 p, StepCall call) {
    const Page c{ram, call};
    const u32 keys = c(0x1E2050) + (c.kind() == 9 ? 0x1B : 0xB) + 8 * p;
    for (u32 i = 0; i < 8; i++) {
        const u32 at = 4 * i + 0x20 * p, key = ram[keys + i];
        wr32(ram, 0x1E34670 + at, key);
        const u32 name = c.find(rd32(ram, kNames + 4 * key));
        c(0x236848, {c.find(rd32(ram, kKeyIds + at)), name});
    }
}

void pause_key_change(std::span<u8> ram, u32 p, u32 bit, u32 slot, StepCall call) {
    const Page c{ram, call};
    const s32 last = c.kind() == 9 ? 12 : 10;
    if ((rd32(ram, kHeld + 4 * p) & bit) == 0)
        return;
    const u32 at = 4 * slot + 0x20 * p, value = 0x1E34670 + at, mine = rd32(ram, kKeyIds + at);
    c.colour(mine, kBright);
    const auto set = [&](s32 v) {
        wr32(ram, value, u32(v));
        const u32 name = c.find(rd32(ram, kNames + 4 * u32(v)));
        c(0x236848, {c.find(mine), name});
    };
    if (rd32(ram, kRepeats + 4 * p) & 0x8000) {
        const s32 v = s32(rd32(ram, value)) + 1;
        set(v > last ? 0 : v);
    }
    if (rd32(ram, kRepeats + 4 * p) & 0x2000) {
        const s32 v = s32(rd32(ram, value)) - 1;
        set(v < 0 ? last : v);
    }
}

void pause_keys_player(std::span<u8> ram, u32 p, u32 sp, StepCall call) {
    const Page c{ram, call};
    if (!c.loaded())
        return;
    for (u32 i = 0; i < 8; i++)
        c.colour(rd32(ram, kKeyIds + 4 * i + 0x20 * p), kDim);
    const u32 say = 0x357660 + 4 * p, ask = kKeyAsk + 4 * p, no = kKeyNo + 4 * p;
    const u32 yes_id = 0x2E15A8 + 8 * p, no_id = 0x2E15AC + 8 * p;
    const auto pick = [&](u32 one, u32 two) { wr32(ram, say, p == 0 ? one : two); };
    const auto light = [&](u32 yes, u32 nay) {
        c.colour(rd32(ram, yes_id), yes);
        c.colour(rd32(ram, no_id), nay);
    };
    switch (s8(ram[kPicked + p])) {
    case 0: { // the buttons: hold one and press left or right
        const u32 held = rd32(ram, kHeld + 4 * p);
        pick(0x38, 0xE9);
        constexpr u32 kBits[8][2] = {{4, 2}, {8, 3}, {1, 0}, {2, 1}, {0x80, 7}, {0x40, 6}, {0x10, 4}, {0x20, 5}};
        for (const auto& [bit, slot] : kBits)
            if (held & bit) {
                c(0x271348, {p, bit, slot});
                break;
            }
        wr32(ram, ask, 0);
        break;
    }
    case 1: // the rumble
        if (c(0x1E20F0, {p}) == 1)
            pick(0x39, 0xEA);
        else
            pick(0x3A, 0xEB);
        wr32(ram, ask, 0);
        break;
    case 2: // back to the first settings?
        if (rd32(ram, ask) != 1) {
            pick(0x3B, 0xEC);
            if (rd32(ram, kEdges + 4 * p) & 0xF0) {
                pick(0x3C, 0xED);
                wr32(ram, ask, 1);
                c.show(rd32(ram, yes_id), 1);
                c.show(rd32(ram, no_id), 1);
                light(kRed, kBright);
            }
            break;
        }
        if (rd32(ram, kHeld + 4 * p) & 0x2000) {
            pick(0x3C, 0xED);
            light(kRed, kBright);
            wr32(ram, no, 0);
        } else if (rd32(ram, kHeld + 4 * p) & 0x8000) {
            pick(0x3D, 0xEE);
            light(kBright, kRed);
            wr32(ram, no, 1);
        }
        if (rd32(ram, kEdges + 4 * p) & 0xF0) {
            c(0x270648, {p});
            wr32(ram, ask, 0);
            wr32(ram, no, 0);
        }
        break;
    case 3:
        pick(0x93, 0xF0);
        wr32(ram, ask, 0);
        break;
    }
    c.rumble_mark(p);
    if (p > 1)
        return;
    const u32 id = rd32(ram, say), said = 0x357668 + 4 * p;
    if (id != rd32(ram, said) && rd32(ram, kChanged + 4 * p) != 0) {
        c(0x248750, {id, 0});
        wr32(ram, said, id);
    }
    c(0x248758, {id, sp});
    c(0x234710, {p == 0 ? 0x1E34230u : 0x1E34210u, sp, 6, 7});
}

void pause_keys_frame(std::span<u8> ram, StepCall call) {
    const Page c{ram, call};
    if (!c.loaded() || rd32(ram, kOpening) != 0)
        return;
    for (u32 p = 0; p < 2; p++) {
        if (c.no_pad(p)) {
            constexpr u32 kText = 0x1E34270;
            c(0x248758, {rd32(ram, 0x357658), kText});
            c(0x234710, {p == 0 ? 0x1E341B0u : 0x1E34190u, kText, 6, 7});
            c(0x2712B0, {p, 0, c.list()});
        } else {
            c(0x271508, {p});
            c(0x2712B0, {p, 1, c.list()});
        }
        const s32 line = s8(ram[kPicked + p]);
        const u32 marker = c.find(rd32(ram, 0x357648 + 4 * p)), rows = kRows + 0x10 * p;
        c(0x2368E8, {marker, kMark});
        const auto below = [&](u32 o, u32 of, u32 by) {
            wr32(ram, o + 0x44, ee::add(rd32(ram, c.find(of) + 0x44), by));
        };
        below(marker, rd32(ram, 0x2E1568 + 0x10 * p + 4 * u32(line)), 0x40A00000);
        wr32(ram, marker + 0x5C, ee::add(ee::mul(c(0x2481F8, {0}), rd32(ram, 0x355F28)), rd32(ram, 0x355F2C)));
        if (rd32(ram, kKeyAsk + 4 * p) == 0) {
            c.show(rd32(ram, 0x2E15A8 + 8 * p), 0);
            c.show(rd32(ram, 0x2E15AC + 8 * p), 0);
        }
        if (line != 2)
            c.colour(rd32(ram, rows + 4 * u32(line)), kBright);
        const u32 leave = p == 0 ? 0x581 : 0x969, arrow = p == 0 ? 0x514 : 0x8FC, at = p == 0 ? 0x44C : 0x834;
        const auto dim = [&](u32 row) { c.colour(rd32(ram, rows + 4 * row), kDim); };
        constexpr u32 kTen = 0x41200000;
        switch (line) {
        case 0:
            c.colour(leave, kRed);
            dim(1), dim(3);
            below(c.find(arrow), at, kTen);
            break;
        case 1:
            dim(0);
            below(c.find(arrow), at + 1, kTen);
            break;
        case 2:
            c.colour(leave, kRed);
            dim(0), dim(1), dim(3);
            below(c.find(arrow), at + 2, kTen);
            break;
        case 3:
            c.colour(leave, kRedOff);
            dim(0);
            c.show(arrow, 0);
            break;
        }
        if (!c.rumbles(p))
            c.no_rumble(p);
    }
}

void pause_keys_line(std::span<u8> ram, u32 p, u32 line, StepCall call) {
    const Page c{ram, call};
    const u8 before = ram[kPicked + p], now = ram[line];
    ram[kBefore + p] = before;
    ram[kPicked + p] = now;
    wr32(ram, kChanged + 4 * p, before != now);
    if (!c.rumbles(p) && ram[kPicked + p] == 1) { // no rumble in this pad: over its line
        if (ram[kBefore + p] == 0)
            ram[kPicked + p] = 2;
        else if (ram[kBefore + p] == 2)
            ram[kPicked + p] = 0;
    }
    if (c.no_pad(p))
        ram[kPicked + p] = 0;
    ram[line] = ram[kPicked + p];
}

u32 pause_keys_step(std::span<u8> ram, StepCall call) {
    const Page c{ram, call};
    const u32 r = c(0x1E2970, {0}), mode = c(0x197558);
    for (u32 p = 0; p < 2; p++)
        c(0x26FF98, {p, c(0x1E2950, {p, mode}) * 0x18 + 0x2B9DF5});
    return r;
}

u32 pause_keys_answers(std::span<u8> ram, StepCall call) {
    const Page c{ram, call};
    u32 r[2];
    const u32 mode = c(0x197558);
    for (u32 p = 0; p < 2; p++) {
        const u32 menu = 0x2B9DF0 + 0x18 * c(0x1E2950, {p, mode}), other = 0x2B9DF0 + 0x18 * c(0x1E2930, {p, mode});
        r[p] = c(0x1E2688, {menu, other, rd32(ram, kEdges + 4 * p), rd32(ram, kRepeats + 4 * p), rd32(ram, kHeld + 4 * p)});
        c(0x1E2570, {p, mode});
    }
    return r[0] == 0 || r[1] == 0 ? 1 : r[0] != 2 && r[1] != 2;
}

u32 pad_slot(u32 pad) {
    switch (u8(pad)) {
    case 0x01: return 0;
    case 0x02: return 1;
    case 0x04: return 2;
    case 0x08: return 3;
    case 0x10: return 4;
    case 0x20: return 5;
    case 0x40: return 6;
    case 0x80: return 7;
    default: return 8;
    }
}

u32 pause_keys_answer(std::span<u8> ram, u32 menu, u32 other, u32 pressed, u32 repeated, u32 held, StepCall call) {
    const Page c{ram, call};
    const auto bit = [&](u32 n) { return s32(repeated >> n & 1); };
    const s32 down = bit(14) - bit(12), right = bit(13) - bit(15);
    u32 r = 1;
    const u32 slot = c(0x1E2600, {held});
    const auto entry = [&](u32 m, u32 i) { return rd32(ram, m) + 0x18 * i; };
    if (ram[entry(menu, ram[menu + 5]) + 0x10] == 8 && slot != 8) { // a button held on the buttons' line
        ram[other + 5] = u8(slot);
        r = 0;
    } else {
        ram[menu + 5] = u8(c(0x22B4A8, {0, u32(ram[menu + 5] + down), u32(ram[menu + 4] - 1)}));
        ram[other + 5] = 8;
        if (down != 0) {
            c.sound(0xB);
            ram[menu + 6] = 0, ram[menu + 7] = 0;
        }
    }
    if (right != 0 || down != 0)
        r = 0;
    const u32 it = entry(menu, ram[menu + 5]);
    if (ram[menu + 6] != 0)
        r = 0;
    switch (s8(ram[it + 0x10])) {
    case 3: c(0x1E1710, {menu, it, u32(right)}); break;
    case 4: c(0x1E1680, {menu, it, u32(right)}); break;
    case 8:
        if (slot != 8)
            c(0x1E1710, {other, entry(other, slot), u32(-right)});
        break;
    case 9:
        if (ram[menu + 6] != 0)
            c(0x1E1680, {menu, it, u32(-right)});
        break;
    }
    if ((pressed & 0xF0) == 0)
        return r;
    switch (s8(ram[it + 0x10])) {
    case 1:
        c.sound(8);
        c(0x197A18, {ram[it + 8]});
        break;
    case 9:
        if (ram[menu + 6] == 0) {
            c.sound(0xB);
            ram[menu + 6] = 1;
        } else if (ram[menu + 7] == 0) {
            c.sound(0xB);
            ram[menu + 6] = 0;
        } else {
            c.sound(8);
            c(0x1E15D0, {menu});
            c(0x1E15D0, {other});
        }
        break;
    case 10: r = 2; break;
    }
    return r;
}

} // namespace t4r::fight
