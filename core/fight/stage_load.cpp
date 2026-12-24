// What the loader does with a stage's files (J8.5), ported from docs/specs/loader.md §9.

#include "fight/stage_load.h"
#include "fight/stage_walk.h"

#include <cstring>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kOne = 0x3F800000;
constexpr u32 kModel = 0xC0, kPart = 0xA0; // a stage model at run time, and its record in the file

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    // A block of the picture-independent areas (0x213E70).
    u32 room(u32 bytes, u32 tag, u32 align = 0x10) const { return (*this)(0x213E70, {2, bytes, tag, align}); }
};

u64 rd64(std::span<const u8> ram, u32 a) { return u64(rd32(ram, a + 4)) << 32 | rd32(ram, a); }
void wr64(std::span<u8> ram, u32 a, u64 v) {
    wr32(ram, a, u32(v));
    wr32(ram, a + 4, u32(v >> 32));
}
s32 half(std::span<const u8> ram, u32 a) { return s16(rd16(ram, a)); }
ee::F real(std::span<const u8> ram, u32 a) { return ee::F::raw(rd32(ram, a)); }
void put(std::span<u8> ram, u32 a, ee::F v) { wr32(ram, a, v.bits); }
void copy(std::span<u8> ram, u32 to, u32 from, u32 n) { std::memmove(ram.data() + to, ram.data() + from, n); }

void clear(std::span<u8> ram, u32 a, u32 n) { std::memset(ram.data() + a, 0, n); }

// An offset in a file becomes an address; 0 stays "none".
void relocate(std::span<u8> ram, u32 at, u32 base) {
    if (const u32 v = rd32(ram, at))
        wr32(ram, at, v + base);
}

// A file of texture lists: n pairs, each to a table of n pairs. Every offset becomes an address.
void relocate_lists(std::span<u8> ram, u32 file) {
    const s32 n = s32(rd32(ram, file));
    for (s32 i = 0; i < n; i++)
        wr32(ram, file + 4 + 8 * u32(i), rd32(ram, file + 4 + 8 * u32(i)) + file);
    for (u32 i = 0; i < rd32(ram, file); i++) {
        const u32 table = rd32(ram, file + 4 + 8 * i);
        const s32 m = s32(rd32(ram, table));
        for (s32 k = 0; k < m; k++)
            wr32(ram, table + 4 + 8 * u32(k), rd32(ram, table + 4 + 8 * u32(k)) + table);
    }
}

// The pictures of all lists, the first of each not counted.
u32 list_frames(std::span<const u8> ram, u32 file) {
    u32 n = 0;
    for (u32 i = 0; i < rd32(ram, file); i++)
        n += rd32(ram, rd32(ram, file + 4 + 8 * i)) - 1;
    return n;
}

} // namespace

// ---- the models (§9.1) ---------------------------------------------------------------------------------------

namespace {

constexpr u32 kNext = 0x3579B8, kLate = 0x1B34900; // the next model's number; the list of the late models

// What single models of three stages get besides their file: draw flags, distances, a matrix undone.
// Returns the matrix (at `matrix`) the model's vertices go through, or 0.
u32 stage_model_quirk(std::span<u8> ram, const Out& out, u32 stage, s32 id, u32 part, u32 matrix) {
    constexpr u32 k1000 = 0x447A0000, k2000 = 0x44FA0000, k3600 = 0x45610000, k4000 = 0x457A0000;
    constexpr u32 kM900 = 0xC4610000, kM1000 = 0xC47A0000, kQuarter = 0x3E800000, kMinusHalf = 0xBF000000;
    const auto t = [&](u32 at) { return rd32(ram, at); };
    const auto fog = [&](u32 a, u32 b, u32 on) { out(0x20E868, {part, on}, {a, b}); };
    const auto far_end = [&](u32 a, u32 b, u32 on) { out(0x20E918, {part, on}, {a, b}); };
    const auto fade = [&](u32 a, u32 b, u32 c, u32 d) { out(0x20E8D8, {part, 1}, {a, b, c, d}); };
    // The model turned about a point: its matrix, then the one that undoes it.
    const auto turned = [&](u32 point, bool rigid) {
        out(0x20E670, {part, point});
        out(rigid ? 0x20E6B8 : 0x20E720, {part, matrix, point + 0x10});
        return matrix;
    };
    if (stage == 4) {
        if (id == 0xBE)
            out(0x20E838, {part, 1});
        else if (id == 0x113 || id == 0x118 || id == 0x119)
            out(0x20E7D8, {part, 1});
        else if (id == 0x1A4 || id == 0x1A5)
            out(0x20E808, {part, 1});
        return 0;
    }
    if (stage == 3) {
        u32 from = k2000;
        switch (id) {
        case 0x1D3:
        case 0x1D5:
            fog(0, 0, 0);
            from = k1000;
            break;
        case 0x1D7:
        case 0x1D8:
            from = k1000;
            break;
        case 0x1E4:
        case 0x1E7:
        case 0x1E8:
        case 0x1E9:
            break;
        case 0x218:
            fade(t(0x355460), 0, kOne, t(0x355464));
            return 0;
        case 0x21E:
            fade(t(0x355468), 0, kOne, t(0x35546C));
            return 0;
        case 0x276:
            fade(t(0x355470), 0, kOne, 0x43960000); // 300
            return 0;
        default:
            return 0;
        }
        fade(from, 0, kOne, k2000);
        out(0x20E8A0, {part, 1}, {t(0x35545C), k2000});
        return 0;
    }
    if (stage != 10)
        return 0;
    const auto near_only = [&](u32 at) {
        fog(0, 0, 0);
        far_end(0, 0, 0);
        fade(t(at), kM1000, kQuarter, k1000);
        return 0u;
    };
    const auto standing = [&](u32 at, u32 point) {
        fog(0, 0, 0);
        far_end(t(at), 0, 1);
        return turned(point, true);
    };
    const auto leaning = [&](u32 point) {
        const u32 m = turned(point, false);
        far_end(k3600, 0, 1);
        fog(0, 0, 0);
        return m;
    };
    const auto glowing = [&](u32 at) {
        out(0x20E7D8, {part, 1});
        fog(t(at), kMinusHalf, 1);
        far_end(k3600, 0, 1);
        return 0u;
    };
    switch (id) {
    case 0x6F: fade(k2000, t(0x355474), kOne, k1000); return 0;
    case 0x70: fade(k2000, t(0x355478), kOne, k1000); return 0;
    case 0x72: return near_only(0x35547C);
    case 0x73: return near_only(0x355480);
    case 0x76:
    case 0x83:
    case 0x84: fade(k4000, kM900, kOne, k1000); return 0;
    case 0x77: {
        const u32 m = turned(0x2C7F90, false);
        fade(k4000, kM900, kOne, k1000);
        return m;
    }
    case 0x7C: fade(k2000, t(0x355484), kOne, k1000); return 0;
    case 0x7D: fade(k2000, t(0x355488), kOne, k1000); return 0;
    case 0x7F: return near_only(0x35548C);
    case 0x80: return near_only(0x355490);
    case 0x8F: return standing(0x355494, 0x2C7FB0);
    case 0x92: return standing(0x355498, 0x2C8000);
    case 0x94: return turned(0x2C8050, true);
    case 0x97: return standing(0x35549C, 0x2C80A0);
    case 0xA0: return leaning(0x2C80F0);
    case 0xA1: return leaning(0x2C8110);
    case 0xA4: return standing(0x3554A0, 0x2C8170);
    case 0xA5: return glowing(0x3554A4);
    case 0xAB: return leaning(0x2C8130);
    case 0xAC: return leaning(0x2C8150);
    case 0xAF: return standing(0x3554A8, 0x2C81C0);
    case 0xB0: return glowing(0x3554AC);
    default: return 0;
    }
}

// The models of a file that belong together (the same number, one after another): their count, where each
// group starts, and each model's parent in its group.
void stage_model_groups(std::span<u8> ram, const Out& out, u32 parts, u32 models, s32 n, u32 index) {
    constexpr u32 kGroups = 0x1B348E0; // {groups, members, counts, member list, group starts}
    const auto each_run = [&](auto&& run) {
        s32 last = 0;
        for (s32 i = 0; i < n;) {
            const s32 id = half(ram, parts + kPart * u32(i) + 0x8C);
            if (id == last || id == 0) {
                i++;
                continue;
            }
            s32 end = i + 1;
            while (end < n && half(ram, parts + kPart * u32(end) + 0x8C) == id)
                end++;
            run(i, end);
            last = id;
            i = end;
        }
    };
    u32 groups = 0, members = 0;
    each_run([&](s32 from, s32 end) {
        groups++;
        members += u32(end - from);
    });
    wr32(ram, kGroups, groups);
    wr32(ram, kGroups + 4, members);
    wr32(ram, kGroups + 8, out.room(4 * groups, index + 0x40006));
    wr32(ram, kGroups + 0xC, out.room(4 * rd32(ram, kGroups + 4), index + 0x40009));
    wr32(ram, kGroups + 0x10, out.room(4 * groups, index + 0x4000C));
    u32 counts = rd32(ram, kGroups + 8), member = rd32(ram, kGroups + 0xC), starts = rd32(ram, kGroups + 0x10);
    each_run([&](s32 from, s32 end) {
        wr32(ram, starts, member);
        for (s32 i = from; i < end; i++, member += 4) {
            wr32(ram, member, models + kModel * u32(i));
            const u32 parent = parts + kPart * u32(i) + 0x9C;
            const u32 k = rd32(ram, parent);
            wr32(ram, parent, k == 0xFFFFFFFF ? 0 : rd32(ram, rd32(ram, starts) + 4 * k));
        }
        wr32(ram, counts, u32(end - from));
        starts += 4;
        counts += 4;
    });
}

} // namespace

