#include "fight/stage_walk.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "base/ee_float.h"
#include "fight/draw_nodes.h"
#include "fight/real.h"

#if defined(T4R_CHECK_WALK)
#include <cstdio>
#endif

namespace t4r::fight {

namespace {
constexpr u32 kView = 0x2C66A0, kPlanes = kView + 0x150, kNear = kView + 0x1D0; // docs/specs/camera.md §2
constexpr u32 kScrolls = 0x400;                                                 // of the instance's flags: it goes on while out of view
constexpr u32 kCheckedAFrame = 16;

T4R_THREAD_LOCAL u32 s_made = 1;           // counts the stages
T4R_THREAD_LOCAL std::vector<u32> s_loose; // the objects that were touched in this one
T4R_THREAD_LOCAL StageWalk s_walks[4];
T4R_THREAD_LOCAL u32 s_uses = 0;
} // namespace

void stage_objects_anew() { stage_ahead_drop(), stage_ahead_may(), s_made++, s_loose.clear(); }
void stage_objects_again() { s_made++; }
u32 stage_objects_made() { return s_made; }

void stage_object_touched(ByteSpan, u32 node) {
    if (exact_picture) // which walks the objects themselves
        return;
    if (std::find(s_loose.begin(), s_loose.end(), node) == s_loose.end())
        s_loose.push_back(node), s_made++;
}

void stage_object_show(std::span<u8> ram, u32 node, u8 shown) {
    if (ram[node + 0xA6] != shown) {
        stage_ahead_drop(); // it was made with the other
        ram[node + 0xA6] = shown;
    }
    stage_object_touched(ram, node);
}

StageWalk* StageWalk::of(std::span<u8> ram, u32 root) {
    StageWalk* to = nullptr;
    for (StageWalk& w : s_walks)
        if (w.ram_ == ram.data() && w.root_ == root)
            to = &w;
    if (!to)
        for (StageWalk& w : s_walks)
            if (!to || w.used_ < to->used_)
                to = &w;
    to->used_ = ++s_uses, to->loose_ = &s_loose;
    if (const u32 node = std::exchange(to->written_, 0))
        stage_object_touched(ram, node);
    if (to->ram_ != ram.data() || to->root_ != root || to->made_ != s_made || to->first_ != rd32(ram, root + 0x8C)) {
        to->ram_ = ram.data(), to->root_ = root, to->made_ = s_made, to->first_ = rd32(ram, root + 0x8C);
        to->make(ram);
    }
    return to->n_ <= kMost ? to : nullptr;
}

bool StageWalk::still(ByteSpan ram, u32 root) const {
    return ram_ == ram.data() && root_ == root && made_ == s_made && first_ == rd32(ram, root + 0x8C) && written_ == 0 && n_ <= kMost;
}

StageWalk::Record StageWalk::record(ByteSpan ram, u32 node) {
    Record r{};
    for (u32 k = 0; k < 3; k++)
        r.at[k] = ee::to_host(rd32(ram, node + 0x50 + 4 * k));
    r.at[3] = ee::to_host(rd32(ram, node + 0x70));
    if (ram[node + 0xA5] != 0 || ram[node + 0xA6] == 0 || rd32(ram, node + 0x98) == 0)
        r.state = kOff;
    else if (rd32(ram, node + 0x5C) != 0x3F800000 || (rd32(ram, rd32(ram, node + 0x84) + 0x50) & kScrolls))
        r.state = kAlways;
    return r;
}

bool StageWalk::always(u32 node) const { return node == written_ || std::find(loose_->begin(), loose_->end(), node) != loose_->end(); }

void StageWalk::make(ByteSpan ram) {
    place_.clear(), node_.clear(), state_.clear(), n_ = 0, checked_ = 0;
    for (u32 node = first_; node; node = rd32(ram, node + 0x8C)) {
        if (++n_ > kMost)
            return;
        Record r = record(ram, node);
        if (always(node))
            r.state = kAlways;
        if (node_.size() % 4 == 0)
            place_.resize(place_.size() + 16);
        const size_t four = node_.size() / 4 * 16, lane = node_.size() % 4;
        for (size_t k = 0; k < 4; k++)
            place_[four + 4 * k + lane] = r.at[k];
        node_.push_back(node), state_.push_back(u8(r.state | (ram[node + 0xA4] ? kSeen : 0)));
    }
}

void StageWalk::begin(ByteSpan ram) {
    // Some of them are compared with the objects each frame, in case one is written where nobody says so.
    for (u32 k = 0; k < std::min(kCheckedAFrame, n_); k++, checked_++) {
        if (checked_ >= n_)
            checked_ = 0;
        if (state_[checked_] & kAlways)
            continue;
        const Record r = record(ram, node_[checked_]);
        const float* const at = &place_[checked_ / 4 * 16 + checked_ % 4];
        const u32 next = checked_ + 1 < n_ ? node_[checked_ + 1] : 0;
        if (at[0] == r.at[0] && at[4] == r.at[1] && at[8] == r.at[2] && at[12] == r.at[3] && (state_[checked_] & ~kSeen) == r.state && rd32(ram, node_[checked_] + 0x8C) == next)
            continue;
#if defined(T4R_CHECK_WALK)
        std::fprintf(stderr, "walk: %X of %X was written\n", node_[checked_], root_);
#endif
        written_ = node_[checked_];
        make(ram);
        break;
    }
    eye_.look(ram);
}

void OutOfView::look(ByteSpan ram) {
    const auto f = [&](u32 at) { return ee::to_host(rd32(ram, at)); };
    for (u32 r = 0; r < 4; r++)
        for (u32 k = 0; k < 3; k++)
            view[r][k] = f(kView + 16 * r + 4 * k);
    for (u32 s = 0; s < 2; s++) {
        for (u32 k = 0; k < 3; k++)
            sides[s][k] = f(kPlanes + 0x30 * s + 4 * k);
        size[s] = 1 + std::fabs(sides[s][0]) + std::fabs(sides[s][1]) + std::fabs(sides[s][2]);
    }
    near = f(kNear);
    shift = 1 + 1e-5f * (std::fabs(view[3][0]) + std::fabs(view[3][1]) + std::fabs(view[3][2]));
}

// The game's test (stage_fade.md §2, 4) with room for what is lost in the sums: a few in ten million of the numbers' sizes, against one in a hundred thousand and
// one more here.
u32 OutOfView::hidden(const float* p) const {
#if defined(__ARM_NEON)
    const float32x4_t x = vld1q_f32(p), y = vld1q_f32(p + 4), z = vld1q_f32(p + 8), reach = vld1q_f32(p + 12);
    const auto along = [&](u32 c) {
        return vaddq_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(x, view[0][c]), y, view[1][c]), z, view[2][c]), vdupq_n_f32(view[3][c]));
    };
    const float32x4_t a = vabsq_f32(along(0)), b = vabsq_f32(along(1)), c = along(2);
    const float32x4_t room = vaddq_f32(vmulq_n_f32(vaddq_f32(vaddq_f32(vabsq_f32(x), vabsq_f32(y)), vabsq_f32(z)), 1e-5f), vdupq_n_f32(shift));
    uint32x4_t out = vcltq_f32(vaddq_f32(vaddq_f32(c, reach), room), vdupq_n_f32(near));
    for (u32 s = 0; s < 2; s++) {
        const float32x4_t d = vmlsq_n_f32(vmlsq_n_f32(vmulq_n_f32(c, sides[s][2]), a, sides[s][0]), b, sides[s][1]);
        out = vorrq_u32(out, vcltq_f32(vaddq_f32(vaddq_f32(d, reach), vmulq_n_f32(room, size[s])), vdupq_n_f32(0)));
    }
    static const uint32_t kBits[4] = {1, 2, 4, 8};
    const uint32x4_t bits = vandq_u32(out, vld1q_u32(kBits));
    const uint32x2_t two = vorr_u32(vget_low_u32(bits), vget_high_u32(bits));
    return vget_lane_u32(vpadd_u32(two, two), 0);
#else
    u32 bits = 0;
    for (u32 j = 0; j < 4; j++) {
        const float x = p[j], y = p[4 + j], z = p[8 + j], reach = p[12 + j];
        const auto along = [&](u32 c) { return x * view[0][c] + y * view[1][c] + z * view[2][c] + view[3][c]; };
        const float a = std::fabs(along(0)), b = std::fabs(along(1)), c = along(2), room = (std::fabs(x) + std::fabs(y) + std::fabs(z)) * 1e-5f + shift;
        bool out = c + reach + room < near;
        for (u32 s = 0; s < 2; s++)
            out |= c * sides[s][2] - a * sides[s][0] - b * sides[s][1] + reach + room * size[s] < 0;
        bits |= u32(out) << j;
    }
    return bits;
#endif
}

} // namespace t4r::fight
