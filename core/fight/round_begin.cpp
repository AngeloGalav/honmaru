// The start of a fight (J8.5), ported from docs/specs/fight_states.md §6.

#include "fight/round_begin.h"
#include "base/rounding.h"

#include <algorithm>
#include <mutex>
#include <vector>

#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kKind = 0x2A8BF8, kFighters = 0x2A9420, kStride = 0xF20;
constexpr u32 kOne = 0x3F800000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

ee::F real(std::span<const u8> ram, u32 at) { return ee::F::raw(rd32(ram, at)); }

} // namespace

u32 fight_state_begin(std::span<u8> ram, StepCall call, u32 g) {
    const Out out{ram, call};
    out(0x268FF8);
    ram[g + 0x2C] = 0;
    for (u32 p = 0; p < 2; p++) // the computer takes the sides nobody plays
        out(0x197BA8, {p, out(0x197BF0, {p}) == 0});
    const u32 kind = rd32(ram, g);
    out(kind == 1 || kind == 10 ? 0x1FA7E0 : 0x1F0DD8);
    out(0x22A980, {out(0x197A98) == 5 ? 8u : 0u});
    const u32 a = out(0x197BC0, {0}), b = out(0x197BC0, {1});
    out(0x198B48, {u32(s32(s16(a))), u32(s32(s16(b)))});
    out(0x197A18, {11});
    return 1;
}

void fight_begin(std::span<u8> ram, StepCall call, bool cpu0, bool cpu1) {
    const Out out{ram, call};
    const u32 f0 = rd32(ram, kFighters), f1 = rd32(ram, kFighters + 4);
    const auto replay = [&] { return out(0x19AAA8) != 0; };
    const u32 others = out(0x1B9E08, {0});
    const s32 count = s32(out(0x1B9DF8));
    out(0x223C28, {out(0x197A98)});
    out(0x1A8F30);
    wr32(ram, 0x356078, 0);
    // The rounds to win, five at the most, and the rounds there can be.
    out(0x197B68, {replay() ? out(0x19ABA0) : ram[0x2A8C23]});
    if (out(0x197B78) > 5)
        out(0x197B68, {5});
    out(0x197B88, {out(0x197B78) * 2 - 1});
    for (u32 f : {f0, f1}) {
        out(0x1971D8, {f});
        wr16(ram, f + 0x8E, 0);
    }
    if (!replay()) {
        ram[f0 + 0x19D] = cpu0;
        ram[f1 + 0x19D] = cpu1;
    } else {
        out(0x19AB78, {f0});
        out(0x19AB78, {f1});
        out(0x2257E8, {f0, f1, out(0x19B250)});
    }
    for (s32 i = 0; i < count; i++) { // Tekken Force's others: a friend, or an enemy by the player's place
        const u32 f = others + kStride * u32(i), side = rd32(ram, f + 0x4C);
        wr16(ram, f + 0x8E, 0);
        ram[f + 0x19D] = side == 1 || side == 2 ? 2 : rd32(ram, f0 + 0x4C) == 6 ? 4 : 3;
    }
    out(0x225898, {f0, f1, 0, 0xFFFFFFFF});
    out(0x225480);
    if (out(0x1978A0) != 6) {
        if (rd32(ram, kKind) == 10) { // the exhibition changes its music every time
            const u32 side = (ram[kKind + 0x1E] + 1) & 1;
            ram[kKind + 0x1E] = u8(side);
            wr32(ram, kKind + 0x20, out(0x2226A0, {side}));
            out(0x19A338, {ram[kKind + 0x1E]});
        } else {
            out(0x19A338, {0xFFFFFFFF});
        }
    }
    out(0x2074F0);
    out(0x1B1FE0, {out(0x197A98)});
    out(0x1A7280);
    out(0x1D3E78);
    out(0x197DC0, {0});
    out(0x19AD98);
    out(0x1AAED0, {0});
    for (u32 p = 0; p < 2; p++)
        out(0x2155E8, {p, 1});
    out(0x215410, {0});
}