void stage_models_load(std::span<u8> ram, StepCall call, u32 file) {
    stage_objects_anew();
    const Out out{ram, call};
    wr32(ram, kNext, 1);
    wr32(ram, kLate + 0xC4, kLate);
    wr32(ram, kLate + 0x8C, 0);
    wr32(ram, kLate + 0xC0, kLate);
    wr32(ram, kLate + 0x88, 0);
    out(0x209170);
    const s32 n = s32(out(0x257D70, {file}));
    for (u32 i = 0; s32(i) < n; i++) {
        const u32 rig = 0x1B348D0 + 4 * i;
        if (out(0x257D78, {i, file}) == 0) {
            wr32(ram, rig, 0);
            continue;
        }
        const u32 block = out(0x257D48, {i, file});
        out(0x20EA88, {rd32(ram, rig), block, 2, 0, i});
    }
}

void stage_rig_build(std::span<u8> ram, StepCall call, u32 rig, u32 file, u32 grouped, u32 index, u32 sp) {
    const Out out{ram, call};
    if (ram[file + 0x10] != 0) // done before
        return;
    stage_objects_anew();
    out(0x209828, {file});
    const s32 n = s32(rd32(ram, file + 0x7C));
    const u32 parts = rd32(ram, file + 0x80), textures = rd32(ram, file + 0x84);
    wr32(ram, rig + 0x80, file);
    wr32(ram, rig + 0x230, u32(n));
    const u32 models = out.room(u32(n) * kModel, index + 0x40001);
    wr32(ram, rig + 0x234, models);
    for (u32 side = 0; side < 2; side++) { // the two draw lists, empty
        const u32 list = rig + 0x90 + 0xD0 * side;
        wr32(ram, list + 0xC4, list);
        wr32(ram, list + 0x8C, 0);
        wr32(ram, list + 0xC0, list);
        wr32(ram, list + 0x88, 0);
    }
    const u32 texture_base = rd32(ram, rig + 0x238);
    for (s32 i = 0; i < n; i++) {
        const u32 m = models + kModel * u32(i), part = parts + kPart * u32(i);
        const u32 id = rd32(ram, kNext);
        wr32(ram, kNext, id + 1);
        wr32(ram, m + 0xA0, id);
        wr32(ram, m + 0x84, part);
        wr32(ram, m + 0x8C, 0);
        wr32(ram, m + 0x88, 0);
        const u32 stage = out(0x197A98);
        const u32 matrix = stage_model_quirk(ram, out, stage, s32(rd32(ram, m + 0xA0)), rd32(ram, m + 0x84), sp);
        out(0x20E950, {m, part, models});
        wr32(ram, m + 0x9C, 0);
        wr32(ram, m + 0x70, rd32(ram, part + 0xC));
        wr32(ram, m + 0x74, kOne);
        wr32(ram, m + 0x78, 0);
        wr32(ram, m + 0x7C, 0);
        wr32(ram, m + 0x98, rd32(ram, textures + 4 * u32(i)));
        ram[m + 0xA5] = u8(rd32(ram, 0x3569E0 + 4 * ram[part + 0x90]));
        wr32(ram, m + 0x80, texture_base);
        ram[m + 0xA6] = u8((rd32(ram, part + 0x50) >> 11 ^ 1) & 1);
        out(0x20E9E8, {part, m});
        out(0x209E00, {m, 0, matrix, 0});
        if (rd32(ram, 0x3569E8) != 0) // the stage's marked model: its four corners into the world
            for (u32 k = 0; k < 4; k++)
                out(0x1D5750, {0x1B349D0 + 16 * k, m, 0x1B349D0 + 16 * k});
        const s32 side = s8(ram[m + 0xA5]);
        if (side == 1 || (rd32(ram, rd32(ram, m + 0x84) + 0x50) & 0x80) == 0) {
            const u32 list = rig + 0x90 + u32(side * 0xD0);
            wr32(ram, rd32(ram, list + 0xC0) + 0x8C, m);
            wr32(ram, list + 0xC0, m);
            wr32(ram, m + 0x8C, 0);
        } else {
            wr32(ram, m + 0x8C, rd32(ram, kLate + 0x8C));
            wr32(ram, kLate + 0x8C, m);
        }
    }
    if (grouped == 0)
        stage_model_groups(ram, out, parts, models, n, index);
}

// ---- the colliders (§9.2) ------------------------------------------------------------------------------------

