#pragma once

// Whether one triangle can hide some of another from an eye that is somewhere in a box: what join_parts asks before two parts change places.

namespace t4r::gs {

struct EyeBox {
    float low[3], high[3];
};
// True where some eye of the box may have some of `p` before some of `q`, their sides aside; also where that could not be ruled out. `slack`: p counts as
// so much smaller at each corner, so that triangles that only touch do not hide each other.
bool hides(const float (&p)[3][3], const float (&q)[3][3], const EyeBox& eyes, float slack);

} // namespace t4r::gs
