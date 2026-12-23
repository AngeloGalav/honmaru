#include "gs/mesh.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "gs/gs.h"
#include "gs/vif.h"

namespace t4r::gs {

namespace {
constexpr u32 kPlain = 0x295, kScroll = 0x456, kSkin = 0x58D, kSegment = 0x654, kWait = 0;
constexpr u32 kPlaces = 0x5E, kBonesAt = 0x0E;

// The block's VIF codes, run into a memory of its own; a program's input is what a mesh is made of.
class Baker final : public Vif1 {
  public:
    explicit Baker(Gs& nowhere) : Vif1(nowhere) {}
    Mesh mesh;
    bool good = true;

  protected:
    void xgkick(u32) override {}
    void micro(u32, const u8*, u32) override { good = false; }
    void run(u32 pc) override {
        mesh.calls++, mesh.last_pc = pc;
        if (pc == kSkin)
            return places();
        if (pc == kSegment)
            return segment();
        if (pc == kWait)
            return;
        if (pc != kPlain && pc != kScroll) {
            good = false;
            return;
        }
        for (u32 in = top; good;) {
            const u32 flags = word(in + 5, 0), n = flags & 0x7FFF;
            if (n == 0)
                break;
            if (in - top + 6 + 4 * n > 1024 || !header(in) || !strip_tag(in + 5)) {
                good = false;
                return;
            }
            strip(in, n, pc == kScroll);
            in += 6 + 4 * n;
            if (flags & 0x8000)
                break;
        }
    }

  private:
    u32 word(u32 q, u32 k) const {
        u32 v;
        std::memcpy(&v, mem + (q & 1023) * 16 + 4 * k, 4);
        return v;
    }
    float real(u32 q, u32 k) const {
        float v;
        std::memcpy(&v, mem + (q & 1023) * 16 + 4 * k, 4);
        return v;
    }
    // One tag of four registers; and the strip's: PRIM, and three registers a place.
    bool header(u32 q) const { return (word(q, 0) & 0x7FFF) == 1 && word(q, 1) >> 28 == 4 && (word(q, 1) >> 26 & 3) == 0; }
    bool strip_tag(u32 q) const {
        const u32 tag = word(q, 1);
        return tag >> 28 == 3 && (tag >> 26 & 3) == 0 && (tag >> 14 & 1) && (word(q, 2) & 0xFFF) == 0x412 && (tag >> 15 & 7) == 4;
    }

    // A fighter's batch: its places, on up to four bones each.
    struct Held {
        MeshCorner at;
        MeshHold hold;
    };
    std::vector<Held> held_;
    u32 header_ = 0;
    void places() {
        for (u32 q = kPlaces; good; q += 4) {
            Held h{};
            h.at.x = real(q, 0), h.at.y = real(q, 1), h.at.z = real(q, 2);
            for (u32 k = 0; k < 3; k++)
                h.hold.normal[k] = real(q + 1, k);
            for (u32 k = 0; k < 4; k++) {
                const u32 slot = u16(word(q + 3, k));
                if (!slot)
                    break;
                const u32 bone = (slot - kBonesAt) / 4;
                if (slot < kBonesAt || bone >= MeshSkin::kBones || (slot - kBonesAt) % 4)
                    good = false;
                h.hold.bone[k] = u8(bone), h.hold.weight[k] = real(q + 2, k);
                mesh.bones = std::max(mesh.bones, bone + 1);
            }
            good &= word(q + 1, 3) == 0 && held_.size() < 256; // no depth of its own
            held_.push_back(h);
            if (word(q + 2, 0) & 1)
                break;
        }
    }
    void segment() {
        for (u32 in = top; good;) {
            if (!(word(in, 1) & 0x4000))
                header_ = in, in += 5;
            const u32 flags = word(in, 0), n = flags & 0x7FFF;
            if (held_.empty() || !header(header_) || !strip_tag(in) || n > 341 || mesh.corners.size() + 2 * n > 65534) {
                good = false;
                return;
            }
            MeshPart p;
            for (u32 k = 0; k < 5; k++)
                for (u32 j = 0; j < 3; j++)
                    p.head[k][j] = word(header_ + k, j);
            p.prim = word(in, 1) >> 15 & 0x7FF;
            const u32 shine = u16(word(header_ + 1, 3)), turn = u16(word(in, 3));
            if (shine == 4 || shine == 5)
                p.shine = u8(shine - 3), p.shine_by = real(header_, 3), p.shine_doubled = u8(word(header_, 3) & 0xFF);
            else
                p.mirror = u16(word(header_ + 2, 2)) != 0;
            p.both_sides = turn & ~0x20u;
            const u32 base = u32(mesh.corners.size() / 2);
            for (u32 k = 0; k < n; k++) {
                const u32 q = in + 1 + k, place = u16(word(q, 2)), colour = u16(word(q, 3));
                if (place < kPlaces || (place - kPlaces) / 4 >= held_.size()) {
                    good = false;
                    return;
                }
                Held h = held_[(place - kPlaces) / 4];
                h.at.s = real(q, 0), h.at.t = real(q, 1);
                h.at.rgba = (word(colour, 0) & 255) | (word(colour, 1) & 255) << 8 | (word(colour, 2) & 255) << 16 | (word(colour, 3) & 255) << 24;
                p.low = std::min(p.low, u8(h.at.rgba >> 24)), p.high = std::max(p.high, u8(h.at.rgba >> 24));
                mesh.corners.push_back(h.at), mesh.corners.emplace_back();
                std::memcpy(&mesh.corners.back(), &h.hold, sizeof h.hold);
            }
            add(p, base, n, turn, 2);
            in += 1 + n;
            if (flags & 0x8000)
                break;
        }
    }