void fighter_health_set(std::span<u8> ram, u32 fighter) {
    constexpr u32 kBase = 0x309C38; // by game kind, then percents by character
    u32 base;
    switch (rd32(ram, kKind)) {
    case 3: { // VS: the side's handicap
        const u32 handicap = rd16(ram, 0x2A8C3E + 4 * u32(s32(s16(rd16(ram, fighter + 0x3C)))));
        const s32 v = s32(rd32(ram, kBase) * handicap) / 100;
        base = v > 0 ? u32(v) : 1;
        break;
    }
    case 4: base = rd32(ram, kBase + 0xC); break;
    case 6: base = rd32(ram, kBase + 4); break;
    case 8:
    case 9: base = rd32(ram, kBase + 0x14); break;
    default: base = rd32(ram, kBase); break;
    }
    const u32 percent = rd32(ram, 0x309C50 + 4 * u32(s32(s16(rd16(ram, fighter + 0x42)))));
    wr32(ram, fighter + 0x6C0, base * percent / 100);
}

void fight_music(std::span<u8> ram, StepCall call, u32 side) {
    const Out out{ram, call};
    constexpr u32 kMusic = 0x357788;
    if (out(0x1978A0) == 4 && out(0x225108, {1}) != 0) {
        const u32 music = out(0x2226F0, {out(0x197A98), side});
        wr32(ram, kMusic, music);
        if (s32(music) < 0)
            out(0x222F60, {0});
        else
            out(0x222EF0, {music});
    } else {
        wr32(ram, kMusic, 0xFFFFFFFF);
    }
    if (out(0x225108, {3}) == 0)
        out(0x221DD0);
    else
        out(0x224738, {out(0x197A98)});
}

u32 stage_music(std::span<u8> ram, StepCall call, s32 stage, u32 side) {
    constexpr u32 kByStage = 0x31ABF0, kAny = 0x31AC58;
    if (stage > 25)
        return rd32(ram, kByStage);
    const u32 music = rd32(ram, kByStage + 4 * u32(stage));
    if (music == 0x2C) // a stage without its own: any of nineteen
        return rd32(ram, kAny + 4 * Out{ram, call}(0x20E038, {19}));
    return side == 0 ? 0x27 : side == 1 ? 0x26 : music;
}

void stage_reverb(std::span<u8> ram, StepCall call, u32 stage) {
    const Out out{ram, call};
    if (s32(stage) < 0) {
        out(0x222C98, {0, 0, 0, 0});
        return;
    }
    const u32 r = out(0x226DF8, {stage});
    out(0x222C98, {rd32(ram, r), rd32(ram, r + 4), rd32(ram, r + 8), rd32(ram, r + 0xC)});
    wr32(ram, 0x1CCA8D0, r);
}

void sound_reverb_queue(std::span<u8> ram, u32 a, u32 b, u32 c, u32 d) {
    const u32 to = rd32(ram, 0x357A00); // the sound commands of this frame
    const u32 bytes[6] = {0xD0, a, b, b >> 8, c, d};
    for (u32 i = 0; i < 6; i++)
        ram[to + i] = u8(bytes[i]);
    wr32(ram, 0x357A00, to + 6);
    wr32(ram, 0x357A04, rd32(ram, 0x357A04) + 6);
}

void replay_match_info(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 R = 0x357DC0, kCopy = R + 0x5C; // the replay's header; in it the match's settings
    wr32(ram, 0x357798, 0);
    wr32(ram, 0x357794, 1);
    const bool replay = out(0x19AAA8) != 0;
    wr32(ram, 0x3577B8, 0);
    if (replay) { // the settings come from it
        out(0x1A7278, {rd32(ram, R + 0x4C)});
        wr32(ram, kKind, rd32(ram, kCopy));
        wr32(ram, kKind + 0x30, rd32(ram, kCopy + 0x30));
        for (u32 at : {0x15u, 0x16u, 0x18u, 0x19u})
            ram[kKind + at] = ram[kCopy + at];
        return;
    }
    wr32(ram, R + 0x4C, out(0x1A7270));
    for (u32 i = 0; i < 0x154; i += 4)
        wr32(ram, kCopy + i, rd32(ram, kKind + i));
    wr32(ram, R + 0x50, out(0x197AD8));
    wr32(ram, R + 0x54, out(0x1DE758));
    wr32(ram, R + 0x1B0, 0);
    wr32(ram, R + 0x1B4, out(0x197B38));
    for (u32 p = 0; p < 2; p++) {
        const u32 f = rd32(ram, kFighters + 4 * p);
        wr16(ram, R + 0x1B8 + 2 * p, rd16(ram, f + 0x40));
        wr16(ram, R + 0x1BC + 2 * p, rd16(ram, f + 0x42));
        wr16(ram, R + 0x1C0 + 2 * p, rd16(ram, f + 0x48));
        wr16(ram, R + 0x1C4 + 2 * p, ram[f + 0x19D]);
    }
    const u16 stage = u16(out(0x197A98));
    wr16(ram, R + 0x1C8, stage == 11 ? 9 : stage);
    wr16(ram, R + 0x1CA, u16(out(0x1A7270)));
}

