// The VS screen's animation (J8.5), ported from docs/specs/fight_states.md §4.

#include "fight/vs_draw.h"

#include <utility>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kKind = 0x2A8BF8;
constexpr u32 kDrawn = 0x357920, kFlags = 0x357924, kFrame = 0x357928;
constexpr u32 kFlat = 0x3568E8, kDeep = 0x3568EC, kPanels = 0x3568F0, kTinted = 0x3568F4; // the lists' lengths
constexpr u32 kFront = 0xFFFFFF0;                                                        // the nearest depth
constexpr u32 kOne = 0x3F800000;
const F one{1.0f}, half{0.5f};

struct Screen {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
    u32 operator()(u32 addr, std::initializer_list<u32> a, u32 f) const { return call(ram, addr, a.begin(), u32(a.size()), &f, 1); }
    F get(u32 at) const { return F::raw(rd32(ram, at)); }
    void put(u32 at, F v) const { wr32(ram, at, v.bits); }
    F constant(u32 at) const { return get(0x350000 + at); } // the module's floats, 0x3552DC..0x355398
    F wave(F phase) const { // (cos + 1) / 2
        const u32 f[1] = {phase.bits};
        return (F::raw(call(ram, 0x297988, nullptr, 0, f, 1)) + one) * half;
    }
    u32 kind() const { return rd32(ram, kKind); }
    bool flag(u32 bit) const { return (rd32(ram, kFlags) & bit) != 0; }
    void raise(u32 bit) const { wr32(ram, kFlags, rd32(ram, kFlags) | bit); }
    bool runs() const { return (*this)(0x1A8F70) == 0 && (*this)(0x1E0550) == 0; } // not paused, no one joining
};

// A moving part: picture, blend, x, y, z, scale x and y, alpha; then its state, its count and its phase.
struct Part {
    const Screen& s;
    u32 at;
    Part(const Screen& screen, u32 i) : s(screen), at(0x39A920 + 0x30 * i) {}
    s32 state() const { return s16(rd16(s.ram, at + 0x28)); }
    void state(s32 v) const { wr16(s.ram, at + 0x28, u16(v)); }
    s32 count() const { return s16(rd16(s.ram, at + 0x2A)); }
    void count(s32 v) const { wr16(s.ram, at + 0x2A, u16(v)); }
    F phase() const { return s.get(at + 0x2C); }
    void phase(F v) const { s.put(at + 0x2C, v); }
    void alpha(F v) const { s.put(at + 0x1C, v); }
    u32 word(u32 o) const { return rd32(s.ram, at + o); }
    void word(u32 o, u32 v) const { wr32(s.ram, at + o, v); }
    void place(u32 picture, u32 blend, u32 x, u32 y, u32 z) const {
        word(0, picture), word(4, blend), word(8, x), word(12, y), word(16, z);
    }
    bool step(u32 speed) const { // one frame; true when the count has run out
        if (s.runs()) {
            count(count() - 1);
            phase(phase() + s.constant(speed));
        }
        return count() < 1;
    }
    void draw(u32 list) const {
        s(list == kFlat ? 0x1F7B78 : 0x1F7C48, {word(0), word(4), word(8), word(12), word(16), word(20), word(24)}, word(28));
    }
};

} // namespace

void vs_list_add(std::span<u8> ram, StepCall call, u32 count, u32 most, u32 pictures, u32 file, std::initializer_list<u32> v) {
    const s32 n = s32(rd32(ram, count));
    if (n >= s32(most) || *v.begin() >= pictures)
        return;
    u32 at = Screen{ram, call}(0x205CE8, {file}) + u32(n) * 0x28;
    wr32(ram, count, u32(n + 1));
    for (u32 w : v) {
        wr32(ram, at, w);
        at += 4;
    }
}