    void strip(u32 in, u32 n, bool scrolls) {
        MeshPart p;
        for (u32 k = 0; k < 5; k++)
            for (u32 j = 0; j < 3; j++)
                p.head[k][j] = word(in + k, j);
        p.prim = word(in + 5, 1) >> 15 & 0x7FF;
        const u32 turn = u16(word(in + 1, 3));
        p.backdrop = u16(word(in, 3)) != 0, p.both_sides = turn & ~0x20u, p.scrolls = scrolls;
        const bool painted = u16(word(in + 3, 3)) != 0;
        if (mesh.corners.size() + n > 65535) {
            good = false;
            return;
        }
        const u32 base = u32(mesh.corners.size());
        for (u32 k = 0; k < n; k++) {
            const u32 v = in + 6 + 4 * k;
            MeshCorner c{real(v + 3, 0), real(v + 3, 1), real(v + 3, 2), 0x80808080, real(v + 1, 0), real(v + 1, 1), real(v + 1, 2), 0};
            if (painted)
                c.rgba = (word(v, 0) & 255) | (word(v, 1) & 255) << 8 | (word(v, 2) & 255) << 16 | (word(v, 3) & 255) << 24;
            p.low = std::min(p.low, u8(c.rgba >> 24)), p.high = std::max(p.high, u8(c.rgba >> 24));
            mesh.corners.push_back(c);
        }
        add(p, base, n, turn, 1);
    }

    // The strip's triangles, their fronts all to one side; with the part before when nothing changes between them.
    void add(MeshPart& p, u32 base, u32 n, u32 turn, u32 step) {
        p.first = u32(mesh.order.size());
        for (u32 k = 2; k < n; k++) {
            const u32 a = base + k - 2, b = a + 1, c = a + 2;
            const auto same = [&](u32 i, u32 j) { return std::memcmp(&mesh.corners[i * step], &mesh.corners[j * step], 12) == 0; };
            if (same(a, b) || same(b, c) || same(a, c))
                continue; // the strip turns here
            const bool odd = (turn & 0x20) ^ (k & 1 ? 0 : 0x20); // the side test's bit, which changes before every place
            for (const u32 i : {odd ? a : b, odd ? b : a, c})
                mesh.order.push_back(u16(i));
        }
        p.count = u32(mesh.order.size()) - p.first;
        if (!p.count)
            return;
        if (!mesh.parts.empty())
            if (MeshPart& was = mesh.parts.back(); std::memcmp(was.head, p.head, sizeof p.head) == 0 && was.prim == p.prim && was.both_sides == p.both_sides &&
                                                   was.backdrop == p.backdrop && was.scrolls == p.scrolls && was.shine == p.shine && was.shine_doubled == p.shine_doubled &&
                                                   was.shine_by == p.shine_by && was.mirror == p.mirror) {
                was.count += p.count, was.low = std::min(was.low, p.low), was.high = std::max(was.high, p.high);
                return;
            }
        mesh.parts.push_back(p);
    }
};
} // namespace

std::shared_ptr<const Mesh> bake(ByteSpan block, u32 base, u32 offset) {
    static Gs nowhere;
    static std::atomic<u64> ids{0};
    Baker b(nowhere);
    const u32 buffer[2] = {0x03000000 | base, 0x02000000 | offset};
    b.feed(reinterpret_cast<const u8*>(buffer), sizeof buffer);
    b.feed(block.data(), block.size());
    if (!b.good || b.mesh.parts.empty())
        return nullptr;
    b.mesh.id = ++ids;
    return std::make_shared<Mesh>(std::move(b.mesh));
}

} // namespace t4r::gs