void wave_clear(std::span<u8> ram, u32 wave) {
    for (u32 at : {0x00u, 0x04u, 0x44u})
        wr32(ram, wave + at, 0);
    wr32(ram, wave + 0x40, 1);
    for (u32 at : {0x30u, 0x54u, 0x58u})
        wr32(ram, wave + at, kOne);
}

void stage_waves_begin(std::span<u8> ram, StepCall call, u32 stage) {
    const Out out{ram, call};
    for (u32 i = 0; i < 3; i++)
        out(0x1B1FB0, {0x3580F0 + 0x1060 * i});
    const u32 list = 0x30A710 + 8 * stage, waves = rd32(ram, list + 4);
    for (s32 i = 0; i < s32(rd32(ram, list)); i++) {
        const u32 w = waves + 0x20 * u32(i);
        out(0x1B1D70, {w + 0x10, rd32(ram, w)}, {rd32(ram, w + 4), (real(ram, w + 8) * ee::F{1.0f}).bits});
    }
}

// The flow's ticks (0x1B1B50) of all of `rounds` times round the ring but the last ones, without what the next times write over.
// How many times are left. It always starts from (1, 1, 1), so where it gets to is kept: a million steps take a second on a small console.
namespace {
std::mutex flow_lock;
std::vector<FlowPlace> flow_places;
}
std::vector<FlowPlace> flow_known() {
    const std::lock_guard l(flow_lock);
    return flow_places;
}
void flow_know(std::span<const FlowPlace> places) {
    const std::lock_guard l(flow_lock);
    flow_places.insert(flow_places.end(), places.begin(), places.end());
}
FlowPlace flow_place(u64 steps, u32 dt, u32 beta) {
    {
        const std::lock_guard l(flow_lock);
        for (const FlowPlace& k : flow_places)
            if (k.steps == steps && k.dt == dt && k.beta == beta)
                return k;
    }
    using namespace ee;
    u32 x = kOne, y = kOne, z = kOne;
    for (u64 k = 0; k < steps; k++) { // flow_lorenz_step, without its place on the ring
        const u32 nx = fast::add(x, fast::mul(fast::mul(fast::add(y, neg(x)), 0x41200000u), dt));
        const u32 ny = fast::add(y, fast::mul(fast::add(fast::mul(x, fast::add(0x41E00000u, neg(z))), neg(y)), dt));
        z = fast::add(z, fast::mul(fast::add(fast::mul(x, y), neg(fast::mul(z, beta))), dt));
        x = nx, y = ny;
    }
    const FlowPlace p{steps, dt, beta, x, y, z, 0};
    const std::lock_guard l(flow_lock);
    flow_places.push_back(p);
    return p;
}
constexpr u32 kWaveRounds = 0x400;

u32 wave_ahead(std::span<u8> ram, u32 w, u32 rounds) {
    const s32 n = s32(rd32(ram, w + 0x40));
    const u32 at = rd32(ram, w + 0x44), dt = rd32(ram, 0x354F68), beta = rd32(ram, 0x354F6C);
    if (n < 0 || at >= 0x400 || rounds < 2)
        return rounds;
    for (const u32 k : {0x48u, 0x4Cu, 0x50u})
        if (rd32(ram, w + k) != kOne)
            return rounds;
    const u32 ticks = (0x400 - at) + (rounds - 2) * 0x400; // the first round is what is left of the ring
    const FlowPlace p = flow_place(u64(ticks) * u32(n), dt, beta);
    wr32(ram, w + 0x48, p.x), wr32(ram, w + 0x4C, p.y), wr32(ram, w + 0x50, p.z);
    wr32(ram, w + 4, rd32(ram, w + 4) + ticks);
    wr32(ram, w + 0x44, 0);
    return 1;
}

