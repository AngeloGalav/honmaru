// What hides what from a box of eyes (core/gs/hides.h), against lines drawn from many of them.

#include "harness.h"

#include <cmath>
#include <string>

#include "gs/hides.h"

namespace t4r::diff {

SELF_TEST(hides, "triangles before others from a box of eyes: no line that is drawn may say otherwise") {
    u32 no = 0, yes = 0, seen = 0;
    for (int it = 0; it < 4000; it++) {
        const auto r = [&](float size) { return (float(ctx.rng.u32_() & 0xFFFFFF) / 0x1000000 * 2 - 1) * size; };
        float p[3][3], q[3][3];
        gs::EyeBox eyes;
        const float far = it % 3 == 0 ? 3000.f : 400.f, big = it % 2 ? 300.f : 40.f;
        float a[3], b[3], e[3];
        for (u32 k = 0; k < 3; k++)
            a[k] = r(far), b[k] = r(far), e[k] = r(far);
        for (u32 k = 0; k < 3; k++) {
            const float half = std::fabs(r(it % 5 ? 300.f : 5.f));
            eyes.low[k] = e[k] - half, eyes.high[k] = e[k] + half;
            for (u32 c = 0; c < 3; c++)
                p[c][k] = a[k] + r(big), q[c][k] = b[k] + r(big);
        }
        const bool is = gs::hides(p, q, eyes, 0.01f);
        (is ? yes : no)++;
        bool met = false;
        for (u32 t = 0; t < 300 && !met; t++) {
            double eye[3], to[3], u = (ctx.rng.u32_() & 0xFFFF) / 65536.0, v = (ctx.rng.u32_() & 0xFFFF) / 65536.0;
            if (u + v > 1)
                u = 1 - u, v = 1 - v;
            for (u32 k = 0; k < 3; k++)
                eye[k] = eyes.low[k] + (eyes.high[k] - eyes.low[k]) * ((ctx.rng.u32_() & 0xFFFF) / 65536.0), to[k] = q[0][k] + u * (q[1][k] - q[0][k]) + v * (q[2][k] - q[0][k]) - eye[k];
            // Möller and Trumbore's meeting of a line and a triangle.
            double s[3], f[3], g[3], h[3], w[3];
            for (u32 k = 0; k < 3; k++)
                f[k] = double(p[1][k]) - p[0][k], g[k] = double(p[2][k]) - p[0][k], s[k] = eye[k] - p[0][k];
            const auto cross = [](const double (&x)[3], const double (&y)[3], double (&z)[3]) {
                for (u32 k = 0; k < 3; k++)
                    z[k] = x[(k + 1) % 3] * y[(k + 2) % 3] - x[(k + 2) % 3] * y[(k + 1) % 3];
            };
            const auto dot = [](const double (&x)[3], const double (&y)[3]) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
            cross(to, g, h), cross(s, f, w);
            const double all = dot(f, h);
            if (std::fabs(all) < 1e-9)
                continue;
            const double x = dot(s, h) / all, y = dot(to, w) / all, at = dot(g, w) / all;
            met = x > 0.01 && y > 0.01 && x + y < 0.99 && at > 0.001 && at < 0.999;
        }
        seen += met;
        ctx.expect_eq(1, is || !met, [&] { return "one that hides was missed " + std::to_string(it); });
    }
    ctx.expect_eq(1, no > 1000 && yes > 200 && seen * 2 > yes, [&] { return std::to_string(no) + " do not, " + std::to_string(yes) + " may, seen " + std::to_string(seen); });
}

} // namespace t4r::diff
