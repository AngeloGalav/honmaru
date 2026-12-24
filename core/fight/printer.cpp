// The formatted text printer, ported from docs/specs/text.md §3 (fn 0x22BAF8 and its helpers).

#include "fight/printer.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "fight/direct.h"

namespace t4r::fight {

namespace {

constexpr u32 kDigits = 0x31F1A0; // "0123456789ABCDEF"
constexpr u32 kState = 0x357A44;  // u16 line x, line y, x, y; u32 colour, font (the end state)

struct Out {
    std::span<u8> ram;
    StepCall call;
    [[gnu::always_inline]] u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call_near(call, ram, addr, a, f);
    }
};

s32 sb(std::span<u8> ram, u32 a) { return s32(s8(ram[a])); }

} // namespace

u64 float_to_fixed(u32 f) {
    const u32 e = (f >> 23) & 0xFF;
    u64 v = 0;
    if (e != 0) {
        v = (u64((f & 0x7FFFFF) | 0x800000) << 9) | 0x1FF;
        if (e < 0x7F) {
            v = (v >> ((0x7F - e) & 63)) + 1;
        } else {
            u32 s = e - 0x7F;
            if (!(s32(s) < 0x21))
                s = 0x20;
            const u64 mask = u64(s64(s32((1u << (s & 31)) - 1)));
            v = (v << (s & 63)) | mask;
        }
    }
    return (f & 0x80000000u) ? u64(0) - v : v;
}

u32 text_frac_digits(u32 v) {
    u32 n = 0, m = 0x0FFFFFFF;
    if (v == 0)
        return 0;
    do {
        v &= m;
        n++;
        m >>= 4;
    } while (v != 0);
    return n;
}

void text_put_number(std::span<u8> ram, u32 b, u32 n, StepCall call) {
    const Out c{ram, call};
    const u32 value = rd32(ram, n);
    s32 w = sb(ram, n + 6 + u32(sb(ram, n + 8)));
    if (!(w < 9))
        w = 8;
    const u32 digits = c(0x22B4F8, {value});
    s32 d = digits ? s32(digits) : 1;
    if (w == 0) {
        w = d;
    } else {
        if (sb(ram, n + 5) != 0)
            w = w - 1;
        if (sb(ram, n + 4) != 0 || w < d)
            d = w;
    }
    if (d < w) {
        s32 pad = w - d;
        if (sb(ram, n + 9) != 0)
            pad = pad << 2;
        for (s32 i = 0; i < pad; i++)
            c(0x22B750, {b, 0x20});
    }
    if (sb(ram, n + 5) != 0)
        c(0x22B750, {b, 0x2D});
    if (sb(ram, n + 9) == 0) {
        for (s32 s = (d - 1) << 2; s >= 0; s -= 4)
            c(0x22B750, {b, ram[kDigits + ((value >> (s & 31)) & 0xF)]});
    } else {
        for (s32 s = (d << 2) - 1; s >= 0; s--)
            c(0x22B750, {b, ram[kDigits + ((value >> (s & 31)) & 1)]});
    }
}

void text_put_fraction(std::span<u8> ram, u32 b, u32 n, StepCall call) {
    const Out c{ram, call};
    const u32 value = rd32(ram, n);
    s32 k = sb(ram, n + 6 + u32(sb(ram, n + 8)));
    if (k == 0)
        k = 1;
    if (!(k < 9))
        k = 8;
    for (u32 s = 0x1C; k > 0; s -= 4, k--)
        c(0x22B750, {b, ram[kDigits + ((value >> (s & 31)) & 0xF)]});
}