u32 wave_begin(std::span<u8> ram, StepCall call, u32 at, u32 kind, ee::F f12, ee::F f13) {
    const Out out{ram, call};
    u32 i = 0;
    while (i < 3 && rd32(ram, 0x3580F0 + 0x1060 * i) != 0) // a free one
        i++;
    if (i == 3)
        return 0;
    const ee::F x = real(ram, at), z = real(ram, at + 8), zero{0.0f}, one{1.0f};
    if (x == zero || z == zero)
        return 0;
    const u32 w = 0x3580F0 + 0x1060 * i;
    wr32(ram, w, 1);
    wr32(ram, w + 0x40, kind);
    for (u32 k : {0x48u, 0x4Cu, 0x50u})
        wr32(ram, w + k, kOne);
    // The unit vector across its way, and its way.
    const ee::F across = ee::sqrt(real(ram, 0x354F70) / (x * x / (z * z) + one));
    wr32(ram, w + 0x20, across.bits);
    wr32(ram, w + 0x24, 0);
    wr32(ram, w + 0x28, (z / x * across).bits);
    wr32(ram, w + 0x2C, kOne);
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, w + 0x10 + k, rd32(ram, at + k));
    out(0x1D4E20, {w + 0x10, w + 0x10}, {ee::sqrt(x * x + z * z).bits});
    const ee::F slope = real(ram, w + 0x18) / real(ram, w + 0x10);
    wr32(ram, w + 0x30, f13.bits);
    wr32(ram, w + 8, f12.bits);
    wr32(ram, w + 0x3C, (one / f12).bits);
    wr32(ram, w + 0x34, slope.bits);
    wr32(ram, w + 0x38, (ee::F{-1.0f} / slope).bits);
    // It starts already rolling: 0x400 times round its ring. Only the last time's places stay in it, so the others are run without.
    const u32 rounds = wave_ahead(ram, w, kWaveRounds);
    for (u32 k = 0; k < rounds; k++)
        while (out(0x1B1B50, {w}) != 0) {
        }
    return 1;
}

std::function<void()> waves_beforehand(std::span<const u8> ram) {
    std::vector<u64> steps;
    for (u32 stage = 0; stage < 26; stage++) {
        const u32 list = 0x30A710 + 8 * stage, count = rd32(ram, list), waves = rd32(ram, list + 4);
        for (u32 i = 0; i < count && count <= 3 && waves + 0x20 * count <= ram.size(); i++)
            if (const s32 n = s32(rd32(ram, waves + 0x20 * i)); n >= 0) // the ring from its first place
                if (const u64 k = u64(kWaveRounds - 1) * 0x400 * u32(n); std::find(steps.begin(), steps.end(), k) == steps.end())
                    steps.push_back(k);
    }
    return [steps, dt = rd32(ram, 0x354F68), beta = rd32(ram, 0x354F6C)] {
        const ee::Chopping chopping; // maybe on another thread
        for (const u64 k : steps)
            flow_place(k, dt, beta);
    };
}

void first_taunt_pick(std::span<u8> ram, StepCall call) {
    u32 f = rd32(ram, kFighters);
    if (ram[f + 0x19D] != 0)
        f = rd32(ram, kFighters + 4);
    const u32 moves = rd32(ram, f + 0x54), other = Out{ram, call}(0x1B7390, {f}) != 0;
    wr32(ram, 0x2B61E0, other);
    wr32(ram, 0x2B61E4,
         s32(rd32(ram, moves + 0x170)) < 1 ? 0 : u32(s32(s16(rd16(ram, rd32(ram, moves + 0x16C) + 4 * other)))));
    wr32(ram, 0x2B61E8, 0);
}

void rows_1b217c0_clear(std::span<u8> ram) {
    for (u32 i = 0; i < 2; i++) {
        for (u32 at = 0; at < 0x20; at += 4)
            wr32(ram, 0x1B217C0 + 0x50 * i + at, 0);
        wr16(ram, 0x357980 + 2 * i, 0);
    }
    wr16(ram, 0x357978, 0);
    for (u32 at = 0; at < 0x10; at += 4)
        wr32(ram, 0x1B21920 + at, 0);
}