void vs_panel_add(std::span<u8> ram, StepCall call, u32 picture, u32 flags, u32 corners, u32 colour, u32 w, u32 h, u32 alpha) {
    const Screen s{ram, call};
    const s32 n = s32(rd32(ram, kPanels));
    if (n >= 8 || picture >= 3)
        return;
    // The texture's size, from its TEX0; the corners half a texel in; flag 8 mirrors it, 0x10 turns it over.
    const u64 tex = rd64(ram, rd32(ram, s(0x205CE8, {0x6C}) + 0x20 * picture + 0x18) + 0x18);
    const F tw = F::raw(ee::from_int(1 << (tex >> 26 & 15))), th = F::raw(ee::from_int(1 << (tex >> 30 & 15)));
    F u[2] = {half / tw, F::raw(w) / tw}, v[2] = {half / th, F::raw(h) / th};
    if (flags & 8)
        std::swap(u[0], u[1]);
    if (flags & 0x10)
        std::swap(v[0], v[1]);
    const u32 at = s(0x205CE8, {0x6D}) + u32(n) * 0xA0;
    wr32(ram, at, picture);
    wr32(ram, at + 4, flags);
    for (u32 i = 0; i < 16; i++)
        wr32(ram, at + 0x10 + 4 * i, rd32(ram, corners + 4 * i));
    for (u32 i = 0; i < 4; i++) {
        s.put(at + 0x70 + 8 * i, u[i & 1]);
        s.put(at + 0x74 + 8 * i, v[i >> 1]);
    }
    for (u32 i = 0; i < 3; i++)
        ram[at + 0x90 + i] = ram[colour + i];
    wr32(ram, at + 0x94, alpha);
    wr32(ram, kPanels, u32(n + 1));
}

u32 vs_step(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    if (const u32 drawn = rd32(ram, kDrawn); drawn != 0) { // the last frame is not shown yet
        wr32(ram, kDrawn, drawn + 1);
        return 1;
    }
    wr32(ram, kDrawn, 1);
    switch (rd32(ram, kFrame)) { // when each part starts
    case 0x00: s.raise(0x10000); break;
    case 0x01: s.raise(0x20000); break;
    case 0x1F: s.raise(0x40000); break;
    case 0x3D: s.raise(0x180000); break;
    case 0x46: s.raise(0x200000); break;
    case 0x51: s(0x250C78, {5, 0xFF, 0xFF, 0xFF}); break; // to white
    case 0x56:
        s.raise(0x400000);
        s(0x250CD8, {0x14, 0xFF, 0xFF, 0xFF}); // and back
        break;
    default: break;
    }
    const bool shown = s.flag(0x80);
    if (s.runs())
        wr32(ram, kFrame, rd32(ram, kFrame) + 1);
    s(0x1D5DF0, {0x39ABD0, 0x39AC10, 0x39AC20, 0x39AC30});
    const u32 kind = s.kind();
    s(0x1F8DC8);
    if (kind != 9)
        s(0x1F93A8);
    s(kind == 9 ? 0x1F8980 : 0x1F82F8);
    s(0x1F9558);
    if (kind != 9)
        s(0x1F96C8);
    s(0x1F9028);
    s(kind == 4 ? 0x1F9A50 : 0x1F98F0);
    return shown;
}

void vs_backdrops(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    for (u32 i = 0; i < 2; i++) {
        const Part p(s, i);
        if (p.state() == 0) {
            p.count(0x28);
            p.word(4, 5);
            p.word(0x10, 0x200);
            p.phase(F{});
            p.word(8, 0x1400);
            p.word(0, i + 1);
            p.state(1);
        }
        const bool started = p.state() == 1 && s.flag(0x10000);
        if (started)
            p.state(2);
        if (p.state() == 2 && p.step(0x5364)) {
            p.phase(s.constant(0x5360));
            s.raise(1);
            p.state(p.state() + 1);
        }
        F y = s.wave(p.phase());
        if (i == 0)
            y = -y;
        p.word(0xC, u32(ee::to_int((y * F{160.f} * F{16.f}).bits) + (i == 0 ? 0x500 : 0x16D0)));
        p.alpha(s.wave(p.phase() + s.constant(0x5360)));
        p.draw(kDeep);
    }
}

void vs_emblem(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    const Part p(s, 10);
    const s32 state = p.state();
    if (state == 0) {
        p.state(1);
        p.place(11, 2, 0x1400, 0xF70, 0x200);
        p.alpha(F{});
    } else if (state == 3) { // it breathes
        const u32 f[1] = {p.phase().bits};
        p.alpha(F::raw(call(ram, 0x297988, nullptr, 0, f, 1)) * F{0.25f} + F{0.75f});
        if (s(0x1A8F70) == 0)
            p.phase(p.phase() + s.constant(0x5378));
    } else if (state == 2 || (state == 1 && s.flag(0x200000))) {
        if (state == 1) {
            p.phase(s.constant(0x5370));
            p.count(0x10);
            p.state(2);
        }
        p.alpha(s.wave(p.phase()));
        if (p.step(0x5374)) {
            p.state(p.state() + 1);
            p.phase(F{});
            s.raise(0x40);
        }
    }
    p.draw(kDeep);
}