namespace {

// A moving collider's shape at run time: its bytes, 0 for the kinds that stay as they are in the file.
u32 shape_bytes(std::span<const u8> ram, u32 object) {
    const u32 shape = rd32(ram, object + 0x44);
    switch (rd32(ram, object + 0x40)) {
    case 3: return rd32(ram, shape + 0x10) * 0x50 + 0xC0;
    case 9: return rd32(ram, shape) * 0x50 + 0xB0;
    default: return 0;
    }
}

ee::F lane(ee::F a, ee::F x, ee::F b, ee::F y, ee::F c, ee::F z, ee::F d) {
    return ee::madd(ee::madd(ee::madd(a * x, b, y), c, z), d, ee::F::raw(kOne));
}

// The shape in the world: the object's place, then the list's boxes, five points each.
void shape_build(std::span<u8> ram, const Out& out, u32 object, u32 body) {
    const u32 kind = rd32(ram, object + 0x40), shape = rd32(ram, object + 0x44);
    if (kind == 3 || kind == 9) {
        out(0x201338, {body, rd16(ram, object + 0x48)});
        copy(ram, body + 0x50, object + 0x60, 0x10);
        copy(ram, body + 0x60, object, 0x40);
        if (kind == 3) {
            wr32(ram, body + 0xA0, rd32(ram, shape));
            out(0x20E100, {body + 0xB0, shape + 0x10});
        } else {
            out(0x20E100, {body + 0xA0, shape});
        }
    }
    ee::F place[4];
    place[3] = real(ram, body + 0x5C); // w stays the shape's own
    for (u32 k = 0; k < 3; k++)
        place[k] = lane(real(ram, object + 4 * k), real(ram, body + 0x50), real(ram, object + 0x10 + 4 * k),
                        real(ram, body + 0x54), real(ram, object + 0x20 + 4 * k), real(ram, body + 0x58),
                        real(ram, object + 0x30 + 4 * k));
    for (u32 k = 0; k < 4; k++)
        put(ram, object + 0x60 + 4 * k, place[k]);
    if (kind != 3 && kind != 9)
        return;
    const u32 from = kind == 3 ? shape + 0x10 : shape, to = body + (kind == 3 ? 0xB0 : 0xA0);
    for (u32 i = 0; s32(i) < s32(rd32(ram, to)); i++)
        for (u32 p = 1; p <= 5; p++)
            out(0x1D5750, {from + 0x50 * i + 0x10 * p, object, to + 0x50 * i + 0x10 * p});
}

} // namespace

void stage_boxes_load(std::span<u8> ram, StepCall call, u32 file, s32 which, u32 kind) {
    const Out out{ram, call};
    const u32 entry = 0x2C6E88 + 12 * u32(which);
    wr32(ram, 0x2C6EA4, 0);
    wr32(ram, entry, 0);
    wr32(ram, entry + 8, 0);
    if (file == 0 || which < 0 || which >= 2 || ram[file + 0x10] != 0)
        return;
    for (u32 at : {0x30, 0x38, 0x40, 0x48, 0x50, 0x58, 0x60, 0x68, 0x70, 0x78, 0x7C, 0x84, 0x8C, 0x94})
        relocate(ram, file + at, file);
    const u32 faces = rd32(ram, file + 0x38);
    for (u32 i = 0; i < rd32(ram, file + 0x34); i++) {
        relocate(ram, faces + 0x60 * i + 0x44, file);
        relocate(ram, faces + 0x60 * i + 0x54, file);
    }
    // The moving colliders: room for every shape, then the shapes.
    const u32 objects = rd32(ram, file + 0x40);
    u32 bytes = 0;
    for (u32 i = 0; i < rd32(ram, file + 0x3C); i++) {
        relocate(ram, objects + 0x80 * i + 0x54, file);
        relocate(ram, objects + 0x80 * i + 0x44, file);
        bytes += shape_bytes(ram, objects + 0x80 * i);
    }
    if (bytes != 0) {
        u32 body = out.room(bytes, u32(which) + 0x40056);
        const u32 n = rd32(ram, file + 0x3C);
        for (u32 i = 0; i < n; i++) {
            const u32 object = objects + 0x80 * i;
            wr32(ram, object + 0x70, body);
            shape_build(ram, out, object, body);
            body += shape_bytes(ram, object);
        }
    }
    // The cells' lists of faces: each a ring of nodes from one block.
    const u32 cells = rd32(ram, file + 0x74);
    u32 total = 0, list = rd32(ram, file + 0x7C);
    for (u32 i = 0; i < cells; i++) {
        total += rd16(ram, list);
        list += 2 * rd16(ram, list) + 2;
    }
    u32 nodes = out.room(total * 12, u32(which) + 0x40054, 4);
    list = rd32(ram, file + 0x7C);
    for (u32 i = 0; i < cells; i++) {
        const u32 n = rd16(ram, list), at = rd32(ram, file + 0x78) + 4 * i;
        const u32 ring = rd32(ram, at) + file;
        wr32(ram, at, ring);
        if (ring != 0) {
            wr32(ram, ring + 4, ring);
            wr32(ram, ring + 8, ring);
            wr32(ram, ring + 0x14, ring + 0xC);
            wr32(ram, ring + 0x10, ring + 0xC);
            wr32(ram, ring + 0x18, 0);
        }
        if (nodes != 0)
            wr32(ram, nodes, n);
        out(0x20AFD8, {ring, n, nodes});
        for (u32 k = 0; k < n; k++) {
            const u32 owner = rd32(ram, at), node = rd32(ram, owner + 0x10); // the first free one
            const u32 next = rd32(ram, node + 4), before = rd32(ram, node + 8);
            wr32(ram, before + 4, next);
            wr32(ram, next + 8, before);
            wr32(ram, node, faces + 0x60 * rd16(ram, list + 2 + 2 * k));
            wr32(ram, node + 4, owner);
            wr32(ram, node + 8, rd32(ram, owner + 8));
            wr32(ram, rd32(ram, owner + 8) + 4, node);
            wr32(ram, owner + 8, node);
        }
        list += 2 * n + 2;
        nodes += 12 * n;
    }
    wr32(ram, entry, file);
    wr32(ram, entry + 8, rd32(ram, file + 0x30));
    wr32(ram, entry + 4, kind);
    ram[file + 0x10] = 1;
}

// ---- the lights (§9.3) ---------------------------------------------------------------------------------------

