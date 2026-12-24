#include "fight/direct.h"

#include "fight/vec4.h"

namespace t4r::fight::direct {

void mat_mul(std::span<u8> ram, u32 to, u32 m, u32 a) { // as the table's: vf9 keeps the first matrix's row 1, read before the product is stored
    const vec::V4 r1 = vec::load(ram, (m + 0x10) & ~15u);
    vec::mat_mul_to(ram, to, m, a);
    for (u32 l = 0; l < 4; l++)
        vu0_vf9()[l] = r1.v[l];
}
void vec_mat3(std::span<u8> ram, u32 to, u32 m, u32 v) { vec::vec_mat3_to(ram, to, m, v); }
void copy_m(std::span<u8> ram, u32 to, u32 from) { vec::copy_m(ram, to, from); }
void add4(std::span<u8> ram, u32 to, u32 a, u32 b) { vec::add4_to(ram, to, a, b); }
void sub4(std::span<u8> ram, u32 to, u32 a, u32 b) { vec::sub4_to(ram, to, a, b); }
void cross(std::span<u8> ram, u32 to, u32 a, u32 b) { vec::cross_vu_to(ram, to, a, b); }
u32 normalize3(std::span<u8> ram, u32 to, u32 from) { return vec::normalize3_to(ram, to, from); }
u32 dot3(std::span<u8> ram, u32 a, u32 b) { return vec::dot3(vec::load(ram, a), vec::load(ram, b)); }

} // namespace t4r::fight::direct