void vs_flash(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    const Part p(s, 6);
    const s32 state = p.state();
    if (state == 0) {
        p.state(1);
        p.place(3, 2, 0x1400, 0x1980, 0x200);
        p.phase(F{});
        p.alpha(F{});
    } else if (state == 2 || (state == 1 && s.flag(0x400000))) {
        if (state == 1) {
            p.count(0x14);
            p.state(2);
        }
        const F a = s.wave(p.phase());
        p.alpha(a + a);
        if (p.step(0x537C)) {
            p.state(p.state() + 1);
            s.raise(0x80);
            p.phase(s.constant(0x5380));
        }
    }
    p.draw(kFlat);
}

void vs_letters(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    for (u32 i : {8u, 9u}) {
        const Part p(s, i);
        const s32 state = p.state();
        if (state == 0) {
            p.word(8, i == 8 ? 0x1150 : 0x17C0);
            p.word(0xC, 0xE00);
            p.word(0x10, kFront);
            p.state(1);
            p.alpha(F{});
        } else if (state == 2 || (state == 1 && s.flag(0x80000))) {
            if (state == 1) {
                p.state(2);
                p.count(0x19);
                p.phase(s.constant(0x5384));
            }
            p.alpha(s.wave(p.phase()));
            if (p.step(0x5388)) {
                s.raise(0x10);
                p.state(p.state() + 1);
            }
        }
        for (u32 k = 0; k < 2; k++) // the letter, then the light on it
            s(0x1F7B78, {(i == 8 ? 9 : 7) + k, 2 - k, p.word(8), p.word(0xC), p.word(0x10), 0x100, 0x100}, p.word(0x1C));
    }
}

void vs_bars(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    for (u32 i : {4u, 5u, 2u, 3u}) {
        const Part p(s, i);
        const bool start = p.state() == 0 && s.flag(0x20000);
        if (start) {
            p.count(0x28);
            p.word(0x10, kFront);
            p.phase(F{});
            constexpr u32 kPicture[4] = {5, 6, 0, 0}, kBlend[4] = {1, 1, 0x12, 2}, kY[4] = {0x1A0, 0x1960, 0x1A0, 0x1960};
            p.word(0, kPicture[i - 2]);
            p.word(4, kBlend[i - 2]);
            p.word(0xC, kY[i - 2]);
            if (i >= 4)
                p.word(0x14, 0x2800);
            if (i == 2 || i == 4 || s.kind() != 4) // a team match keeps the lower ones out
                p.state(1);
        }
        if ((start || p.state() == 1) && p.step(0x5368)) {
            s.raise(2);
            p.state(p.state() + 1);
            p.phase(s.constant(0x536C));
        }
        F x = s.wave(p.phase());
        if (i == 2 || i == 4)
            x = -x;
        p.word(8, u32(ee::to_int((x * F{640.f} * F{16.f}).bits) + (i == 3 ? 0xE80 : 0x1400)));
        if (p.state() > 0)
            p.draw(kFlat);
    }
}

void vs_caption(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    const Part p(s, 7);
    const s32 state = p.state();
    if (state == 0) {
        p.state(1);
        p.place(4, 1, 0x2210, 0x1960, kFront);
        p.alpha(F{});
    } else if (state == 2 || (state == 1 && s.flag(0x100000))) {
        if (state == 1) {
            p.phase(s.constant(0x538C));
            p.count(0x19);
            p.state(2);
        }
        p.alpha(s.wave(p.phase()));
        if (p.step(0x5390)) {
            p.state(p.state() + 1);
            s.raise(0x20);
        }
    }
    p.draw(kFlat);
}

