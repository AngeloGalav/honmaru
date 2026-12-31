#include "gs/hides.h"

#include <cmath>
#include <utility>

#include "base/bytes.h"

namespace t4r::gs {

namespace {
struct D3 {
    double x, y, z;
};
D3 sub(D3 a, D3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
double dot(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
D3 cross(D3 a, D3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
} // namespace

// All the lines from an eye to a place on q fill the hull of the two, so p is before some of q where it meets that hull. A direction that has the two apart is looked for
// (Gilbert, Johnson and Keerthi's way, on the differences of their corners): one that is found is the proof; if there is none in so many steps they are said to meet.
bool hides(const float (&p)[3][3], const float (&q)[3][3], const EyeBox& eyes, float slack) {
    D3 a[3], b[3];
    const float mid[3] = {(p[0][0] + p[1][0] + p[2][0]) / 3, (p[0][1] + p[1][1] + p[2][1]) / 3, (p[0][2] + p[1][2] + p[2][2]) / 3};
    const auto from = [&](const float (&at)[3]) { return D3{double(at[0]) - mid[0], double(at[1]) - mid[1], double(at[2]) - mid[2]}; };
    for (u32 k = 0; k < 3; k++) {
        const D3 o = from(p[k]);
        const double l = std::sqrt(dot(o, o)), by = l > 2 * slack ? 1 - slack / l : 0.5;
        a[k] = {o.x * by, o.y * by, o.z * by}, b[k] = from(q[k]);
    }
    const D3 low = from(eyes.low), high = from(eyes.high);
    const auto far = [&](D3 d) {
        D3 x = a[0], y = b[0];
        for (u32 k = 1; k < 3; k++)
            if (dot(a[k], d) > dot(x, d))
                x = a[k];
        for (u32 k = 1; k < 3; k++)
            if (dot(b[k], d) < dot(y, d))
                y = b[k];
        if (const D3 corner = {d.x < 0 ? high.x : low.x, d.y < 0 ? high.y : low.y, d.z < 0 ? high.z : low.z}; dot(corner, d) < dot(y, d)) // the box's
            y = corner;
        return sub(x, y);
    };
    D3 s[4], d = sub(a[0], b[0]);
    int n = 0;
    for (u32 turn = 0; turn < 24; turn++) {
        const D3 v = far(d);
        if (dot(v, d) < 0)
            return false;
        s[n++] = v;
        const D3 o = {-v.x, -v.y, -v.z};
        if (n == 1) {
            d = o;
        } else if (n == 2) {
            const D3 ab = sub(s[0], v);
            if (dot(ab, o) > 0)
                d = cross(cross(ab, o), ab);
            else
                s[0] = v, n = 1, d = o;
        } else if (n == 3) {
            const D3 ab = sub(s[1], v), ac = sub(s[0], v), up = cross(ab, ac);
            const bool past_ac = dot(cross(up, ac), o) > 0, past_ab = dot(cross(ab, up), o) > 0;
            if (past_ac && dot(ac, o) > 0)
                s[1] = v, n = 2, d = cross(cross(ac, o), ac);
            else if ((past_ac || past_ab) && dot(ab, o) > 0)
                s[0] = s[1], s[1] = v, n = 2, d = cross(cross(ab, o), ab);
            else if (past_ac || past_ab)
                s[0] = v, n = 1, d = o;
            else if (dot(up, o) > 0)
                d = up;
            else
                std::swap(s[0], s[1]), d = {-up.x, -up.y, -up.z};
        } else {
            const D3 A = s[3], B = s[2], C = s[1], D = s[0]; // A is the new one, so what lies past one of its three faces
            const auto out = [&](D3 x, D3 y, D3 other) {
                const D3 up = cross(sub(x, A), sub(y, A));
                return dot(up, sub(other, A)) > 0 ? D3{-up.x, -up.y, -up.z} : up;
            };
            const auto keep = [&](D3 x, D3 y, D3 up) { // in the order in which the face shows that way
                const bool turned = dot(cross(sub(y, A), sub(x, A)), up) > 0;
                s[0] = turned ? x : y, s[1] = turned ? y : x, s[2] = A, n = 3, d = up;
            };
            if (const D3 f = out(B, C, D); dot(f, o) > 0)
                keep(B, C, f);
            else if (const D3 g = out(C, D, B); dot(g, o) > 0)
                keep(C, D, g);
            else if (const D3 h = out(D, B, C); dot(h, o) > 0)
                keep(D, B, h);
            else
                return true;
        }
        if (dot(d, d) < 1e-18)
            return true;
    }
    return true;
}

} // namespace t4r::gs
