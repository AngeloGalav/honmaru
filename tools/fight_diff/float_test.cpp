// The game's floats (base/ee_float.h without T4R_EXACT) against the console's, all the same bits: sums and products by the slow functions,
// quotients and roots by the divider digit by digit. Operands as the game has them and odd ones; nothing near the largest numbers, which these floats don't have. No disc needed.
//   t4r_float_test [millions of rounds, default 20] [seed]

#include <cstdio>
#include <cstdlib>
#include <random>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "../ee_vec_test/divider.h"

using namespace t4r;

int main(int argc, char** argv) {
    const ee::Chopping chopping;
    const u64 rounds = u64(argc > 1 ? std::atoi(argv[1]) : 20) * 1000000;
    std::mt19937_64 any(argc > 2 ? std::atoi(argv[2]) : 1);
    constexpr u32 kEdge[] = {0, 0x80000000, 1, 0x7FFFFF, 0x807FFFFF, 0x800000, 0x3F800000, 0xBF800000, 0x3F000000, 0x3F7FFFFF, 0x3F800001, 0x4B800000};
    u64 wrong = 0, off = 0, tried = 0;
    for (u64 k = 0; k < rounds; k++) {
        const u64 w = any(), how = any();
        u32 a = u32(w), b = u32(w >> 32);
        if (how & 1) // near each other
            b = (b & 0x807FFFFF) | ((((a >> 23 & 255) + (how >> 1 & 63) - 31) & 255) << 23);
        if (!(how >> 8 & 15)) a = kEdge[(how >> 12) % std::size(kEdge)];
        if (!(how >> 16 & 15)) b = kEdge[(how >> 20) % std::size(kEdge)];
        if (!(how >> 24 & 7)) b &= 0xFFFF0000;
        if (!(how >> 27 & 7)) a &= 0xFFFFF000;
        const auto large = [](u32 x) { return (x >> 23 & 255) > 252; };
        if (large(a) || large(b))
            continue;
        tried++;
        const u32 sum = ee::add(a, b, ee::Round::Chop, nullptr), product = ee::mul(a, b, nullptr);
        if ((sum != ee::add(a, b) || (!large(product) && product != ee::mul(a, b))) && wrong++ < 5)
            std::printf("%08X %08X: sum %08X %08X, product %08X %08X\n", a, b, sum, ee::add(a, b), product, ee::mul(a, b));
        const u32 ea = a >> 23 & 255, eb = b >> 23 & 255, x = (a & 0x7FFFFF) | 0x800000, y = (b & 0x7FFFFF) | 0x800000, sign = (a ^ b) & 0x80000000;
        const int e = int(ea) - int(eb) + 126 + (x >= y);
        const u32 quotient = !eb || (ea && e > 254) ? sign | 0x7F7FFFFF : !ea || e <= 0 ? sign : sign | u32(e) << 23 | (divider::quotient(x, y) & 0x7FFFFF);
        const u32 root = ea ? (ea + 127) >> 1 << 23 | (divider::root(x, !(ea & 1)) & 0x7FFFFF) : 0;
        if ((quotient != ee::div(a, b) || root != ee::sqrt(a)) && off++ < 5)
            std::printf("%08X %08X: quotient %08X %08X, root %08X %08X\n", a, b, quotient, ee::div(a, b), root, ee::sqrt(a));
    }
    std::printf("%llu pairs: %llu sums or products wrong, %llu quotients or roots\n", (unsigned long long)tried, (unsigned long long)wrong, (unsigned long long)off);
    return wrong || off;
}