void vs_teams(std::span<u8> ram, StepCall call) {
    const Screen s{ram, call};
    for (u32 t = 0; t < 2; t++) {
        const Part p(s, 11 + t);
        const s32 state = p.state();
        if (state == 0) {
            p.word(8, t == 0 ? 0xFFFFE8C0 : 0x3FA0);
            p.state(1);
            p.word(0xC, 0x1860);
            p.word(0x10, kFront);
            p.word(0x14, 0xD9);
            p.word(0x18, 0xD9);
        } else if (state == 2 || (state == 1 && s.flag(0x20000))) {
            if (state == 1) {
                p.count(0x1E);
                p.state(2);
                p.phase(F{});
            }
            const F w = s.wave(p.phase()) * F{500.f};
            p.word(8, u32(ee::to_int((t == 0 ? F{128.f} - w : w + s.constant(0x5394)).bits)) << 4);
            if (p.step(0x5398))
                p.state(p.state() + 1);
        }
        // The members, four to a row: beaten ones dark, those not chosen yet a question mark.
        const u32 side = 0x2A8C61 + 13 * t, size = ram[side + 0xC];
        s32 beaten = 0;
        for (u32 k = 0; k < 16; k++)
            if (const s32 won = s16(rd16(ram, 0x2A8C40 + 2 * k)); won == (t == 0 ? 2 : 1) || won == 3)
                beaten++;
        for (u32 k = 0; k < size; k++) {
            const u32 x = p.word(8) - 0x468 + 0x2F0 * (k & 3), y = p.word(0xC) - 0x180 + 0x300 * (k >> 2);
            const auto add = [&](u32 picture, u32 blend, u32 colour) {
                s(0x1F7A98, {picture, blend, x, y, p.word(0x10), p.word(0x14), p.word(0x18), colour}, kOne);
            };
            add(0x1A, 0x22, 0x80);
            u32 picture = s(0x24F108, {s(0x1E2FF8, {ram[side + k]})});
            u32 colour = s32(k) < beaten ? 0x404040 : 0x909090;
            if (ram[side + 9] < k && ram[side + 0xA] <= k) {
                picture = 0x18;
                colour = 0x808080;
            }
            add(picture, 0x21, colour);
        }
    }
}

namespace {

// A portrait panel: two matrices, the turn, the position, four corners; then its state, two counts and two phases.
struct Panel {
    const Screen& s;
    u32 at;
    Panel(const Screen& screen, u32 i) : s(screen), at(0x39AC40 + 0x100 * i) {}
    s32 half_at(u32 o) const { return s16(rd16(s.ram, at + o)); }
    void half_at(u32 o, s32 v) const { wr16(s.ram, at + o, u16(v)); }
    s32 state() const { return half_at(0xF0); }
    void next() const { half_at(0xF0, state() + 1); }
    F f(u32 o) const { return s.get(at + o); }
    void f(u32 o, F v) const { s.put(at + o, v); }
    void project(u32 sp) const { // its corners on the screen, at sp + 0x40
        s(0x1D59D8, {sp});
        s(0x1D5A20, {at, sp, at + 0x80});
        s(0x1D5958, {at, at, at + 0x90});
        s(0x1D57C0, {at + 0x40, 0x39AB90, at});
        s(0x1D5D90, {sp + 0x40, at + 0x40, at + 0xA0, 4, 1});
        for (u32 i = 0; i < 4; i++)
            wr32(s.ram, sp + 0x48 + 0x10 * i, 0x300);
    }
    bool starts() const { // from state 1 to 2 when its time comes
        if (!s.flag(0x40000))
            return false;
        half_at(0xF2, 0x1E);
        next();
        f(0xF8, F{});
        return true;
    }
    void slid() const { // the slide is nearly over: the turn begins
        half_at(0xF4, 0x14);
        f(0xFC, F{});
        next();
    }
    void run(u32 slide, u32 turn) const { // one frame of either; 0 = not this one
        if (!s.runs())
            return;
        if (slide != 0) {
            f(0xF8, f(0xF8) + s.constant(slide));
            half_at(0xF2, half_at(0xF2) - 1);
        }
        if (turn != 0) {
            f(0xFC, f(0xFC) + s.constant(turn));
            half_at(0xF4, half_at(0xF4) - 1);
        }
    }
};

void copy_colour(std::span<u8> ram, u32 to) {
    for (u32 i = 0; i < 3; i++)
        ram[to + i] = ram[0x3568F8 + i];
}

} // namespace

