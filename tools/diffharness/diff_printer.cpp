// Differential tests for the formatted printer (core/fight/printer.cpp, docs/specs/text.md §3), on the
// user's save states (T4R_FIGHT_STATE).

#include "harness.h"
#include "state_run.h"

#include <algorithm>
#include <string>
#include <vector>

#include "fight/printer.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kFmt = 0x1EF0000, kStr = 0x1EF0400; // free RAM below the compared limit

u32 fb(float v) { return ps2f::from_host(v); }

void put_str(std::span<u8> ram, u32 at, const std::string& s) {
    for (size_t i = 0; i < s.size(); i++)
        ram[at + i] = u8(s[i]);
    ram[at + s.size()] = 0;
}

// Text: ASCII, now and then a double-byte character (lead 0x81..0x9F) or a newline.
std::string random_text(Rng& r, int n) {
    std::string s;
    for (int i = 0; i < n; i++) {
        const double p = r.uniform(0, 1);
        if (p < 0.08) {
            s += char(r.range(0x81, 0x9F));
            s += char(r.range(0x40, 0xFC));
        } else if (p < 0.12) {
            s += '\n';
        } else {
            const s32 ch = r.range(0x20, 0x7E);
            s += char(ch == '%' ? 'A' : ch);
        }
    }
    return s;
}

// One integer argument: small, large, negative, BCD edge (>= 10^8).
u32 random_int(Rng& r) {
    const double p = r.uniform(0, 1);
    if (p < 0.4)
        return u32(r.range(0, 999));
    if (p < 0.6)
        return u32(r.range(-99999, -1));
    if (p < 0.8)
        return u32(r.range(0, 0x7FFFFFFF));
    return u32(r.range(99999990, 100000010));
}

u32 random_float(Rng& r) {
    const double p = r.uniform(0, 1);
    if (p < 0.1)
        return r.chance(0.5) ? 0u : 0x80000000u;
    if (p < 0.4)
        return fb(r.uniform(-100, 100));
    if (p < 0.6)
        return fb(r.uniform(-1, 1) * 1e-6f);
    if (p < 0.7)
        return u32(r.range(0, 0x7FFFFFFF)) | (r.chance(0.5) ? 0x80000000u : 0);
    return fb(float(r.range(-99999999, 99999999)) / float(r.range(1, 1000)));
}

} // namespace

DIFF_TEST(text_printf, "fn_0022BAF8 vs t4r::fight::text_printf (save state)") {
    run_state(ctx, 0x22BAF8, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        std::vector<u32> args;
        std::string fmt;
        int strings = 0;
        const int parts = int(r.range(1, 8));
        for (int i = 0; i < parts && args.size() < 7; i++) {
            if (r.chance(0.35)) {
                fmt += random_text(r, int(r.range(1, 10)));
                continue;
            }
            fmt += '%';
            if (r.chance(0.3))
                fmt += '0';
            if (r.chance(0.15)) // wide fields: the %f width split clamps the fraction at 8 digits
                fmt += std::to_string(r.range(9, 12));
            else if (r.chance(0.4))
                fmt += std::to_string(r.range(1, 12));
            if (r.chance(0.3))
                fmt += "." + std::to_string(r.range(0, 10));
            static const char kConv[] = "ddDxbfscHVhvCPFA%%yq";
            const char conv = kConv[r.range(0, sizeof(kConv) - 2)];
            fmt += conv;
            switch (conv) {
            case 'd': case 'D': case 'x': case 'b':
                args.push_back(random_int(r));
                break;
            case 'f':
                args.push_back(random_float(r));
                break;
            case 's': {
                const u32 at = kStr + 0x80 * u32(strings++);
                std::string t = random_text(r, int(r.range(0, 12)));
                if (r.chance(0.15)) // ends on a lead byte: its NUL "trail" is copied, the read runs on
                    t += char(0x88);
                put_str(ram, at, t);
                ram[at + t.size() + 1] = 'Q', ram[at + t.size() + 2] = 0;
                args.push_back(at);
                break;
            }
            case 'c':
                args.push_back(u32(r.range(0x20, 0xFF)));
                break;
            case 'H': case 'V':
                args.push_back(u32(r.range(-20, 640)));
                break;
            case 'h': case 'v':
                args.push_back(u32(r.range(0, 30)));
                break;
            case 'C':
                args.push_back(u32(r.range(0, 30)));
                break;
            case 'F':
                args.push_back(u32(r.range(0, 8)));
                break;
            case 'A': case 'P':
                args.push_back(u32(r.range(0, 0x100)));
                break;
            default:
                break;
            }
        }
        if (r.chance(0.05)) // a trailing lead byte: the printer copies the terminator and reads on
            fmt += char(0x88);
        put_str(ram, kFmt, fmt);
        ram[kFmt + fmt.size() + 1] = 'Z', ram[kFmt + fmt.size() + 2] = 0;
        // The end state of the previous call: line start, position, colour, font.
        if (r.chance(0.7)) {
            wr16(ram, 0x357A44, u16(r.range(0, 600))), wr16(ram, 0x357A46, u16(r.range(0, 440)));
            wr16(ram, 0x357A48, u16(r.range(0, 600))), wr16(ram, 0x357A4A, u16(r.range(0, 440)));
            wr32(ram, 0x357A4C, u32(r.range(0, 24))), wr32(ram, 0x357A50, u32(r.range(0, 8)));
        }
        std::vector<u32> a{kFmt};
        a.insert(a.end(), args.begin(), args.end());
        while (a.size() < 8)
            a.push_back(random_int(r));
        return a;
    });
}

DIFF_TEST(text_frac_digits, "fn_0022B528 vs t4r::fight::text_frac_digits") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        u32 v = u32(r.next());
        if (r.chance(0.5)) // trailing zero nibbles
            v &= ~0u << (4 * r.range(0, 7));
        ctx.ee.reset();
        const CallResult o = ctx.ee.call(0x0022B528, {Arg::integer(s32(v))});
        ctx.expect_eq(o.v0.lo, u64(fight::text_frac_digits(v)), [&] { return "digits(" + std::to_string(v) + ")"; });
    }
}

DIFF_TEST(float_to_fixed, "fn_0022C180 vs t4r::fight::float_to_fixed") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        const u32 f = it % 2 ? random_float(r) : u32(r.next());
        ctx.ee.reset();
        const CallResult o = ctx.ee.call(0x0022C180, {Arg::fbits(f)});
        ctx.expect_eq(o.v0.lo, fight::float_to_fixed(f), [&] { return "fixed(" + std::to_string(f) + ")"; });
    }
}

} // namespace t4r::diff