void vec_divide(std::span<u8> ram, u32 to, u32 from, ee::F by) { // the fourth word stays
    const ee::F q = ee::F{1.0f} / by;
    const u32 w = rd32(ram, from + 0xC);
    for (u32 at = 0; at < 12; at += 4)
        wr32(ram, to + at, (real(ram, from + at) * q).bits);
    wr32(ram, to + 0xC, w);
}

void hud_counters_clear(std::span<u8> ram) {
    for (u32 i = 0; i < 5; i++) {
        const u32 from = 0x310210 + 0x10 * i, to = 0x39AE40 + 0x14 * i;
        wr32(ram, to, rd32(ram, from));
        wr32(ram, to + 4, 0);
        wr32(ram, to + 8, rd32(ram, from + 0xC));
        wr32(ram, to + 0x10, 0);
    }
    wr32(ram, 0x35792C, 0);
    wr32(ram, 0x356900, 0);
}

void film_begin(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kFilm = 0x1D84098, kPlayer = 0x2DFBB8;
    const u32 tracks = out(0x205E18, {0x6E}), room = out(0x205E18, {0x6F});
    out(0x267690, {kFilm, tracks, 300, room, 0x57800});
    out(0x268400, {kPlayer, kFilm});
    out(0x2686A0, {kPlayer});
}

void stage_sound_play(std::span<u8> ram, StepCall call, u32 volume, u32 id, s32 owner) {
    const Out out{ram, call};
    if (owner < 1) {
        out(0x224758, {id, 0, 0x207, 0}, {volume, volume});
        return;
    }
    for (u32 i = 0; i < 6; i++) {
        const u32 r = 0x1CC9CC8 + 0x10 * i;
        if (s32(rd32(ram, r)) >= 0)
            continue;
        wr32(ram, r, u32(owner));
        wr32(ram, r + 0xC, volume);
        wr16(ram, r + 4, u16(id));
        break;
    }
    out(0x224758, {id, 0, 0x207, 0}, {volume, 0});
}

void stage_sound_place(std::span<u8> ram, StepCall call, u32 to, u32 id) {
    const u32 stage = Out{ram, call}(0x20CAB8, {0}); // the stage's record: its marked places
    if (stage == 0)
        return;
    const u32 count = rd32(ram, stage + 0x40), places = rd32(ram, stage + 0x44);
    for (u32 i = 0; i < count; i++) {
        const u32 p = places + 0x70 * i;
        if (rd32(ram, p + 0x60) != id)
            continue;
        for (u32 k = 0; k < 12; k += 4)
            wr32(ram, to + k, rd32(ram, p + 0x30 + k));
        wr32(ram, to + 0xC, kOne);
        return;
    }
}