void stage_lights_load(std::span<u8> ram, StepCall call, u32 file) {
    const Out out{ram, call};
    constexpr u32 kHead = 0x1B21900;                     // {a clear colour given, the file, per kind {lights, ambients}}
    constexpr u32 kBuffers = 0x1B21790, kBuffer = 0x50;  // two, the frame's and the one being drawn
    constexpr u32 kGroups[2] = {0x1B21770, 0x1B21830};   // the lights of kinds 1 and 3
    constexpr u32 k255 = 0x437F0000;
    const auto as_set = [&](u32 to, u32 from, u32 w) {
        out(0x206960, {to, from});
        wr32(ram, to + 0xC, w);
    };
    wr32(ram, kHead, 0);
    wr32(ram, kHead + 4, file);
    out(0x206860, {file, file, 6});
    const u32 lights = rd32(ram, file + 0x3C), ambients = rd32(ram, file + 0x48);
    const s32 n_lights = s32(rd32(ram, file + 0x38)), n_ambients = s32(rd32(ram, file + 0x44));
    u32 count[4] = {}, more[4] = {}, held[3] = {}; // lights, ambients by kind; the lights tied to a fighter
    for (s32 i = 0; i < n_lights; i++) {
        const u32 l = lights + 0x30 * u32(i), kind = ram[l + 0x2E], who = ram[l + 0x2F];
        if (kind < 4)
            count[kind]++;
        if (kind == 0 && out(0x206B40, {who}) != 0)
            held[who - 1]++;
    }
    for (s32 i = 0; i < n_ambients; i++)
        if (const u32 kind = ram[ambients + 0x20 * u32(i) + 0x1E]; kind < 4)
            more[kind]++;
    wr32(ram, kHead + 8, count[0] < 3 ? 3 : count[0]);
    wr32(ram, kHead + 0xC, more[0]);
    wr32(ram, kHead + 0x10, count[1]);
    wr32(ram, kHead + 0x14, more[1]);
    wr32(ram, kHead + 0x18, count[3]);
    wr32(ram, kHead + 0x1C, more[3]);
    for (u32 i = 0; i < 2; i++) {
        const u32 b = kBuffers + kBuffer * i;
        wr32(ram, b + 0xC, out.room(rd32(ram, kHead + 8) << 6, i + 0x20004));
        wr32(ram, b + 4, out.room(0x90, i + 0x20006));
        for (u32 k = 0; k < 3; k++)
            wr32(ram, b + 0x20 + 4 * k, out.room(held[k] * 2, (i * 3 + k + 8) | 0x20000));
    }
    for (u32 i = 0; i < 2; i++) {
        const u32 b = kBuffers + kBuffer * i;
        wr32(ram, b + 8, out.room(more[0] * 0x30, i + 0x20000));
        wr32(ram, b, out.room(0x20, i + 0x20002));
    }
    for (u32 g = 0; g < 2; g++) {
        const u32 at = kGroups[g], n = count[g ? 3 : 1], m = more[g ? 3 : 1], tag = 0x2000E + 3 * g;
        wr32(ram, at, 0);
        wr32(ram, at + 0x14, 0);
        // Kind 3 asks for no empty blocks.
        wr32(ram, at + 4, g && n == 0 ? 0 : out.room(n << 4, tag));
        wr32(ram, at + 8, g && n == 0 ? 0 : out.room(n << 4, tag + 1));
        wr32(ram, at + 0x10, g && m == 0 ? 0 : out.room(m << 4, tag + 2));
        wr32(ram, at + 0x18, 0);
        wr32(ram, at + 0x1C, 0);
    }
    for (u32 i = 0; i < 2; i++) {
        const u32 b = kBuffers + kBuffer * i;
        wr32(ram, b + 0x10, 0);
        wr32(ram, b + 0x14, 0);
        for (u32 k = 0; k < 3; k++)
            wr16(ram, b + 0x18 + 2 * k, u16(held[k]));
    }
    for (s32 i = 0; i < n_ambients; i++) {
        const u32 l = ambients + 0x20 * u32(i), kind = ram[l + 0x1E];
        if (kind == 0) {
            const u32 at = rd32(ram, kBuffers + 0x14) * 0x30;
            for (u32 b = kBuffers; b < kBuffers + 2 * kBuffer; b += kBuffer) {
                as_set(rd32(ram, b + 8) + at, l + 0x10, kOne);
                as_set(rd32(ram, b + 8) + at + 0x10, l, kOne);
                wr32(ram, b + 0x14, rd32(ram, b + 0x14) + 1);
            }
        } else if (kind == 1 || kind == 3) {
            const u32 g = kGroups[kind == 3], k = rd32(ram, g + 0x1C);
            as_set(rd32(ram, g + 0x10) + 16 * k, l + 0x10, kOne);
            wr32(ram, g + 0x1C, k + 1);
        }
    }
    u32 tied[2][3] = {};
    for (s32 i = 0; i < n_lights; i++) {
        const u32 l = lights + 0x30 * u32(i), kind = ram[l + 0x2E];
        if (kind == 0) {
            const u32 index = rd32(ram, kBuffers + 0x10), who = ram[l + 0x2F];
            for (u32 k = 0; k < 2; k++) {
                const u32 b = kBuffers + kBuffer * k, to = rd32(ram, b + 0xC) + 0x40 * index;
                as_set(to + 0x10, l + 0x10, 0);
                as_set(to, l + 0x20, 0);
                out(0x1D4DB8, {to, to}, {k255});
                as_set(to + 0x20, l, kOne);
                wr16(ram, to + 0x3E, u16(who));
                if (out(0x206B40, {who}) != 0)
                    wr16(ram, rd32(ram, b + 0x20 + 4 * (who - 1)) + 2 * tied[k][who - 1]++, u16(index));
                wr32(ram, b + 0x10, rd32(ram, b + 0x10) + 1);
            }
        } else if (kind == 1 || kind == 3) {
            const u32 g = kGroups[kind == 3], k = rd32(ram, g + 0x18), colour = rd32(ram, g + 8) + 16 * k;
            as_set(rd32(ram, g + 4) + 16 * k, l + 0x10, 0);
            as_set(colour, l + 0x20, 0);
            if (kind == 3)
                out(0x1D4DB8, {colour, colour}, {k255});
            wr32(ram, g + 0x18, k + 1);
        } else if (kind == 4) {
            out(0x206960, {0x1B218F0, l + 0x10});
            wr32(ram, kHead, 1);
            wr32(ram, 0x1B218FC, 0);
        }
    }
}

// ---- the stage's own chains (§9.4) ---------------------------------------------------------------------------

void stage_chains_load(std::span<u8> ram, StepCall call, u32 file, u32 sp) {
    const Out out{ram, call};
    const s32 n = s32(out(0x257D70, {file}));
    for (u32 i = 0; s32(i) < n; i++) {
        if (i >= 0x20) {
            out(0x215510, {3, 5});
            return;
        }
        const u32 slot = 0x1D42AF0 + 12 * i;
        if (s32(out(0x257D78, {i, file})) < 1) {
            wr32(ram, slot, 0);
            continue;
        }
        const u32 model = out(0x257D48, {i, file});
        out(0x2566E8, {model, rd32(ram, slot + 8), sp, sp + 4, 0, 0});
        wr32(ram, slot, model);
    }
}

// ---- the links and the repeated models (§9.5) ----------------------------------------------------------------

void stage_links_load(std::span<u8> ram, StepCall call, u32 file, u32 which, u32 kind) {
    const Out out{ram, call};
    wr32(ram, 0x1B33B08 + 8 * which, file);
    if (ram[file + 0x10] == 0)
        out(0x20CA58, {file, kind, which, 0x1B33B0C + 8 * which});
}

void stage_links_relocate(std::span<u8> ram, StepCall call, u32 file, u32 kind, u32 which, u32 to) {
    const Out out{ram, call};
    out(0x20C6A8, {file, kind, which, to});
    if (which == 2)
        out(0x20C730, {file, 2, to});
    ram[file + 0x10] = 1;
}

