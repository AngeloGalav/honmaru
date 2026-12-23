#include "app/fight_screen.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

#include "app/engine.h"
#include "app/png.h"
#include "base/bytes.h"
#include "disc/data_bin.h"
#include "disc/elf.h"
#include "disc/skeleton.h"
#include "fight/stage_fade.h"
#include "scene/fight_char.h"

namespace t4r {

namespace {
// state.txt of a tools/refframes export: "key v1 v2 ..." per line.
std::map<std::string, std::vector<std::string>> read_state(const std::string& path) {
    std::map<std::string, std::vector<std::string>> st;
    std::ifstream f(path);
    for (std::string line; std::getline(f, line);) {
        std::istringstream ls(line);
        std::string key, v;
        ls >> key;
        while (ls >> v)
            st[key].push_back(v);
    }
    return st;
}

std::vector<float> state_floats(const std::map<std::string, std::vector<std::string>>& st,
                                const std::string& key) {
    std::vector<float> out;
    if (auto it = st.find(key); it != st.end())
        for (const std::string& v : it->second)
            out.push_back(std::stof(v));
    return out;
}
} // namespace

bool FightScreen::init(Engine& eng, std::string& err) {
    // --from-state: the capture's own stage, fighters, camera, pose and HUD (J8.0).
    from_state_ = !eng.options().from_state.empty();
    std::map<std::string, std::vector<std::string>> cap;
    Bytes cap_ram;
    if (from_state_) {
        const std::string dir = eng.options().from_state;
        cap = read_state(dir + "/state.txt");
        std::ifstream f(dir + "/ee.bin", std::ios::binary);
        cap_ram.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        if (cap.empty() || cap_ram.size() < (32u << 20)) {
            err = "--from-state " + dir + ": state.txt or ee.bin missing (run tools/refframes)";
            return false;
        }
        Engine::Options& o = eng.options_mut();
        o.stage = int(state_floats(cap, "stage").at(0));
        auto files = state_floats(cap, "files");
        o.file0 = int(files.at(0));
        o.file1 = int(files.at(1));
    } else if (const char* seed = std::getenv("T4R_FIGHT_SEED"); seed && std::getenv("T4R_LIVE_DISPATCH")) {
        // The live engine on a capture's EE RAM (fight_state.cpp): the capture's stage, fighters and
        // camera slot 0 (the refframes fields: resource slot 0 +0x14, the player files at 0x3578A0,
        // camera slots at 0x1CC96B0, camera.md §1); the fighters are skinned from the live RAM.
        std::ifstream f(seed, std::ios::binary);
        cap_ram.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        if (cap_ram.size() >= (32u << 20)) {
            seeded_ = true;
            Engine::Options& o = eng.options_mut();
            o.stage = s32(rd32(cap_ram, 0x2C1148 + 0x14));
            o.file0 = s32(rd32(cap_ram, 0x3578A0));
            o.file1 = s32(rd32(cap_ram, 0x3578A4));
        }
    }
    const int rec = eng.options().stage >= 0 ? 991 + 4 * eng.options().stage + 3
                                             : eng.options().stage_rec;
    const std::string kos =
        eng.options().ko_list.empty() ? (eng.options().ko_frame >= 0
                                             ? std::to_string(eng.options().ko_frame)
                                             : std::string())
                                      : eng.options().ko_list;
    for (size_t a = 0; a < kos.size();) {
        size_t comma = kos.find(',', a);
        std::string e = kos.substr(a, comma == std::string::npos ? std::string::npos : comma - a);
        a = comma == std::string::npos ? kos.size() : comma + 1;
        int side = 1; // --ko N scripts P1's KO; "pN" scripts P0's (for loss-path tests)
        if (!e.empty() && e[0] == 'p') {
            side = 0;
            e.erase(0, 1);
        }
        ko_frames_.push_back({std::stoi(e), side});
    }
    if (rec < 0 || rec >= eng.vfs().index().count() || eng.vfs().index()[rec].empty()) {
        err = "stage record " + std::to_string(rec) + " is empty or out of range";
        return false;
    }
    Bytes data = eng.vfs().read_record(rec);

    // The stage texture window: the block with +0x04 == 0x20 (texture_packets.md §1), replayed into a
    // GsVram so strips sample their disc DBPs (stage_geometry.md §1.5). Same recipe as t4tool model.
    GsVram vram;
    bool have_vram = false;
    if (auto blocks = block_dir_parse(data, eng.vfs().index()[rec].size); !blocks.empty())
        for (const BlockDirEntry& b : blocks) {
            ByteSpan cand = ByteSpan(data).subspan(b.offset, b.size);
            if (cand.size() >= 8 && rd32(cand, 4) == 0x20) {
                gsvram_load_packets(vram, cand, 0, cand.size());
                have_vram = true;
                break;
            }
        }

    // The slotted layout (stage_geometry.md §1.7): a texture block and a container block, each
    // `u32 3, {u32 offset, u32 size} × 3`. Container slot k samples texture slot k only: the two sets use
    // the same disc DBPs at different VRAM bases (A +0x2360, B +0x28C7 on the beach), so one shared
    // window makes them overwrite each other.
    std::vector<Stage> stages;
    std::vector<const GsVram*> stage_vram; // per stage: its slot's window, or the shared one
    slot_vram_.assign(3, GsVram{});
    bool slotted = false;
    if (auto blocks = block_dir_parse(data, eng.vfs().index()[rec].size); !blocks.empty())
        for (const BlockDirEntry& b : blocks) {
            ByteSpan blk = ByteSpan(data).subspan(b.offset, b.size);
            if (blk.size() < 0x20 || rd32(blk, 0) != 3 || rd32(blk, 4) != 0x20)
                continue;
            for (u32 k = 0; k < 3; k++) {
                const u32 off = rd32(blk, 4 + 8 * k), size = rd32(blk, 8 + 8 * k);
                if (size == 0 || size_t(off) + size > blk.size())
                    continue;
                ByteSpan part = blk.subspan(off, size);
                if (size >= 8 && std::memcmp(part.data(), "MAPTK4 \x00", 8) == 0) {
                    Stage stage;
                    try {
                        if (!maptk4_parse(part, stage))
                            continue;
                    } catch (const std::exception&) {
                        continue;
                    }
                    stages.push_back(std::move(stage));
                    stage_vram.push_back(&slot_vram_[k]);
                    slotted = true;
                } else {
                    gsvram_load_packets(slot_vram_[k], part, 0, part.size());
                }
            }
        }
    if (!slotted) {
        stages.clear();
        stage_vram.clear();
    }
    // Otherwise every MAPTK4 container in the record, all sampling the first texture block; stray
    // matches that fail to parse are skipped, as in t4tool.
    for (size_t p = 0; !slotted && p + 8 <= data.size(); p++) {
        if (std::memcmp(data.data() + p, "MAPTK4 \x00", 8) != 0)
            continue;
        Stage stage;
        try {
            if (!maptk4_parse(ByteSpan(data).subspan(p), stage))
                continue;
        } catch (const std::exception&) {
            continue;
        }
        stages.push_back(std::move(stage));
        stage_vram.push_back(have_vram ? &vram : nullptr);
    }
    // Diagnostic (T4R_ORACLE_VRAM=<4 MB GS VRAM image from the same save state>, with T4R_FIGHT_SEED):
    // draw the containers as the capture's EE RAM holds them (TEX0 already relocated by the loader)
    // and sample the game's own VRAM, to tell texture-content errors from everything else.
    if (const char* ov = std::getenv("T4R_ORACLE_VRAM"); ov && !cap_ram.empty()) {
        std::ifstream f(ov, std::ios::binary);
        Bytes img((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (img.size() == oracle_vram_.mem.size()) {
            std::memcpy(oracle_vram_.mem.data(), img.data(), img.size());
            std::vector<Stage> live;
            for (size_t a = 0; a + 8 <= cap_ram.size() && live.size() < stages.size(); a += 16) {
                if (std::memcmp(cap_ram.data() + a, "MAPTK4 ", 7) != 0)
                    continue;
                Stage rs;
                try {
                    if (!maptk4_parse_ee(ByteSpan(cap_ram), u32(a), rs))
                        continue;
                } catch (const std::exception&) {
                    continue;
                }
                live.push_back(std::move(rs));
            }
            if (live.size() == stages.size()) {
                stages = std::move(live);
                stage_vram.assign(stages.size(), &oracle_vram_);
                std::fprintf(stderr, "fight: oracle VRAM %s, %zu live containers\n", ov, stages.size());
            }
        }
    }
    // The game's cull and fade per instance (stage_fade.md), from the capture's own run-time objects:
    // each object (+0x84 = its instance in the container the loader placed in RAM) is updated by the
    // port of 0x181108 under the capture's view, and an instance whose result is 0 is left out.
    // The character light rig from the capture's per-frame constant packet (character_render.md §2.5:
    // VU1 q6..8 light directions in camera space at EE 0x100160, q10..13 colours and ambient), turned to
    // world space through the view at 0x2C66A0 (row-vector: world = camera · Vᵀ).
    if (!cap_ram.empty() && !std::getenv("T4R_NO_CHAR_LIGHTS")) {
        auto f32 = [&](u32 a) {
            float v;
            std::memcpy(&v, cap_ram.data() + a, 4);
            return v;
        };
        const float p0 = f32(0x100120); // q2.x = fx: the block is where the spec says
        if (p0 > 100.f && p0 < 5000.f) {
            for (int l = 0; l < 3; l++) {
                float lc[3];
                for (int i = 0; i < 3; i++)
                    lc[i] = f32(0x100160 + 16 * u32(i) + 4 * u32(l)); // light l = column l of q6..8
                for (int j = 0; j < 3; j++)
                    char_lights_.dir[l][j] = lc[0] * f32(0x2C66A0 + 16 * u32(j)) + lc[1] * f32(0x2C66A0 + 16 * u32(j) + 4) +
                                             lc[2] * f32(0x2C66A0 + 16 * u32(j) + 8);
                for (int q = 0; q < 3; q++)
                    char_lights_.col[l][q] = f32(0x1001A0 + 16 * u32(l) + 4 * u32(q));
            }
            for (int q = 0; q < 3; q++)
                char_lights_.amb[q] = f32(0x1001D0 + 4 * u32(q));
            char_lights_.valid = true;
        }
    }
    std::vector<std::vector<float>> inst_fade(stages.size());
    if (!cap_ram.empty() && !std::getenv("T4R_NO_CULL")) {
        std::vector<u32> conts;
        for (size_t a = 0; a + 0x90 <= cap_ram.size() && conts.size() < stages.size(); a += 16)
            if (std::memcmp(cap_ram.data() + a, "MAPTK4 \x00", 8) == 0 &&
                rd32(cap_ram, a + 0x7C) == stages[conts.size()].instances.size())
                conts.push_back(u32(a));
        if (conts.size() == stages.size()) {
            Bytes work = cap_ram;
            fight::StageFadeHooks hooks{[](std::span<u8>, u32, u32) -> u32 { return 1; }}; // 0x257C20 not ported
            int hidden = 0, partial = 0, objects = 0;
            for (size_t si = 0; si < stages.size(); si++) {
                const u32 first = conts[si] + 0x90, n = u32(stages[si].instances.size());
                inst_fade[si].assign(n, 1.0f);
                for (size_t a = 0; a + 0xC0 <= work.size(); a += 16) {
                    const u32 ip = rd32(work, a + 0x84);
                    if ((ip >> 25) != 0 || ip < first || ip >= first + 0xA0 * n || (ip - first) % 0xA0 != 0)
                        continue;
                    const u32 i = (ip - first) / 0xA0;
                    fight::stage_object_update(work, u32(a), s32(s8(work[a + 0xA5])), hooks);
                    float fd;
                    std::memcpy(&fd, work.data() + a + 0x74, 4);
                    inst_fade[si][i] = work[a + 0xA4] == 0 ? 0.0f : std::min(1.0f, fd);
                    objects++;
                    hidden += work[a + 0xA4] == 0;
                    partial += work[a + 0xA4] != 0 && fd < 1.0f;
                }
            }
            std::fprintf(stderr, "fight: stage cull: %d objects, %d hidden, %d partly faded\n", objects, hidden,
                         partial);
        }
    }
    if (stages.empty()) {
        err = "record " + std::to_string(rec) + " holds no MAPTK4 container";
        return false;
    }

    // Overview camera over the union of the containers' bounds (world +Y is down, so the eye sits at
    // lower Y than the centre and looks with up = (0,-1,0)).
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (const Stage& stage : stages) {
        float c[3], r;
        stage_bounds(stage, c, r);
        for (int i = 0; i < 3; i++) {
            lo[i] = std::min(lo[i], c[i] - r);
            hi[i] = std::max(hi[i], c[i] + r);
        }
    }
    float center[3] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f};
    float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
    float radius = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(radius > 1.f))
        radius = 1.f;
    // Camera. For the beach we use the calibrated ko_match1 slot-0 camera (camera.md §1: the slot
    // table at 0x1CC96B0 in the capture - C = -1955.82,1393.14,-10679.51, T = -1364.74,1414.91,
    // -14635.54, fx 686.2422 / fy 640.4927); other stages fall back to an overview of the bounds.
    // A side camera along the widest axis was tried and sits inside the stage geometry - the per-stage
    // cameras need the director's shot tables (fn 0x1C1240 reads one at *(block+0x1e1)+0x18c,
    // 0x90-byte entries, camera xyz at +0x70), which are not mapped yet.
    SceneCamera cam;
    float eye[3], target[3], up[3] = {0.f, -1.f, 0.f};
    if (rec == 1014) {
        // Round-start shot: saves/fights/round2_transition_match1 (ROUND 2 / READY? on screen),
        // camera slot 0 C/T (camera.md §1), fx/fy as the ko_match1 values (identical there).
        eye[0] = -4102.4932f; eye[1] = 2381.5327f; eye[2] = -18830.9082f;
        target[0] = -5047.7119f; target[1] = 1449.9990f; target[2] = -14660.9766f;
    } else {
        eye[0] = center[0] + radius; eye[1] = center[1] - radius; eye[2] = center[2] + radius;
        target[0] = center[0]; target[1] = center[1]; target[2] = center[2];
    }
    if (seeded_) { // camera slot 0 of the seed: C at +0xD0, T at +0xE0, focal lengths at +0x40 / +0x54
        float v[8];
        std::memcpy(v, cap_ram.data() + 0x1CC96B0 + 0xD0, 12);
        std::memcpy(v + 3, cap_ram.data() + 0x1CC96B0 + 0xE0, 12);
        std::memcpy(v + 6, cap_ram.data() + 0x1CC96B0 + 0x40, 4);
        std::memcpy(v + 7, cap_ram.data() + 0x1CC96B0 + 0x54, 4);
        if (v[6] > 100.f && v[6] < 5000.f) {
            for (int i = 0; i < 3; i++) {
                eye[i] = v[i];
                target[i] = v[3 + i];
            }
            cam.fx = v[6];
            cam.fy = v[7];
        }
    }
    if (from_state_) { // the capture's live camera slot: C/T through the game's view builder
        int slot = int(state_floats(cap, "cam_slot").at(0));
        if (slot < 0)
            slot = 0;
        auto ct = state_floats(cap, "cam" + std::to_string(slot) + "_ct");
        auto focal = state_floats(cap, "cam" + std::to_string(slot) + "_focal");
        for (int i = 0; i < 3; i++) {
            eye[i] = ct.at(size_t(i));
            target[i] = ct.at(size_t(3 + i));
        }
        cam.fx = focal.at(0);
        cam.fy = focal.at(1);
    }
    scene_look_at(cam, eye, target, up);
    cam_ = cam;

    // One scene per container; the renderer wants [all opaque | all transparent].
    SceneLights lights; // beach rig (stage.md §LIGHT); other stages: open
    size_t tris = 0;
    // Bounded texture decode (D21): one planning build records the texels each texture's UVs reach.
    atlas_.set_planning(true);
    for (size_t si = 0; si < stages.size(); si++) {
        StageScene scene;
        build_stage_scene(stages[si], cam, lights, stage_vram[si], scene, &atlas_,
                          inst_fade[si].empty() ? nullptr : &inst_fade[si]);
    }
    atlas_.set_planning(false);
    for (size_t si = 0; si < stages.size(); si++) {
        const Stage& stage = stages[si];
        StageScene scene;
        build_stage_scene(stage, cam, lights, stage_vram[si], scene, &atlas_,
                          inst_fade[si].empty() ? nullptr : &inst_fade[si]);
        stage_opaque_.insert(stage_opaque_.end(), scene.opaque.begin(), scene.opaque.end());
        stage_trans_.insert(stage_trans_.end(), scene.transparent.begin(), scene.transparent.end());
        for (GsDraw d : scene.draws) { // the runs, moved past the earlier containers' vertices
            d.first += stage_ordered_.size();
            stage_draws_.push_back(d);
        }
        stage_ordered_.insert(stage_ordered_.end(), scene.ordered.begin(), scene.ordered.end());
        tris += scene.triangles;
    }
    // Fighters. The pair comes from the options' character files (default 56 KAZUYA, 13 KING);
    // model record = 321 + 6·file (modes.md §4.2), stance motion from motion_entries.md §4. On the
    // beach the pair stands at the ko_match1 capture spawn (fighter+0xE10 matrices,
    // character_render.md; P1's y corrected from its knocked-down 959.68 to the ground 1421.0);
    // other stages get a centre-stage placement under the overview camera.
    {
        struct Stance {
            int file, bank, entry;
        };
        static const Stance kStance[] = {
            {0, 1, 3},  {4, 1, 2},  {8, 1, 5},  {12, 1, 0}, {16, 1, 10}, {20, 1, 13},
            {24, 1, 3}, {28, 1, 13}, {31, 1, 13}, {32, 1, 9}, {36, 1, 19}, {40, 1, 12},
            {44, 1, 3}, {45, 1, 3}, {48, 1, 2}, {52, 1, 39}, {56, 2, 415}, {60, 1, 4},
            {64, 1, 3}, {68, 1, 3}, {72, 2, 415}, {92, 2, 415},
        };
        auto stance = [](int file) -> Stance {
            Stance best{file, 1, 0};
            for (const Stance& s : kStance)
                if (s.file <= file && s.file >= best.file)
                    best = s;
            return best;
        };
        struct Spawn {
            int crec;
            bool shared;
            int entry;
            float x[16];
        };
        const int files[2] = {eng.options().file0, eng.options().file1};
        Spawn spawns[2];
        for (int i = 0; i < 2; i++) {
            Stance st = stance(files[i]);
            spawns[i].crec = 321 + 6 * files[i];
            spawns[i].shared = st.bank == 2;
            spawns[i].entry = st.entry;
        }
        if (rec == 1014) {
            // Round-start placement: fighter+0xE10 in round2_transition_match1 (fighter bases at
            // u32 0x2A9420/24, character_render.md §2.1), the frame the round-start camera shows.
            static const float kBeach[2][16] = {
                {-0.2207f, 0.f, 0.9753f, 0.f, 0.f, 1.f, 0.f, 0.f, -0.9753f, 0.f, -0.2207f, 0.f,
                 -4077.4043f, 1472.9998f, -14457.4336f, 1.f},
                {0.2151f, 0.f, -0.9766f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.9766f, 0.f, 0.2151f, 0.f,
                 -6005.0542f, 1492.8596f, -14860.7422f, 1.f},
            };
            for (int i = 0; i < 2; i++)
                for (int k = 0; k < 16; k++)
                    spawns[i].x[k] = kBeach[i][k];
        } else {
            const float off = radius * 0.12f + 60.f;
            float base[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, center[0] - off, center[1], center[2], 1};
            float turn[16] = {-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, center[0] + off, center[1], center[2], 1};
            for (int k = 0; k < 16; k++)
                spawns[0].x[k] = base[k];
            for (int k = 0; k < 16; k++)
                spawns[1].x[k] = turn[k];
        }
        Bytes shared_bank;
        bool shared_ready = false;
        const int probe = eng.options().idle_motion; // >= 0: own-bank entry override (--idle)
        if (probe < 0) {
            shared_bank = eng.vfs().read_record(18);
            shared_ready = true;
        }
        for (const Spawn& s : spawns) {
            Fighter f;
            std::string cerr;
            if (!f.chr.load(eng.vfs(), s.crec, cerr)) {
                std::fprintf(stderr, "fight: P%zu: %s\n", size_t(&s - spawns), cerr.c_str());
                continue;
            }
            f.shared = probe < 0 && s.shared;
            if (f.shared && shared_ready)
                f.chr.set_shared_bank(shared_bank);
            f.entry = probe >= 0 ? probe : s.entry;
            std::memcpy(f.xform, s.x, sizeof f.xform);
            const size_t p = size_t(&s - spawns);
            auto rig = state_floats(cap, "p" + std::to_string(p) + "_rig");
            if (from_state_ && rig.size() == 3) {
                // S_k = B_k^-1 · W_k from the capture's rig (character_render.md §2.1).
                const u32 nb = u32(rig[0]), bones = u32(rig[1]), bind = u32(rig[2]);
                if (nb > 0 && nb < 512 && size_t(bones) + size_t(nb) * 0x90 <= cap_ram.size() &&
                    size_t(bind) + size_t(nb) * 0x40 <= cap_ram.size()) {
                    std::vector<float> skin(size_t(nb) * 16);
                    for (u32 k = 0; k < nb; k++) {
                        float b[16], bi[16], w[16];
                        std::memcpy(b, cap_ram.data() + bind + 0x40 * k, sizeof b);
                        std::memcpy(w, cap_ram.data() + bones + 0x90 * k + 0x40, sizeof w);
                        mat4_inv_rigid(b, bi);
                        mat4_mul(bi, w, skin.data() + 16 * size_t(k));
                    }
                    f.chr.set_skin(skin, nb);
                    f.captured = true;
                    static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
                    std::memcpy(f.xform, kIdentity, sizeof f.xform);
                }
            }
            if (seeded_)
                skin_from_ram(cap_ram, rd32(cap_ram, 0x2A9420 + 4 * u32(p)), f);
            plan_char_textures(f.chr, atlas_);
            fighters_.push_back(std::move(f));
        }
    }
    animate_ = getenv("T4R_STATIC") == nullptr;
    rebuild_vertices();
    { // the D21 memory report: what the scene's textures hold in the atlas
        const TexAtlas::Stats st = atlas_.stats();
        std::fprintf(stderr,
                     "fight: textures %zu, decoded %.1f M texels of %.1f M declared, atlas %.1f MB, %zu over budget\n",
                     st.textures, double(st.decoded) / 1e6, double(st.declared) / 1e6, double(st.bytes) / 1048576.0,
                     st.overflowed);
    }
    if (from_state_) {
        // HUD straight from the capture (hud.md fields; tools/refframes state.txt).
        hud_state_.timer = std::max(0, int(state_floats(cap, "timer").at(0)) / 60);
        for (int p = 0; p < 2; p++) {
            auto h = state_floats(cap, "p" + std::to_string(p) + "_hud");
            auto c = state_floats(cap, "p" + std::to_string(p) + "_char");
            if (h.size() == 3) {
                hud_state_.hp[p] = int(h[0]);
                hud_state_.maxhp[p] = std::max(1, int(h[1]));
                hud_state_.wins[p] = int(h[2]);
            }
            if (!c.empty())
                hud_state_.plate[p] = int(c[0]);
        }
        // Comparison regions for tools/refframes/framecmp.py: each fighter's projected bounds.
        if (!eng.options().shot_path.empty()) {
            std::ofstream rf(eng.options().shot_path + ".regions");
            rf << "hud 0 0 640 64\n";
            for (size_t i = 0; i < fighter_ranges_.size(); i++) {
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                for (size_t k = fighter_ranges_[i].first; k < fighter_ranges_[i].second; k++) {
                    float px = (verts_[k].x + 1.f) * 0.5f * float(rw_);
                    float py = (1.f - verts_[k].y) * 0.5f * float(rh_);
                    x0 = std::min(x0, px), x1 = std::max(x1, px);
                    y0 = std::min(y0, py), y1 = std::max(y1, py);
                }
                x0 = std::max(x0, 0.f), y0 = std::max(y0, 0.f);
                x1 = std::min(x1, float(rw_ - 1)), y1 = std::min(y1, float(rh_ - 1));
                if (x1 > x0 && y1 > y0) // on screen (clamped); a fighter fully off screen has no region
                    rf << "p" << i << " " << int(x0) << " " << int(y0) << " " << int(x1 - x0 + 1) << " "
                       << int(y1 - y0 + 1) << "\n";
            }
        }
    }
    // HUD text and the live fight state: the program tables and the record-1 atlas (text.md), and
    // the round state machine on its engine-owned RAM image (round_flow.md). Failure is not fatal -
    // the 3D frame renders without the overlay.
    {
        Bytes raw = eng.vfs().disc().boot_elf(); // must outlive the ElfImage (it borrows these bytes)
        ElfImage elf;
        std::string terr;
        if (elf.load(raw, terr) && text_.load_program(elf, terr) &&
            text_.load_record1(eng.vfs().read_record(1), terr))
            text_ok_ = true;
        if (text_ok_) {
            FightState::Options fo;
            fo.file[0] = u32(eng.options().file0);
            fo.file[1] = u32(eng.options().file1);
            fight_ok_ = fight_.init(elf, fo, terr);
        }
    }
    // HUD sprites (records 1096/1097); the state comes from fight_ every frame.
    hud_ok_ = hud_.load(eng.vfs(), err);
    if (hud_ok_ && getenv("T4R_PIC_DUMP")) // debug: every HUD picture, indexed
        for (int i = 0; i < hud_.picture_count(); i++) {
            const HudSprites::Pic& p = hud_.pic(i);
            char name[64];
            std::snprintf(name, sizeof name, "build/hudpic_%02d.png", i);
            write_png(name, p.w, p.h, reinterpret_cast<const u32*>(p.rgba.data()));
        }
    if (hud_ok_ && getenv("T4R_PLATE_DUMP")) { // debug: montage of all 24 plates, indexed
        Bytes grid(6 * 128 * 6 * 20 * 4, 0);
        for (int i = 0; i < hud_.plate_count(); i++)
            hud_.blit(reinterpret_cast<u32*>(grid.data()), 6 * 128, 6 * 20, hud_.plate(i), 0, 0,
                      hud_.plate(i).w, hud_.plate(i).h, 64 + (i % 6) * 128, 10 + (i / 6) * 20, 128);
        write_png("build/plates.png", 6 * 128, 6 * 20, reinterpret_cast<const u32*>(grid.data()));
    }
    stage_no_ = (rec - 991) / 4; // stage s owns records 991 + 4s ... 994 + 4s (modes.md §5.1)
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    window_ = SDL_CreateWindow("t4r fight (gpu)", rw_, rh_, SDL_WINDOW_HIDDEN);
    dev_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!dev_ || !window_ || !SDL_ClaimWindowForGPUDevice(dev_, (SDL_Window*)window_)) {
        err = std::string("gpu: ") + SDL_GetError();
        return false;
    }
    if (!rend_.create(dev_, rw_, rh_, verts_, opaque_n_, 0, err))
        return false;
    if (atlas_.height() > 0 && !rend_.set_atlas(dev_, atlas_.width(), atlas_.height(),
                                                 atlas_.indices().data(), atlas_.clut_rows(),
                                                 atlas_.cluts().data(), err))
        return false;
    rend_.set_fog_colour(lights.fogcol[0], lights.fogcol[1], lights.fogcol[2]);
    if (getenv("T4R_FIGHT_DEBUG")) { // the stage line is a debug aid, not part of the screen
        char buf[128];
        std::snprintf(buf, sizeof(buf), "stage rec %d, %zu tris, %s textures", rec, tris,
                      have_vram ? "with" : "no");
        info_ = buf;
    }
    ready_ = true;
    return true;
}