void stage_sounds_begin(std::span<u8> ram, StepCall call, u32 stage) {
    const Out out{ram, call};
    constexpr u32 kSounds = 0x1CC9D30; // 0x40 each: ids, a place, a parameter, the routine that updates it
    constexpr u32 kSteady = 0x2225F8;
    const auto sound = [&](u32 i, u32 id, u32 update) {
        wr16(ram, kSounds + 0x40 * i + 4, u16(id));
        wr32(ram, kSounds + 0x40 * i + 0x38, update);
    };
    const auto both = [&](u32 id, u32 volume = kOne) { out(0x221650, {id, 0}, {volume}); };
    const auto play = [&](u32 id, bool left, bool right, u32 flag) {
        out(0x224758, {id, 0, 0x207, flag}, {left ? kOne : 0, right ? kOne : 0});
    };
    wr32(ram, 0x1CC9CB0, stage);
    wr32(ram, 0x1CC9CBC, 0);
    out(0x222408);
    for (u32 i = 0; i < 6; i++) {
        const u32 r = 0x1CC9CC8 + 0x10 * i;
        wr32(ram, r, 0xFFFFFFFF);
        wr16(ram, r + 4, 0);
        wr32(ram, r + 0xC, 0);
        wr32(ram, r + 8, 0);
    }
    out(0x221DD0);
    switch (stage) {
    case 0:
        sound(0, 0xD6, kSteady);
        both(0xD6, 0x3F000000);
        if (out(0x1A8918, {kSounds + 0x50, 100}) != 0) {
            sound(1, 0xD7, 0x2225B0);
            play(0xD7, true, true, 1);
        }
        if (out(0x1A8918, {kSounds + 0x90, 101}) != 0) {
            sound(2, 0xD8, 0x221A08);
            play(0xD8, true, true, 1);
        }
        sound(3, 0xD9, 0x221A58);
        wr32(ram, kSounds + 0xC0 + 0x30, 480);
        break;
    case 1: {
        for (u32 i = 0; i < 3; i++) {
            sound(i, 0xDA + i, kSteady);
            both(0xDA + i);
        }
        const s32 others = s32(out(0x1B9DF8));
        for (s32 i = 0; i < (others < 4 ? others : 3); i++) {
            sound(3 + u32(i), 0xDD + u32(i), 0x221AD0);
            wr32(ram, kSounds + 0x40 * (3 + u32(i)) + 0x34, u32(i));
            play(0xDD + u32(i), true, true, 1);
        }
        break;
    }
    case 2:
        sound(0, 0xE1, kSteady);
        play(0xE1, true, false, 0);
        sound(1, 0xE2, kSteady);
        play(0xE2, false, true, 0);
        break;
    case 3:
        sound(0, 0xE3, kSteady);
        play(0xE3, true, true, 0);
        break;
    case 4:
        for (u32 i = 0; i < 4; i++) {
            sound(i, 0xE4 + i, kSteady);
            play(0xE4 + i, i % 2 == 0, i % 2 == 1, 0);
        }
        break;
    case 5:
        for (u32 k = 0; k < 0x20; k += 4)
            wr32(ram, kSounds + 0x10 + k, rd32(ram, 0x31A520 + k));
        sound(0, 0xE8, 0x2224E8);
        wr16(ram, kSounds + 6, 0xE9);
        play(0xE8, true, false, 1);
        play(rd16(ram, kSounds + 6), false, true, 1);
        break;
    case 6:
        for (u32 i = 0; i < 2; i++) {
            sound(i, 0xEA + i, kSteady);
            play(0xEA + i, i == 0, i == 1, 0);
        }
        break;
    case 8:
    case 9: {
        const u32 id = stage == 8 ? 0xEC : 0x107;
        sound(0, id, kSteady);
        both(id);
        sound(1, id + 3, 0x221B58);
        sound(2, id + 2, 0x221C70);
        break;
    }
    case 13:
        sound(0, 0x117, 0x221CF0);
        play(0x117, true, true, 0);
        break;
    default:
        break;
    }
}

void stage_sound_waver(std::span<u8> ram, StepCall call, u32 sound) { // up and down with a sine; full in state 17
    const Out out{ram, call};
    const u32 zone = out(0x25C5F0); // Tekken Force's zone in play
    if (const u32 id = zone != 0 ? rd32(ram, zone + 0x4C) : 3; id >= 3 && id < 7)
        return;
    u32 loud = 0x3F800000;
    if (out(0x1BB590) != 17) {
        const u32 turn = rd32(ram, 0x356D80), a = turn & 0xFFFF;
        const u32 angle = a < 0x8000 ? ee::mul(rd32(ram, 0x3557C8), ee::from_int(s32(a))) : ee::mul(ee::from_int(s32(a) - 0x10000), rd32(ram, 0x3557CC));
        const u32 args[1] = {angle};
        loud = ee::add(ee::mul(call(ram, 0x297B30, nullptr, 0, args, 1), rd32(ram, 0x3557D0)), rd32(ram, 0x3557D4));
        wr32(ram, 0x356D80, (turn + 0x69) & 0xFFFF);
    }
    const u32 id[1] = {rd16(ram, sound + 4)}, both[2] = {loud, loud};
    call(ram, 0x2246E8, id, 1, both, 2);
}

