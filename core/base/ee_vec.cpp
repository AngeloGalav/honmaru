#include "base/ee_vec.h"

#if T4R_EE_VEC
namespace t4r::ee::v4 {

void rows(const u32* m, const u32* v, u32* to, u32 n) {
    const Q r[4] = {load(m), load(m + 4), load(m + 8), load(m + 12)};
    for (u32 k = 0; k < n; k++)
        store(to + 4 * k, rows(r, load(v + 4 * k)));
}

} // namespace t4r::ee::v4
#endif