bool FightScreen::skin_from_ram(const std::vector<std::uint8_t>& ram, u32 fighter, Fighter& out) {
    if (fighter == 0 || size_t(fighter) + 0xF0C > ram.size())
        return false;
    const u32 rig = rd32(ram, fighter + 0xF08);
    if (rig == 0 || size_t(rig) + 0x198 > ram.size())
        return false;
    const u32 nb = rd32(ram, rig + 0x178), bones = rd32(ram, rig + 0x18C), bind = rd32(ram, rig + 0x194);
    if (nb == 0 || nb >= 512 || size_t(bones) + size_t(nb) * 0x90 > ram.size() ||
        size_t(bind) + size_t(nb) * 0x40 > ram.size())
        return false;
    std::vector<float> skin(size_t(nb) * 16);
    for (u32 k = 0; k < nb; k++) {
        float b[16], bi[16], w[16];
        std::memcpy(b, ram.data() + bind + 0x40 * k, sizeof b);
        std::memcpy(w, ram.data() + bones + 0x90 * k + 0x40, sizeof w);
        mat4_inv_rigid(b, bi);
        mat4_mul(bi, w, skin.data() + 16 * size_t(k));
    }
    out.chr.set_skin(skin, nb);
    out.captured = true;
    static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::memcpy(out.xform, kIdentity, sizeof out.xform);
    return true;
}