u32 fight_state_entrance(std::span<u8> ram, StepCall call, u32 g) {
    const Out out{ram, call};
    const u32 f0 = rd32(ram, kFighters), f1 = rd32(ram, kFighters + 4);
    const auto kind = [&] { return rd32(ram, kKind); };
    const auto stage = [&] { return rd32(ram, kKind + 0x30); };
    const auto cpu = [&](u32 f) { return u32(ram[f + 0x19D]); };
    // Is one of the two played by a person (who 0) or the computer (who 1), with this character?
    const auto is = [&](u32 who, u32 character) {
        return (cpu(f0) == who && rd16(ram, f0 + 0x42) == character) ||
               (cpu(f1) == who && rd16(ram, f1 + 0x42) == character);
    };
    const auto once = [&](u32 done) { // an entrance shown once in a ladder
        ram[g + 0x17] = 1;
        ram[g + done] = 1;
    };
    const auto pick = [&]() -> u32 {
        if (kind() == 8)
            return 0x16;
        if (kind() == 7)
            return 0x18;
        if (out(0x25C028, {0x10}) != 0)
            return out(0x197A98) == 13 ? 0x11 : 0x12;
        if (rd32(ram, 0x356078) != 0)
            return 5;
        if (stage() == 6 && kind() == 2 && is(0, 14))
            return 0x1B;
        if (stage() == 7 && kind() == 2 && ram[g + 0x18] == 0 && is(0, 14)) {
            once(0x18);
            return 0x1C;
        }
        if (stage() == 6 && kind() == 2 && is(0, 9))
            return 0x1E;
        if (stage() == 7 && kind() == 2 && ram[g + 0x19] == 0 && is(0, 13)) {
            once(0x19);
            return 0x1F;
        }
        if (stage() == 7 && ram[g + 0x17] == 0 && is(1, 13)) {
            ram[g + 0x17] = 1;
            out(0x1E7BA8, {ram[g + 0x24]});
            return 9;
        }
        if (kind() == 10 && (rd16(ram, f0 + 0x40) == 9 || rd16(ram, f1 + 0x40) == 9)) {
            ram[g + 0x1D] = 1;
            return 0x1A;
        }
        const bool against = cpu(f0) == 1 && cpu(f1) == 0; // the challenger is on the second side
        ram[g + 0x14] = against;
        if (against)
            return ram[g + 0x16] == 0 ? 3 : 2;
        return !(cpu(f0) == 1 && cpu(f1) == 1) && ram[g + 0x15] != 0 ? 3 : 2;
    };
    ram[g + 0x1D] = 0;
    if (out(0x19AA98) != 0) { // asked for by the last fight
        out(0x198DD0, {0x10});
        out(0x19AAD8, {0});
    } else {
        out(0x198DD0, {pick()});
    }
    if (rd32(ram, 0x3564B4) == 0) {
        wr32(ram, 0x3564B4, 1);
        out(0x250CD8, {0x10, 0, 0, 0});
    }
    out(0x197A68, {1});
    out(0x224B78);
    const bool demo = kind() == 1 || kind() == 10;
    if (demo)
        out(0x1BB6C0, {0});
    ram[g + 0x10] = 0;
    if (!demo)
        out(0x1F1530);
    out(0x1EFCE8);
    out(0x197A18, {13});
    return 1;
}

void ladder_replace_stage(std::span<u8> ram, s32 count) {
    for (s32 i = 0; i < count; i++) {
        const u32 at = 0x36C578 + 4 * u32(i);
        if (rd32(ram, at) != 11)
            continue;
        wr32(ram, at, 9);
        return;
    }
}

void score_begin(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 p = 0; p < 2; p++) {
        for (u32 at = 0; at < 0x20; at += 4)
            wr32(ram, 0x396F30 + 0x20 * p + at, 0);
        for (u32 at = 0; at < 0x40; at += 4)
            if (at % 0x10 != 0xC)
                wr32(ram, 0x396EB0 + 0x40 * p + at, 0);
        wr32(ram, 0x3578E8 + 4 * p, 0);
    }
    out(0x1F0E30);
    out(0x1F1228);
    wr32(ram, 0x3568B0, 0);
}

void score_rounds_count(std::span<u8> ram) {
    const bool team = rd32(ram, kKind) == 4;
    for (u32 p = 0; p < 2; p++) {
        const u32 r = 0x392E70 + 0x1C * p;
        for (u32 at : {0x0u, 0x4u, 0xCu})
            wr32(ram, r + at, 0);
        u32 won = 0;
        if (team) { // the fights so far: this side's, and the draws
            for (u32 i = 0; i < 15; i++) {
                const u32 who = rd16(ram, 0x2A8C40 + 2 * i);
                won += who == p + 1 || who == 3;
            }
        } else {
            won = u32(s32(s16(rd16(ram, rd32(ram, kFighters + 4 * p) + 0x8E))));
        }
        wr32(ram, r + 8, won);
    }
}

void score_marks_clear(std::span<u8> ram) {
    for (u32 i = 0; i < 0x80; i++)
        wr32(ram, 0x392EB4 + 0x80 * i, 0);
}

} // namespace t4r::fight