void text_printf(std::span<u8> ram, u32 fmt, const u32* a, u32 sp, StepCall call) {
    const Out c{ram, call};
    const u32 b = sp, N = sp + 0x120;
    for (u32 i = 1; i < 8; i++) // the varargs save area, as the original's sd of a1..a3, t0..t3
        wr32(ram, sp + 0x220 + 8 * i, a[i]), wr32(ram, sp + 0x224 + 8 * i, s32(a[i]) < 0 ? ~0u : 0u);
    wr32(ram, sp + 0x130, 0);
    c(0x22B6C0, {b});
    wr16(ram, b + 0xC, rd16(ram, kState)), wr16(ram, b + 0xE, rd16(ram, kState + 2));
    wr16(ram, b + 0x0, rd16(ram, kState + 4)), wr16(ram, b + 0x2, rd16(ram, kState + 6));
    c(0x22B768, {b, rd32(ram, kState + 8)});
    c(0x22B7A0, {b, rd32(ram, kState + 0xC)});
    c(0x22B7F0, {b, 0xFFF0});
    c(0x22B898, {b, 0x80});
    u32 arg = sp + 0x228;
    auto next = [&]() {
        arg += 8;
        return rd32(ram, arg - 8);
    };
    u32 s = fmt;
    u32 ch = ram[s++];
    int fp = 0;
    if (ch != 0) {
        for (;;) {
            if (fp == 1) {
                fp = 0;
                if (ch - 0x25 < 0x54) {
                    const u32 ptr = rd32(ram, sp + 0x130);
                    switch (ch) {
                    case '%':
                        c(0x22B750, {b, ch});
                        break;
                    case 'c':
                        c(0x22B750, {b, u32(u8(next()))});
                        break;
                    case 's': {
                        u32 p = next();
                        u32 x = ram[p++];
                        if (x == 0)
                            break;
                        bool trail = false;
                        for (;;) {
                            trail = c(0x1EC678, {x}) != 0 || trail;
                            for (;;) {
                                c(0x22B750, {b, x});
                                x = ram[p++];
                                if (!trail)
                                    break;
                                trail = false;
                            }
                            if (x == 0)
                                break;
                        }
                        break;
                    }
                    case '0':
                        if (s8(ram[ptr]) == 0) {
                            ram[N + 4] = 1;
                            fp = 1;
                            break;
                        }
                        [[fallthrough]];
                    case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8':
                    case '9':
                        fp = 1;
                        ram[ptr] = u8(s32(s8(ram[ptr])) * 10 + s32(ch) - 0x30);
                        break;
                    case '.':
                        wr32(ram, sp + 0x130, sp + 0x127);
                        ram[N + 8] = 1;
                        fp = 1;
                        break;
                    case 'D':
                        wr32(ram, N, c(0x22AFD0, {next()}));
                        c(0x22B8D0, {b, N});
                        break;
                    case 'd': {
                        u32 v = next();
                        if (s32(v) < 0) {
                            v = 0u - v;
                            ram[N + 5] = 1;
                        }
                        wr32(ram, N, c(0x22AFD0, {v}));
                        c(0x22B8D0, {b, N});
                        break;
                    }
                    case 'b':
                        ram[N + 9] = 1;
                        wr32(ram, N, next());
                        c(0x22B8D0, {b, N});
                        break;
                    case 'x':
                        wr32(ram, N, next());
                        c(0x22B8D0, {b, N});
                        break;
                    case 'f': {
                        u32 f = next();
                        if (ee::compare(f, 0) < 0) {
                            f = ee::sub(0, f);
                            ram[N + 5] = 1;
                        }
                        const u64 fx = float_to_fixed(f);
                        const u32 ip = c(0x22AFD0, {u32(s64(fx) >> 32)});
                        const u64 lo = fx & 0xFFFFFFFFull;
                        const u32 fp8 = c(0x22AFD0, {u32(s64(lo * 100000000ull) >> 32)});
                        s32 iw = s32(c(0x22B4F8, {ip}));
                        const u32 fw = c(0x22B528, {fp8});
                        if (iw == 0)
                            iw = 1;
                        s32 pw = 1;
                        if (sb(ram, N + 5) != 0)
                            iw = iw + 1;
                        if (fw != 0)
                            pw = s32(fw);
                        if (sb(ram, N + 8) != 0) {
                            const s32 w = sb(ram, N + 6);
                            if (w != 0 && iw < w)
                                iw = w;
                            pw = sb(ram, N + 7);
                        } else {
                            if (sb(ram, N + 6) == 0)
                                ram[N + 6] = 8;
                            const s32 w = s32(s8(u8(ram[N + 6] - 1)));
                            ram[N + 6] = u8(w);
                            if (iw + pw < w) {
                                pw = w - iw;
                                if (!(pw < 9)) {
                                    iw = iw - 8 + pw;
                                    pw = 8;
                                }
                            } else {
                                pw = iw < w ? w - iw : 0;
                            }
                        }
                        wr32(ram, N, ip);
                        ram[N + 6] = u8(iw);
                        ram[N + 4] = 0;
                        ram[N + 8] = 0;
                        c(0x22B8D0, {b, N});
                        c(0x22B750, {b, 0x2E});
                        ram[N + 7] = u8(pw);
                        ram[N + 8] = 1;
                        wr32(ram, N, fp8);
                        ram[N + 5] = 0;
                        ram[N + 4] = 1;
                        c(0x22BA58, {b, N});
                        break;
                    }
                    case 'H':
                        c(0x22B828, {b, next()});
                        break;
                    case 'V':
                        c(0x22B860, {b, next()});
                        break;
                    case 'h':
                        c(0x22B828, {b, next() * ram[b + 9]});
                        break;
                    case 'v':
                        c(0x22B860, {b, next() * ram[b + 0xA]});
                        break;
                    case 'C':
                        c(0x22B768, {b, next()});
                        break;
                    case 'P':
                        c(0x22B7F0, {b, next()});
                        break;
                    case 'F':
                        c(0x22B7A0, {b, next()});
                        break;
                    case 'A':
                        c(0x22B898, {b, next()});
                        break;
                    default:
                        break;
                    }
                }
            } else if (fp == 0) {
                if (ch == '\n') {
                    c(0x22B828, {b, u32(s32(s16(rd16(ram, b + 0xC))))});
                    c(0x22B860, {b, u32(s32(s16(rd16(ram, b + 0xE))) + ram[b + 0xA])});
                } else if (ch == '%') {
                    fp = 1;
                    ram[N + 6] = ram[N + 7] = ram[N + 8] = ram[N + 5] = ram[N + 9] = ram[N + 4] = 0;
                    wr32(ram, sp + 0x130, sp + 0x126);
                } else {
                    if (c(0x1EC678, {ch}) != 0)
                        fp = 2;
                    c(0x22B750, {b, ch});
                }
            } else if (fp == 2) {
                c(0x22B750, {b, ch});
                fp = 0;
            }
            ch = ram[s++];
            if (fp != 2 && ch == 0)
                break;
        }
    }
    c(0x22B6D0, {b});
    wr16(ram, kState, rd16(ram, b + 0xC)), wr16(ram, kState + 2, rd16(ram, b + 0xE));
    wr16(ram, kState + 4, rd16(ram, b + 0)), wr16(ram, kState + 6, rd16(ram, b + 2));
    wr32(ram, kState + 8, ram[b + 7]);
    wr32(ram, kState + 0xC, ram[b + 6]);
    c(0x22B6A0, {});
}

} // namespace t4r::fight
