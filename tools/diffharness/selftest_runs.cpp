// The rows of still models (core/gs/runs.h): whatever comes into view, each model of a picture is drawn once and where it stands.

#include "harness.h"

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "gs/runs.h"

namespace t4r::diff {

SELF_TEST(runs_grow, "rows that grow while the view jumps: every model drawn once, at its place") {
    constexpr u32 kModels = 24;
    constexpr float kStep = 100;
    const auto look = std::make_shared<const gs::Material>();
    std::vector<gs::Geometry::Model> all(kModels);
    std::shared_ptr<const gs::Mesh> first[3]; // most are the same few again, as lamps and posts are
    for (u32 k = 0; k < kModels; k++) {
        const auto mesh = std::make_shared<gs::Mesh>();
        mesh->id = gs::next_mesh_id();
        for (u32 c = 0; c < 3; c++) {
            gs::MeshCorner& at = mesh->corners.emplace_back();
            at = {c == 1 ? 10.f : 0.f, c == 2 ? 10.f : 0.f, 0, k, 0, 0, 0, 0};
            mesh->order.push_back(u16(c));
        }
        mesh->parts.resize(1), mesh->parts[0].count = 3, gs::make_boxes(*mesh);
        gs::Geometry::Model& m = all[k];
        if (k < 3)
            first[k] = mesh;
        m.mesh = k % 7 == 6 ? mesh : first[k % 3], m.looks = std::make_shared<const gs::Looks>(gs::Looks{look}), m.row = 1;
        for (u32 r = 0; r < 4; r++)
            for (u32 c = 0; c < 4; c++)
                m.at.clip[r][c] = r == c;
        m.at.clip[2][3] = 1, m.at.clip[3][3] = 5; // seen from some way off
        m.at.clip[3][0] = kStep * float(k);
    }
    gs::Runs runs;
    u32 wrong = 0, joined = 0, jumps = 0;
    std::vector<bool> shown(kModels);
    for (u32 picture = 0; picture < 20000; picture++) {
        if (picture % (6 + picture / 4000) == 0) { // another view: a stretch, some of it hidden
            const u32 from = ctx.rng.u32_() % kModels, to = from + 1 + ctx.rng.u32_() % (kModels - from);
            const u32 hidden = ctx.rng.u32_() % 4;
            for (u32 k = 0; k < kModels; k++)
                shown[k] = k >= from && k < to && ctx.rng.u32_() % 8 >= hidden;
            jumps++;
            if (picture % 1500 < 8) // and rows from nothing
                all[0].looks = std::make_shared<const gs::Looks>(gs::Looks{std::make_shared<const gs::Material>()});
        }
        std::vector<gs::Geometry::Model> list;
        for (u32 k = 0; k < kModels; k++)
            if (shown[k])
                list.push_back(all[k]);
        struct Sight {
            const std::vector<bool>& shown;
            float x;
            auto of(const gs::MeshBox& box) const {
                const long k = std::lround((x + box.mid[0] - 5) / kStep);
                return k >= 0 && k < long(kModels) && shown[size_t(k)] ? gs::PartSight::kAll : gs::PartSight::kNone;
            }
        };
        std::vector<u32> drawn(kModels);
        for (size_t k = 0; k < list.size();) {
            const auto f = runs.at(list, k, [&](const float (&clip)[4][4]) { return Sight{shown, clip[3][0]}; });
            if (!f.models) {
                drawn[size_t(std::lround(list[k++].at.clip[3][0] / kStep))]++;
                continue;
            }
            joined++;
            for (const gs::MeshPart& p : f.mesh->parts)
                for (u32 e = p.first; e < p.first + p.count; e += 3) {
                    const gs::MeshCorner& c = f.mesh->corners[f.mesh->order[e]];
                    const float x = (c.x + f.clip[3][0]) / kStep;
                    const long n = std::lround(x);
                    if (n < 0 || n >= long(kModels) || !shown[size_t(n)])
                        continue; // beside the picture: a row may have others there
                    if (std::fabs(x - float(n)) > 0.01f || c.rgba != all[size_t(n)].mesh->corners[0].rgba)
                        wrong++;
                    else
                        drawn[size_t(n)]++;
                }
            k += f.models;
        }
        for (u32 k = 0; k < kModels; k++)
            wrong += shown[k] && drawn[k] != 1;
        runs.frame();
    }
    ctx.expect_eq(0, wrong, [&] { return std::to_string(wrong) + " not drawn, twice, or elsewhere"; });
    ctx.expect_eq(1, joined > 1000, [&] { return "too few in rows: " + std::to_string(joined) + " in " + std::to_string(jumps) + " views"; });
}

} // namespace t4r::diff