void vs_portraits(std::span<u8> ram, StepCall call, u32 sp) {
    const Screen s{ram, call};
    copy_colour(ram, sp + 0x80);
    F fade; // kept from the first panel to the second
    for (u32 i = 0; i < 2; i++) {
        const Panel p(s, i);
        const auto slide = [&] { p.f(0x90, s.wave(p.f(0xF8)) * F{i == 0 ? 700.f : -700.f} + F{i == 0 ? -178.f : 178.f}); };
        const auto turn = [&](u32 z, u32 ahead, u32 range, u32 alpha) {
            p.f(0x98, s.wave(p.f(0xFC)) * F{100.f} + s.constant(z));
            const F a = s.wave(p.f(0xFC) + s.constant(ahead)) * s.constant(range);
            p.f(0x84, i == 0 ? a : a - s.constant(ahead));
            fade = s.wave(p.f(0xFC) + s.constant(alpha));
        };
        switch (p.state()) {
        case 0:
            p.f(0x90, s.constant(i == 0 ? 0x52DC : 0x52E0));
            p.f(0x98, s.constant(0x52E4));
            p.f(0x84, i == 0 ? F{} : s.constant(0x52E8));
            p.next();
            break;
        case 1:
            if (!p.starts())
                break;
            [[fallthrough]];
        case 2:
            slide();
            p.run(0x52EC, 0);
            if (p.half_at(0xF2) < 5)
                p.slid();
            break;
        case 3:
            slide();
            i == 0 ? turn(0x52F0, 0x52F4, 0x52F8, 0x5308) : turn(0x5300, 0x52FC, 0x5304, 0x5308);
            p.run(0x530C, 0x5310);
            if (p.half_at(0xF2) < 1) {
                s.raise(4);
                p.next();
            }
            break;
        case 4:
            i == 0 ? turn(0x5314, 0x5318, 0x531C, 0x532C) : turn(0x5320, 0x5324, 0x5328, 0x532C);
            p.run(0, 0x5330);
            if (p.half_at(0xF4) < 1) {
                s.raise(8);
                p.next();
            }
            break;
        case 5: fade = one; break;
        default: break;
        }
        p.project(sp);
        const u32 w = F{244.f}.bits, h = F{306.f}.bits, corners = sp + 0x40;
        const u32 face = s(0x24F0F0, {s(0x1E2FF8, {u32(s32(s16(rd16(ram, rd32(ram, 0x2A9420 + 4 * i) + 0x48))))})});
        const bool own = i == 1 && (face == 0xE || face == 0x12 || face == 0xC); // has a right-hand picture
        const u32 size[3] = {w, h, fade.bits};
        const u32 a[4] = {i, own ? 0x29u : 0x21u, corners, sp + 0x80};
        call(ram, 0x1F7D18, a, 4, size, 3);
        const u32 plain[3] = {w, h, kOne};
        const u32 b[4] = {2, 0x22, corners, s(0x24F120, {face})}; // the light behind it
        call(ram, 0x1F7D18, b, 4, plain, 3);
    }
}

void vs_force_picture(std::span<u8> ram, StepCall call, u32 sp) {
    const Screen s{ram, call};
    constexpr u32 kGlow = 0x357918, kGlowPhase = 0x35791C;
    const Panel p(s, 0);
    copy_colour(ram, sp + 0x80);
    F fade;
    const auto slide = [&] { p.f(0x90, s.wave(p.f(0xF8)) * F{1000.f} + F{}); };
    const auto turn = [&](u32 z, u32 alpha) {
        p.f(0x98, s.wave(p.f(0xFC)) * F{100.f} + s.constant(z));
        fade = s.wave(p.f(0xFC) + s.constant(alpha));
    };
    switch (p.state()) {
    case 0:
        p.next();
        p.f(0x90, F{1000.f});
        p.f(0x98, s.constant(0x5334));
        s.put(kGlow, one);
        s.put(kGlowPhase, s.constant(0x5338));
        p.f(0x84, F{});
        break;
    case 1:
        if (!p.starts())
            break;
        [[fallthrough]];
    case 2:
        slide();
        p.run(0x533C, 0);
        if (p.half_at(0xF2) < 5)
            p.slid();
        break;
    case 3:
        slide();
        turn(0x5340, 0x5344);
        p.run(0x5348, 0x534C);
        if (p.half_at(0xF2) < 1) {
            s.raise(4);
            p.next();
        }
        break;
    case 4:
        turn(0x5350, 0x5354);
        p.run(0, 0x5358);
        if (p.half_at(0xF4) < 1) {
            s.raise(8);
            p.next();
        }
        break;
    case 5: {
        fade = one;
        const u32 f[1] = {rd32(ram, kGlowPhase)};
        s.put(kGlow, (F::raw(call(ram, 0x297B30, nullptr, 0, f, 1)) + one) * half + half);
        if (s.runs())
            s.put(kGlowPhase, s.get(kGlowPhase) + s.constant(0x535C));
        break;
    }
    default: break;
    }
    p.project(sp);
    for (u32 k = 0; k < 2; k++) {
        const u32 a[4] = {k, 0x21 + k, sp + 0x40, sp + 0x80};
        const u32 f[3] = {F{424.f}.bits, F{240.f}.bits, k == 0 ? fade.bits : rd32(ram, kGlow)};
        call(ram, 0x1F7D18, a, 4, f, 3);
    }
}

} // namespace t4r::fight