void stage_links_resolve(std::span<u8> ram, StepCall call, u32 file, u32 which, u32 to) {
    const Out out{ram, call};
    const u32 rigs = out(0x20E4E8);
    u32 total = 0;
    // A link of type 2 or 3 names a model: the first of the three rigs that has it.
    const auto model = [&](s32 id) {
        for (u32 r = 0; r < 3; r++) {
            const u32 rig = rd32(ram, rigs + 4 * r);
            if (rig == 0)
                continue;
            u32 m = rd32(ram, rig + 0x234);
            for (s32 n = s32(rd32(ram, rig + 0x230)); n > 0; n--, m += kModel)
                if (half(ram, rd32(ram, m + 0x84) + 0x88) == id)
                    return m;
        }
        return 0u;
    };
    u32 set = rd32(ram, file + 0x5C);
    for (s32 s = s32(rd32(ram, file + 0x58)); s > 0; s--, set = rd32(ram, set + 8)) {
        relocate(ram, set + 8, file);
        u32 chain = set + 0xC;
        for (s32 c = s32(rd32(ram, set + 4)); c > 0; c--, chain = rd32(ram, chain + 4)) {
            relocate(ram, chain + 4, file);
            const s32 n = s32(rd32(ram, chain));
            for (u32 link = chain + 8, k = 0; s32(k) < n; k++, link += 8, total++)
                if (const u32 type = rd32(ram, link); type == 2 || type == 3)
                    wr32(ram, link + 4, model(s32(rd32(ram, link + 4))));
        }
    }
    u32 at = out.room(4 * total, which + 0x40051, 4);
    wr32(ram, to, at);
    set = rd32(ram, file + 0x5C);
    for (s32 s = s32(rd32(ram, file + 0x58)); s > 0; s--, set = rd32(ram, set + 8)) {
        u32 chain = set + 0xC;
        for (s32 c = s32(rd32(ram, set + 4)); c > 0; c--, chain = rd32(ram, chain + 4))
            for (s32 k = 0, n = s32(rd32(ram, chain)); k < n; k++, at += 4)
                wr32(ram, at, rd32(ram, chain + 0xC + 8 * u32(k)));
    }
}

s32 model_id_difference(std::span<const u8> ram, u32 a, u32 b) {
    return half(ram, rd32(ram, a + 0x84) + 0x88) - half(ram, rd32(ram, b + 0x84) + 0x88);
}

namespace {
constexpr u32 kSet = 0x140;
constexpr s32 kGridFrom = 100000000, kRingFrom = 10000; // how a set repeats: the packed number's size
} // namespace

void stage_repeats_build(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 file = out(0x20CAB8, {2});
    if (file == 0)
        return;
    constexpr u32 kKey = 0x1B339D0, kKeyPart = 0x1B33930; // a model to compare with, and its record
    u32 rec = rd32(ram, file + 0x64);
    const s32 sets = s32(rd32(ram, file + 0x60));
    const u32 rigs = out(0x20E4E8);
    wr32(ram, kKey + 0x84, kKeyPart);
    wr32(ram, 0x357994, u32(sets));
    wr32(ram, 0x357990, 0);
    if (sets <= 0)
        return;
    wr32(ram, 0x357990, out.room(u32(sets) * kSet, 0x4000F));
    u32 set = rd32(ram, 0x357990);
    for (s32 left = sets - 1; left >= 0; left--, set += kSet) {
        s32 how = s32(rd32(ram, rec + 0x60));
        const s32 n = s32(rd32(ram, rec + 0x64));
        wr32(ram, set + 0x50, how < 0); // negative: the places are about the set's own
        if (how < 0)
            how = -how;
        wr32(ram, set + 0x134, u32(how));
        const auto some = [](s32 v) { return v == 0 ? 1 : v; };
        s32 room = n;
        if (how >= kGridFrom)
            room = n * some(how % 10000 / 100) * some(how % 100);
        else if (how >= kRingFrom)
            room = n * some(how % 100);
        wr32(ram, set + 0x130, 0);
        wr32(ram, set + 0x10, out.room(u32(room) * kModel, u32(left) + 0x40010));
        wr32(ram, set + 0x14, out.room(u32(room) << 4, u32(left) + 0x40030));
        copy(ram, set, rec + 0x30, 0x10);
        ee::F far{};
        if (rd32(ram, set + 0x50) != 0) {
            const ee::F x = real(ram, set), y = real(ram, set + 4), z = real(ram, set + 8);
            far = ee::sqrt(ee::madd(ee::madd(x * x, y, y), z, z));
        }
        put(ram, set + 0x54, far);
        const u32 list = set + 0x60;
        wr32(ram, list + 0x8C, 0);
        wr32(ram, list + 0xC0, list);
        u32 to = rd32(ram, set + 0x10);
        for (s32 i = 0; i < n; i++) {
            wr16(ram, kKeyPart + 0x88, rd16(ram, rec + 0x68 + 4 * u32(i)));
            u32 from = 0;
            for (u32 r = 0; r < 3 && from == 0; r++)
                if (const u32 rig = rd32(ram, rigs + 4 * r))
                    from = out(0x206790, {kKey, rd32(ram, rig + 0x234), rd32(ram, rig + 0x230), kModel, 0x209330});
            if (from == 0)
                continue;
            copy(ram, to, from, kModel);
            wr32(ram, to + 0x8C, rd32(ram, list + 0x8C));
            wr32(ram, list + 0x8C, to);
            to += kModel;
            wr32(ram, set + 0x130, rd32(ram, set + 0x130) + 1);
        }
        if (how >= kGridFrom)
            out(0x23D458, {set});
        else if (how >= kRingFrom)
            out(0x23E0C0, {set});
        rec += (rd32(ram, rec + 0x64) * 4 + 0x77) & ~15u;
    }
}

namespace {

// The smallest step between the places above the smallest one, `eps` or nearer not counted.
void nearest(ee::F& step, ee::F d, ee::F eps) {
    if (eps < d && (step == ee::F{} || d < step))
        step = d;
}

// The set's `n` models and places once more, at the end.
void repeat(std::span<u8> ram, u32 set, s32 n, u32& model, u32& place, auto&& move) {
    u32 m = rd32(ram, set + 0x10), p = rd32(ram, set + 0x14);
    for (s32 i = 0; i < n; i++, m += kModel, p += 16, model += kModel, place += 16) {
        copy(ram, model, m, kModel);
        copy(ram, place, p, 16);
        move(model, place);
        wr32(ram, set + 0x130, rd32(ram, set + 0x130) + 1);
    }
}

} // namespace

