#include "platform/side.h"

namespace t4r {

Side& side() {
    T4R_THREAD_LOCAL Side one;
    return one;
}

} // namespace t4r