void FightScreen::rebuild_vertices() {
    // The stage in the game's order with each batch's GS blend (gs_blend.md); T4R_LEGACY_BLEND=1 keeps
    // the earlier opaque | transparent split for comparison.
    static const bool legacy = std::getenv("T4R_LEGACY_BLEND") != nullptr;
    verts_ = legacy ? stage_opaque_ : stage_ordered_;
    std::vector<GsDraw> draws;
    if (!legacy)
        draws = stage_draws_;
    const size_t fighters_first = verts_.size();
    fighter_ranges_.clear();
    for (Fighter& f : fighters_) {
        // The stance loops at one motion frame per display frame (the clock step 0x1000 seen in every
        // capture, skeleton.md §5.8; decoded at clock - 1). T4R_STATIC=1 freezes it at t = 0.9.
        // (The "fighters flip upside down" seen 2026-12-09 was a dangling bank span, fixed the same day.)
        u32 n = f.chr.frame_count(f.entry, f.shared);
        float t = animate_ && n > 1 ? float(frame_ % int(n - 1)) : 0.9f;
        if (!f.captured)
            f.chr.set_motion(f.entry, t, f.shared);
        const size_t first = verts_.size();
        build_char_scene(f.chr, cam_, f.xform, verts_, &atlas_, &char_lights_);
        fighter_ranges_.push_back({first, verts_.size()});
    }
    opaque_n_ = verts_.size();
    if (legacy) {
        verts_.insert(verts_.end(), stage_trans_.begin(), stage_trans_.end());
    } else {
        draws.push_back(GsDraw{fighters_first, opaque_n_ - fighters_first, 0, 0, true});
    }
    rend_.set_draws(std::move(draws));
}