void repeat_grid(std::span<u8> ram, u32 set) {
    const u32 how = rd32(ram, set + 0x134);
    const s32 n = s32(rd32(ram, set + 0x130));
    const u32 rows = how % 10000 / 100, columns = how % 100;
    const u32 type = how / 100000000, skip_x = how % 100000000 / 1000000, skip_z = how % 1000000 / 10000;
    const auto number = [&](u32 at) { return ee::int_to_f(s32(rd32(ram, at))); };
    if (type == 1 || type == 2) { // how the whole moves, from the program's own numbers
        const u32 t = type == 1 ? 0x3572FC : 0x357310;
        put(ram, set + 0x20, number(t));
        put(ram, set + 0x28, number(t + 8));
        put(ram, set + 0x30, number(t + 4));
        put(ram, set + 0x34, number(t + 0xC));
        put(ram, set + 0x2C, number(t + 0x10));
    } else {
        for (u32 at : {0x20, 0x24, 0x28, 0x2C, 0x30, 0x34})
            wr32(ram, set + at, 0);
    }
    for (u32 at : {0x24, 0x38, 0x3C})
        wr32(ram, set + at, 0);
    u32 place = rd32(ram, set + 0x14), model = rd32(ram, set + 0x10);
    const u32 places = place;
    ee::F x0{}, z0{};
    for (s32 i = 0; i < n; i++, place += 16, model += kModel) {
        copy(ram, place, model + 0x30, 16);
        const ee::F x = real(ram, place), z = real(ram, place + 8);
        if (i == 0 || x < x0)
            x0 = x;
        if (i == 0 || z < z0)
            z0 = z;
    }
    const ee::F eps = real(ram, 0x3558C4);
    ee::F dx{}, dz{};
    for (s32 i = 0; i < n; i++) {
        nearest(dx, real(ram, places + 16 * u32(i)) - x0, eps);
        nearest(dz, real(ram, places + 16 * u32(i) + 8) - z0, eps);
    }
    dx = dx * ee::int_to_f(s32(skip_x));
    dz = dz * ee::int_to_f(s32(skip_z));
    ee::F x{}, z{};
    for (u32 r = 0; r < rows; r++) {
        z = {};
        for (u32 c = 0; c < columns; c++) {
            if (r != 0 || c != 0)
                repeat(ram, set, n, model, place, [&](u32 m, u32 p) {
                    put(ram, p, real(ram, p) + x);
                    put(ram, p + 8, real(ram, p + 8) + z);
                    wr32(ram, m + 0xA0, 0xFFFFFFFF);
                });
            z = z + dz;
        }
        x = x + dx;
    }
    if (rd32(ram, set + 0x50) != 0) {
        z0 = z0 - real(ram, set + 8);
        x0 = x0 - real(ram, set);
    }
    put(ram, set + 0x44, x0);
    put(ram, set + 0x4C, z0);
    put(ram, set + 0x40, x0 + x);
    put(ram, set + 0x48, z0 + z);
}

void repeat_ring(std::span<u8> ram, StepCall call, u32 set) {
    const Out out{ram, call};
    const auto number = [&](u32 at) { return ee::int_to_f(s32(rd32(ram, at))); };
    const ee::F pi = real(ram, 0x3558F0), half_turn = real(ram, 0x3558F4);
    const s32 n = s32(rd32(ram, set + 0x130));
    const s32 how = s32(rd32(ram, set + 0x134)), times = how % 100, skip = how % 10000 / 100;
    put(ram, set + 0x44, number(0x35732C));
    put(ram, set + 0x30, number(0x357324) * pi / half_turn);
    put(ram, set + 0x34, number(0x357328) * pi / half_turn);
    copy(ram, set + 0x20, set, 0x10);
    wr32(ram, set + 0x38, 0);
    u32 model = rd32(ram, set + 0x10), place = rd32(ram, set + 0x14);
    const u32 places = place;
    ee::F first{};
    for (s32 i = 0; i < n; i++, model += kModel, place += 16) { // {radius, height, 0, angle}
        const ee::F x = real(ram, model + 0x30) - real(ram, set + 0x20);
        const ee::F y = real(ram, model + 0x34) - real(ram, set + 0x24);
        const ee::F z = real(ram, model + 0x38) - real(ram, set + 0x28);
        put(ram, place, ee::sqrt(ee::madd(x * x, z, z)));
        wr32(ram, place + 8, 0);
        put(ram, place + 4, y);
        ee::F a = ee::F::raw(out(0x297EA8, {}, {rd32(ram, model + 0x20), rd32(ram, model)}));
        put(ram, place + 0xC, a);
        if (i == 0) {
            first = a;
            continue;
        }
        const ee::F d = a - first;
        if (d < ee::F::raw(pi.bits ^ 0x80000000u))
            a = a + (pi + pi);
        else if (pi < d)
            a = a - (pi + pi);
        put(ram, place + 0xC, a);
        if (a < first)
            first = a;
    }
    put(ram, set + 0x40, first);
    ee::F step{};
    for (s32 i = 0; i < n; i++)
        nearest(step, real(ram, places + 16 * u32(i) + 0xC) - first, real(ram, 0x3558F8));
    step = step * ee::int_to_f(skip);
    ee::F turn{};
    for (s32 k = 0; k < times; k++) {
        if (k != 0)
            repeat(ram, set, n, model, place, [&](u32, u32 p) { put(ram, p + 0xC, real(ram, p + 0xC) + turn); });
        turn = turn + step;
    }
    put(ram, set + 0x3C, first + turn);
}

// ---- the animated textures (§9.6) ----------------------------------------------------------------------------

void stage_textures_load(std::span<u8> ram, StepCall call, u32 file, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kCounts = 0x1CD7CF0, kStarts = 0x1CD7D00, kFile = 0x357A6C;
    s32 total = 0;
    for (u32 i = 0; i < 3; i++) { // one list per rig of the stage
        const u32 list = out(0x1FEF68, {i});
        wr32(ram, sp + 4 * i, list);
        wr32(ram, kCounts + 4 * i, list == 0 ? 0 : rd32(ram, list));
        total += s32(rd32(ram, kCounts + 4 * i));
    }
    if (total < 1) {
        for (u32 i = 0; i < 3; i++)
            wr32(ram, kStarts + 4 * i, 0);
        wr32(ram, kFile, 0);
        return;
    }
    wr32(ram, kFile, file);
    relocate_lists(ram, file);
    const u32 n = rd32(ram, file), table = rd32(ram, file + 4);
    if (n == 0 || rd32(ram, file + 8) == 0 || rd32(ram, table) < 2 || rd32(ram, table + 0x10) == 0) { // nothing moves
        for (u32 i = 0; i < 3; i++) {
            wr32(ram, kCounts + 4 * i, 0);
            wr32(ram, kStarts + 4 * i, 0);
        }
        wr32(ram, kFile, 0);
        return;
    }
    const u32 block = out.room(u32(total) * 0x20 + n * 0x10 + list_frames(ram, file) * 0x40, 0x70006);
    if (block == 0)
        return;
    const u32 tables = block + u32(total) * 0x20;
    for (u32 i = 0; i < n; i++)
        for (u32 at : {4, 8, 0xC})
            wr32(ram, tables + 0x10 * i + at, 0);
    u32 at = tables + 0x10 * n;
    for (u32 i = 0; s32(i) < s32(n); i++) {
        const u32 list = rd32(ram, file + 4 + 8 * i);
        out(0x234130, {list});
        at = out(0x233CE0, {tables + 0x10 * i, list, at, 0});
        if (at == 0)
            return;
    }
    out(0x233E38, {block, u32(total), tables, n, sp});
}

void stage_textures_start(std::span<u8> ram, StepCall call, u32 to, u32 tables, s32 count, u32 lists) {
    const Out out{ram, call};
    const u32 rigs = out(0x20E4E8);
    for (u32 i = 0; i < 3; i++) {
        const u32 list = rd32(ram, lists + 4 * i);
        if (list == 0)
            continue;
        wr32(ram, 0x1CD7D00 + 4 * i, to);
        const s32 n = s32(rd32(ram, list));
        for (u32 rec = list + 4, k = 0; s32(k) < n; k++, rec += 16, to += 0x20) {
            wr32(ram, to, 0);
            wr64(ram, to + 0x18, 0);
            wr64(ram, to + 0x10, 0);
            wr16(ram, to + 6, 0);
            wr16(ram, to + 4, 0);
            const s32 id = half(ram, rec);
            if (id < 0 || id >= count)
                continue;
            const u32 table = tables + 0x10 * u32(id);
            if (out(0x233DA8, {table, rec}) != 0) {
                out(0x215510, {0xB, 1});
                continue;
            }
            const u32 base = rd32(ram, rd32(ram, rigs + 4 * i) + 0x238);
            wr32(ram, to, table);
            wr16(ram, to + 6, u16(rd32(ram, table)));
            s32 at = s32(out(0x2A2538, {0xB})); // a moment of its own, in half pictures
            wr16(ram, to + 0xA, 2);
            if (const s32 halves = 2 * rd16(ram, to + 6))
                at %= halves;
            wr16(ram, to + 4, u16(at / 2));
            wr16(ram, to + 8, u16(at % 2));
            const u32 regs = rd32(ram, rd32(ram, table + 4) + 0x3C);
            wr64(ram, to + 0x18, (rd64(ram, regs + 0x20) & 0xF800F800FFFFFFFF) |
                                     u64(rd16(ram, rec + 4) & 0x7FF) << 32 | u64(rd16(ram, rec + 6) & 0x7FF) << 48);
            wr64(ram, to + 0x10, (rd64(ram, regs + 0x10) & 0xFFC0C000FFFFFFFF) |
                                     u64((rd16(ram, rec + 2) + base) & 0x3FFF) << 32 |
                                     u64(rd16(ram, rec + 0xC) & 0x3F) << 48);
        }
    }
}

void fighter_textures_load(std::span<u8> ram, StepCall call, u32 fighter, u32 file) {
    const Out out{ram, call};
    relocate_lists(ram, file);
    const u32 pool = rd32(ram, rd32(ram, fighter + 0xF08) + 0x1D8);
    u32 at = out(0x213E70, {pool, list_frames(ram, file) << 6, 0x70003, 0x10});
    out(0x23A4C0, {rd16(ram, fighter + 0x3C)});
    const s32 n = s32(rd32(ram, file));
    const u32 tables = 0x1CDB1B0 + u32(half(ram, fighter + 0x3C) * 0x30);
    for (u32 i = 0; s32(i) < n; i++) {
        const u32 list = rd32(ram, file + 4 + 8 * i);
        at = out(0x233CE0, {tables + 0x10 * i, list, at, out(0x2142D0, {9})});
    }
}

// ---- the stage's places (§9.7) -------------------------------------------------------------------------------

void stage_places_load(std::span<u8> ram, StepCall call, u32 file) {
    const Out out{ram, call};
    wr32(ram, 0x3579D8, file);
    if (ram[file + 0x10] != 0)
        return;
    ram[file + 0x10] = 1;
    relocate(ram, file + 0x34, file);
    out(0x213FB0, {out(0x213F80)});
}

void stage_places_sort(std::span<u8> ram, StepCall call, u32 file) {
    const Out out{ram, call};
    constexpr u32 kBits[7] = {1, 0x1000, 0x2000, 0x8000, 0x10000, 2, 0x4000};
    constexpr u32 kLists = 0x1B3D770, kChain = 0x1B3D710;
    wr32(ram, 0x1B3D760, kChain);
    wr32(ram, kChain + 0x1C, 0);
    const s32 n = s32(rd32(ram, file + 0x30));
    u32 count[7] = {}, to[7] = {};
    u32 rec = rd32(ram, file + 0x34);
    for (s32 i = 0; i < n; i++, rec += rd32(ram, rec + 0x18))
        for (u32 k = 0; k < 7; k++)
            count[k] += (rd32(ram, rec + 0x10) & kBits[k]) != 0;
    for (u32 k = 1; k < 7; k++) {
        wr32(ram, kLists + 8 * k, count[k]);
        to[k] = out.room(4 * count[k], k + 0x5A, 4);
        wr32(ram, kLists + 8 * k + 4, to[k]);
    }
    rec = rd32(ram, file + 0x34);
    for (s32 i = 0; i < n; i++, rec += rd32(ram, rec + 0x18)) {
        const u32 bits = rd32(ram, rec + 0x10);
        if (bits & kBits[0]) { // chained, not listed
            wr32(ram, rec + 0x1C, rd32(ram, kChain + 0x1C));
            wr32(ram, kChain + 0x1C, rec);
        }
        for (u32 k = 1; k < 7; k++)
            if (bits & kBits[k]) {
                wr32(ram, to[k], rec);
                to[k] += 4;
            }
    }
}

// ---- the fight's 2D (§9.8) -----------------------------------------------------------------------------------

void hud_layout_load(std::span<u8> ram, StepCall call, u32 file) {
    const Out out{ram, call};
    const u32 pictures = file + rd32(ram, file + 4);
    wr32(ram, 0x3579D0, pictures);
    if (pictures == 0) {
        wr32(ram, 0x3579D4, 0);
        return;
    }
    for (u32 i = 0; i < rd16(ram, pictures + 6); i++)
        out(0x1DCC00, {out(0x1EE2D0, {pictures, i})});
    const u32 layout = file + rd32(ram, file + 0xC);
    wr32(ram, 0x3579D4, layout);
    if (layout == 0)
        return;
    out(0x235850, {layout, rd32(ram, 0x3579D0)});
    out(0x2125A8, {rd32(ram, 0x3579D4)});
}