void FightScreen::draw(Engine& eng, Framebuffer& fb) {
    if (!ready_)
        return;
    std::string err;
    if (frame_ > 0 && animate_) {
        rebuild_vertices();
        if (!rend_.set_vertices(dev_, verts_, opaque_n_, 0, err)) {
            fb.clear(rgba(0, 0, 0));
            fb.text(8, 8, "fight: " + err, rgba(255, 80, 80));
            return;
        }
    }
    if (!rend_.render(dev_, rgba_, err)) {
        fb.clear(rgba(0, 0, 0));
        fb.text(8, 8, "fight: " + err, rgba(255, 80, 80));
        return;
    }
    // One frame of the live round state machine, then the HUD over the 3D frame at the game's
    // 640x448 coordinates: sprites, top line, then the announcement slots (hud.md §6).
    if (fight_ok_ && !from_state_) {
        if (ko_next_ < ko_frames_.size() && frame_ >= ko_frames_[ko_next_].first) {
            fight_.set_health(ko_frames_[ko_next_].second, 0); // the round code ends the round
            ko_next_++;
        }
        // The live pad drives the fighters: the held bits (plus the --pad script) become the
        // game raw word and go through the ported pump in FightState::tick (input.md).
        fight_.tick(pad_game_raw(eng.pad_held(), eng.pad_state().lx, eng.pad_state().ly));
        if (seeded_ && fight_.seeded()) // the fight core's bones pose the fighters (shown next frame)
            for (size_t i = 0; i < fighters_.size() && i < 2; i++)
                skin_from_ram(fight_.ram(), fight_.fighter(int(i)), fighters_[i]);
        hud_state_.timer = std::max(0, fight_.timer() / 60);
        for (int i = 0; i < 2; i++) {
            hud_state_.hp[i] = fight_.hp(i);
            hud_state_.maxhp[i] = fight_.maxhp(i);
            hud_state_.wins[i] = fight_.wins(i);
            hud_state_.plate[i] = fight_.char_id(i);
        }
        hud_state_.rounds_to_win = fight_.rounds_to_win();
        // Match over: after the fade states, report the result and self-quit (the arcade ladder
        // drives the next fight). Without an end_result_ sink the screen just keeps rendering.
        if (fight_.match_over() && fight_.state() >= 0x1D && ++over_frames_ > 90 && end_result_) {
            *end_result_ = fight_.match_result() == 1 ? 1 : 2;
            quit_requested = true;
        }
    }
    // The live fight (seeded, T4R_LIVE_DISPATCH) fills the game's own HUD lists and prints the game's
    // own top line: draw those (hud.md §4, text.md §3.1). Otherwise the hand-built HUD stands in.
    const bool live_hud = fight_ok_ && !from_state_ && fight_.live();
    if (live_hud) {
        u32* px = reinterpret_cast<u32*>(rgba_.data());
        hud_lists_.draw_and_reset(fight_.ram_mut(), {px, rw_, rh_});
        if (text_ok_)
            for (const FightState::TextRun& t : fight_.text_runs())
                text_.draw({px, rw_, rh_}, t.x, t.y, t.font, t.colour, t.alpha, t.text);
    } else if (hud_ok_) {
        draw_fight_hud(hud_, hud_state_, reinterpret_cast<u32*>(rgba_.data()), rw_, rh_);
    }
    if (text_ok_ && !live_hud) {
        // The arcade top line as 0x1EAF10 prints it (hud.md §5): `STAGE %2d` then the elapsed
        // time as minutes, seconds and hundredths, from x 0x8C - 0x77, font 1, colour 4.
        const int n = fight_ok_ ? fight_.elapsed() : 0;
        const bool cap = n >= 100 * 60 * 60; // clamped to 99:59:99
        char top[64];
        std::snprintf(top, sizeof(top), "STAGE %2d  %02d:%02d:%02d", stage_no_, cap ? 99 : n / 60 / 60,
                      cap ? 59 : (n / 60) % 60, cap ? 99 : (n % 60) * 100 / 60);
        text_.draw({reinterpret_cast<u32*>(rgba_.data()), rw_, rh_}, 0x8C - 0x77, 4, 1, 4, 128, top);
    }
    if (text_ok_) {
        // Announcement slots: the caller queued a left/top corner; draw_centred wants the centre.
        for (const FightState::Slot& s : from_state_ ? std::vector<FightState::Slot>() : fight_.slots()) {
            float scale;
            int alpha;
            if (!FightState::slot_anim(s, scale, alpha))
                continue;
            const int w = text_.measure(s.text, s.font), h = s.font == 2 ? 30 : 52;
            text_.draw_centred(reinterpret_cast<u32*>(rgba_.data()), rw_, rh_,
                               s.x + int(w * scale) / 2, s.y + int(h * scale) / 2, s.font,
                               s.colour, alpha, s.text, scale);
        }
    }
    // Fade presentation for the end states (round_flow.md §2, fn 0x1BD968): state 0x1C ramps the
    // fade 0→64 over 30 frames then 64→128 over 30 more (fn 0x251848's argument, 0 = clear,
    // 128 = black); 0x1D/0x1E leave the fade as set. The ramp is skipped when a flow goes straight
    // to 0x1D (as a two-round match does), so the value is tracked, not assumed.
    if (fight_ok_) {
        int st = fight_.state(), n = fight_.state_frames();
        if (st == 0x1C)
            fade_ = n <= 29 ? n * 64 / 30 : std::min(64 + (n - 29) * 64 / 30, 128);
        else if (st < 0x1C)
            fade_ = 0;
        if (fade_ > 0) {
            u32* px = reinterpret_cast<u32*>(rgba_.data());
            for (int i = 0; i < rw_ * rh_; i++) {
                u32 p = px[i];
                auto dim = [&](int sh) {
                    return ((p >> sh) & 0xFFu) * uint32_t(128 - fade_) / 128u << sh;
                };
                px[i] = 0xFF000000u | dim(16) | dim(8) | dim(0);
            }
        }
    }
    ++frame_;
    // Nearest-neighbour scale from rw_ x rh_ into the framebuffer (stretch, no letterbox, first cut).
    const u32* src = reinterpret_cast<const u32*>(rgba_.data());
    u32* dst = fb.pixels();
    for (int y = 0; y < fb.height(); y++) {
        const u32* srow = src + size_t(y * rh_ / fb.height()) * rw_;
        u32* drow = dst + size_t(y) * fb.width();
        for (int x = 0; x < fb.width(); x++)
            drow[x] = srow[size_t(x) * rw_ / fb.width()] | 0xFF000000u; // alpha = GS dest alpha: drop it
    }
    static const bool show_info = std::getenv("T4R_FIGHT_INFO") != nullptr; // developer caption
    if (show_info)
        fb.text(8, 8, info_, rgba(255, 255, 255));
}

void FightScreen::on_pad(Engine&, uint32_t pressed) {
    if (pressed & kPadSelect)
        quit_requested = true;
    // Start is no longer special: it flows to the round code through the raw pad word.
}

FightScreen::~FightScreen() {
    if (dev_)
        rend_.destroy(dev_);
    if (dev_ && window_)
        SDL_ReleaseWindowFromGPUDevice(dev_, (SDL_Window*)window_);
    if (window_)
        SDL_DestroyWindow((SDL_Window*)window_);
    if (dev_)
        SDL_DestroyGPUDevice(dev_);
}

} // namespace t4r