namespace {

// Where an object of the fight's layout goes by its number: the word that keeps it, how far down it moves, a
// place its position is copied to, a place its matrix is copied to, and whether it starts hidden.
struct HudObject {
    s32 from, to;
    u32 word;
    u32 down = 0, position = 0, matrix = 0;
    bool hidden = false;
};
constexpr u32 k448 = 0x43E00000, k896 = 0x44600000;
constexpr HudObject kHud[] = {
    {5, 5, 0x1B34D70},
    {0x3E8, 0x3E9, 0x1B34D94},
    {0x3F2, 0x3F5, 0x1B34D84},
    {0x3FC, 0x3FF, 0x1B34D74},
    {0x406, 0x406, 0x1B34B14, 0, 0x1B34DA0},
    {0x407, 0x407, 0x1B34B18, 0, 0x1B34DB0},
    {0x408, 0x408, 0x1B34B1C, 0, 0x1B34DC0},
    {0x409, 0x409, 0x1B34B20, 0, 0x1B34DD0},
    {0x40A, 0x40D, 0x1B34AFC},
    {0x40E, 0x40F, 0x1B34BD4, k448},
    {0x410, 0x413, 0x1B34ADC},
    {0x41A, 0x41D, 0x1B34AEC},
    {0x41E, 0x41F, 0x1B34B2C},
    {0x420, 0x421, 0x1B34B3C},
    {0x424, 0x425, 0x1B34B0C},
    {0x426, 0x426, 0x1B34BD0, k448},
    {0x427, 0x427, 0x1B34BCC, k448},
    {0x42E, 0x42E, 0x1B34BA8, k448},
    {0x438, 0x442, 0x1B34B7C, k448},
    {0x7D0, 0x7D0, 0x1B34BC0, k448, 0, 0x1B34E60},
    {0x7D1, 0x7D1, 0x1B34BB4, k448, 0, 0x1B34E20, true},
    {0x7D2, 0x7D2, 0x1B34BB8, k448},
    {0x7D3, 0x7D3, 0x1B34BAC, k448, 0, 0, true},
    {0x7D4, 0x7D4, 0x1B34BBC, k448},
    {0x7D5, 0x7D5, 0x1B34BB0, k448, 0, 0, true},
    {0x7DB, 0x7DB, 0x1B34CA0, k896},
    {0x7DC, 0x7DC, 0x1B34CB4, k448},
    {0x7E4, 0x7E4, 0x1B34CA4, k448},
    {0x7E5, 0x7E7, 0x1B34CA8, k896},
    {0x7EE, 0x7EE, 0x1B34B24, 0, 0x1B34DE0},
    {0x7EF, 0x7EF, 0x1B34B34, 0, 0x1B34DF0},
    {0x7F0, 0x7F1, 0x1B34BC4, k448},
    {0x7F2, 0x7F2, 0x1B34B28, 0, 0x1B34E00},
    {0x7F3, 0x7F3, 0x1B34B38, 0, 0x1B34E10},
    {0x7F8, 0x802, 0x1B34B50, k448},
    {0x803, 0x803, 0x1B34D9C},
};

} // namespace

void hud_layout_index(std::span<u8> ram, StepCall call, u32 layout) {
    const Out out{ram, call};
    const s32 n = s32(rd32(ram, layout + 0x28));
    for (u32 i = 0; s32(i) < n; i++) {
        const u32 object = rd32(ram, layout + 0x30 + 4 * i);
        const s32 id = s32(rd32(ram, object + 0x54));
        for (const HudObject& h : kHud) {
            if (id < h.from || id > h.to)
                continue;
            wr32(ram, h.word + 4 * u32(id - h.from), object);
            if (h.down)
                put(ram, object + 0x44, real(ram, object + 0x44) + ee::F::raw(h.down));
            if (h.position)
                copy(ram, h.position, object + 0x40, 0x10);
            if (h.matrix)
                out(0x1D5990, {h.matrix, object + 0x10});
            if (h.hidden)
                wr16(ram, object + 0x52, 0);
            break;
        }
    }
    out(0x2106F8, {0x1B34B50});
}

// ---- the same stage again: its files stay, their objects go back to the start (loader.md §9.9) -----------

void stage_model_again(std::span<u8> ram, StepCall call, u32 model, u32 first) {
    stage_objects_anew();
    const Out out{ram, call};
    const u32 record = rd32(ram, model + 0x84), matrix = rd32(ram, model + 0x9C);
    ram[model + 0xA6] = u8(~(rd32(ram, record + 0x50) >> 11) & 1);
    if (matrix != 0)
        out(0x1D5990, {model, matrix});
    out(0x20E950, {model, rd32(ram, model + 0x84), first});
}

void stage_models_again(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 rigs = out(0x20E4E8);
    for (u32 i = 0; i < 3; i++) {
        const u32 rig = rd32(ram, rigs + 4 * i);
        if (rig == 0)
            continue;
        const u32 first = rd32(ram, rig + 0x234);
        u32 model = first;
        for (s32 left = s32(rd32(ram, rig + 0x230)); left > 0; left--, model += kModel) {
            out(0x20F788, {model, first});
            out(0x20E9E8, {rd32(ram, model + 0x84), model});
        }
    }
}

void stage_things_again(std::span<u8> ram, StepCall call, u32 which) {
    const Out out{ram, call};
    const u32 set = out(0x209E58, {which});
    if (set == 0)
        return;
    const u32 boxes = rd32(ram, set + 0x38), boxes_end = boxes + rd32(ram, set + 0x34) * 0x60;
    for (u32 b = boxes; b != boxes_end; b += 0x60)
        ram[b + 0x5C] |= 1;
    const u32 things = rd32(ram, set + 0x40), things_end = things + rd32(ram, set + 0x3C) * 0x80;
    for (u32 t = things; t != things_end; t += 0x80)
        out(0x209EE0, {t});
    if (which == 0)
        out(0x20AAC0, {out(0x2062E0)});
}

void stage_links_restore(std::span<u8> ram, u32 set, u32 values) {
    u32 chain = rd32(ram, set + 0x5C);
    for (s32 chains = s32(rd32(ram, set + 0x58)); chains > 0; chains--) {
        u32 node = chain + 0xC;
        for (s32 nodes = s32(rd32(ram, chain + 4)); nodes > 0; nodes--) {
            u32 to = node + 0xC;
            for (s32 left = s32(rd32(ram, node)); left > 0; left--, to += 8, values += 4)
                wr32(ram, to, rd32(ram, values));
            node = rd32(ram, node + 4);
        }
        chain = rd32(ram, chain + 8);
    }
}

void stage_links_again(std::span<u8> ram, StepCall call, u32 which) {
    const Out out{ram, call};
    if (const u32 set = out(0x20CAB8, {which}))
        out(0x20C9D0, {set, rd32(ram, 0x1B33B0C + 8 * which)});
}

void stage_actors_again(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kSet = 0x1B33B20, kFirst = 0x1B34710, kTwo = 0x1B348A4; // the actors, and two lists' heads
    wr32(ram, kFirst + 0x14, rd32(ram, kFirst + 0x10));
    wr32(ram, kTwo + 0x14, rd32(ram, kTwo + 0x10));
    clear(ram, 0x1B348C0, 12);
    const u32 set = out(0x20CAB8, {2});
    if (set == 0 || rd32(ram, set + 0x50) == 0)
        return;
    u32 from = rd32(ram, set + 0x54);
    const s32 count = s32(rd32(ram, set + 0x50));
    wr32(ram, kFirst + 0xC, kFirst), wr32(ram, kTwo + 0xC, kTwo);
    wr32(ram, 0x1B348C0, 1);
    for (u32 at : {0x14u, 0x10u})
        wr32(ram, kFirst + at, kSet + 8), wr32(ram, kTwo + at, 0x1B34730);
    out(0x20CBB0, {kSet});
    u32 to = rd32(ram, kSet);
    for (s32 i = 0; i < count; i++, from += 0x70, to += 0x20) {
        const u32 script = rd32(ram, from + 0x68);
        ram[to + 0x1C] = 0;
        wr32(ram, to + 0x18, 0);
        wr32(ram, to + 0x14, script + 0xC);
        if (const s32 kind = s32(rd32(ram, script)); kind >= 100000 && kind < 200000)
            wr32(ram, to + 0x10, 100000);
    }
}

} // namespace t4r::fight
