#include "fight/draw_prepare.h"

#include <algorithm>
#include <cstring>

#include "base/ee_float.h"
#include "fight/draw_nodes.h"

namespace t4r::fight {

namespace {
// Nobody has drawn from these places yet: each is looked at before it is used.
bool there(ByteSpan ram, u32 at, u32 bytes) { return at >= 0x1000 && at % 4 == 0 && at < ram.size() && bytes <= ram.size() - at; }

// list_textures, if the tag and what it refers to are there.
void textures(ByteSpan ram, gs::ModelSink& to, u32 owner, u32 tag) {
    if (!there(ram, tag, 16))
        return;
    const u32 word = rd32(ram, tag), id = word >> 28 & 7, n = word & 0xFFFF;
    const u32 list = id == 0 || id == 3 || id == 4 ? rd32(ram, tag + 4) & 0x1FFFFFFF : tag + 16;
    if (!there(ram, list, 16 * n))
        return;
    to.owner(owner);
    for (u32 at = list; at < list + 16 * n; at += 16)
        if (const u32 w = rd32(ram, at); (w >> 28 & 7) == 3 && (w & 0xFFFF) > 6)
            to.textures(ram, rd32(ram, at + 4), 16 * (w & 0xFFFF)); // which looks where it lies
    to.owner(0);
}
} // namespace

bool DrawPrepare::stage(ByteSpan ram, gs::ModelSink& to) {
    if (rd32(ram, 0x356C0C) == 0) // no stage that has not been drawn
        return false;
    begun_ = true;
    to.owner(0), to.textures_anew();
    for (u32 k = 0; k < 3; k++) {
        const u32 part = rd32(ram, 0x1B348D0 + 4 * k);
        if (!part || !there(ram, part, 0x400))
            continue;
        textures(ram, to, 0, part + 0x240);
        nodes(ram, part + 0x90, true);
        still_.all.emplace_back();
    }
    return true;
}

// The models of the objects of the list at `root` (docs/specs/draw_nodes.md).
void DrawPrepare::nodes(ByteSpan ram, u32 root, bool still) {
    u32 left = 4096;
    for (u32 node = rd32(ram, root + 0x8C); left > 0 && there(ram, node, 0xB0); node = rd32(ram, node + 0x8C), left--)
        if (const u32 model = rd32(ram, node + 0x98) & 0x1FFFFFFF; there(ram, model, 0x40)) {
            const u32 look = rd32(ram, node + 0x84), how = there(ram, look, 0x54) ? rd32(ram, look + 0x50) : 0;
            const bool fades = there(ram, look, 0x54) && node_fades(ram, node);
            items_.push_back({0, model, 0, fades, 0});
            if (!still)
                continue;
            gs::StillModel& m = still_.all.emplace_back();
            m.model = model, m.turned = how & 0x1000, m.fades = fades, m.faces = how & 0x2000;
            for (u32 r = 0; r < 4; r++)
                for (u32 c = 0; c < 4; c++)
                    m.world[r][c] = ee::to_host(rd32(ram, node + 16 * r + 4 * c));
        }
}

// A stage has up to five places to fight in, some of them far from each other. The fighters begin at a pair of marks there (round_places), and in a fight the
// camera stays within some 5,400 of the middle between them, wherever they go; rounded up generously. Which place it will be the game rolls when the round begins,
// and a throw can end at another, so it is all of them. What is made for these boxes is not used while the camera is outside.
void DrawPrepare::eyes(ByteSpan ram) {
    still_.walks = rd32(ram, 0x357D5C) >= 12; // Tekken Force: they begin at a place too, and leave it
    constexpr u32 kPlaces = 0x1B33B08;
    constexpr float kFar = 9000, kBelow = 500, kAbove = 3500;
    const u32 set = rd32(ram, kPlaces);
    if (!there(ram, set, 0x38))
        return;
    const u32 n = rd32(ram, set + 0x30), list = rd32(ram, set + 0x34);
    if (n == 0 || n > 8 || !there(ram, list, 0xD0 * n))
        return;
    for (u32 at = list; at < list + 0xD0 * n; at += 0xD0) {
        auto& box = still_.eyes.emplace_back();
        for (u32 c = 0; c < 3; c++) {
            const float mid = (ee::to_host(rd32(ram, at + 0x30 + 4 * c)) + ee::to_host(rd32(ram, at + 0x90 + 4 * c))) / 2;
            box.low[c] = mid - (c == 1 ? kBelow : kFar), box.high[c] = mid + (c == 1 ? kAbove : kFar);
        }
    }
}

// A mesh of two bones a corner, as has_jointed goes through it: a shadow's silhouette, or a bystander.
void DrawPrepare::silhouette(ByteSpan ram, u32 mesh) {
    if (!there(ram, mesh, 20))
        return;
    const u32 n = rd32(ram, mesh + 16);
    if (n > 256 || !there(ram, mesh + 20, 8 * n))
        return;
    u32 from = ((mesh + 15) & ~15u) + (rd32(ram, mesh + 12) & ~3u);
    for (u32 k = 0; k < n; k++) {
        const u32 bytes = 16 * (rd32(ram, mesh + 20 + 8 * k) & 0xFFFF);
        if (!there(ram, from, bytes))
            return;
        items_.push_back({gs::ModelSink::kPeople, from, bytes, 0x7E, 0x1C1}), from += bytes;
    }
}

// What is seen through, the flocks, and the people around the fight.
void DrawPrepare::rest(ByteSpan ram) {
    nodes(ram, 0x1B34900);
    const u32 flocks = rd32(ram, 0x357990), n = rd32(ram, 0x357994);
    if (n <= 64 && there(ram, flocks, 0x140 * n))
        for (u32 k = 0; k < n; k++)
            nodes(ram, flocks + 0x140 * k + 0x60);
    // Their images are still to be sent (draw_queued), so the first picture does the same once more; their meshes are the first words of the table's rows.
    if (rd32(ram, 0x357434) == 0)
        return;
    const u32 end = rd32(ram, 0x1D43670);
    for (u32 tag = 0x1D42C70; tag < end && tag < 0x1D43670; tag += 0x50)
        items_.push_back({gs::ModelSink::kPeople, tag, kTextures, 0, 0});
    for (u32 k = 0; k < 32 && k < rd32(ram, 0x357BD0); k++)
        silhouette(ram, rd32(ram, 0x1D42AF0 + 12 * k));
}

void DrawPrepare::fighter(ByteSpan ram, u32 rig) {
    silhouette(ram, rd32(ram, rig + 0x1D4));
    // Two models, and either may be the one a picture shows; the one that is chosen now comes last, so that its textures stay.
    const u32 now = rd32(ram, rig + 0x1EC) & 1;
    clothes(ram, rig, now ^ 1), clothes(ram, rig, now);
}

// As draw_rig_plain goes through it.
void DrawPrepare::clothes(ByteSpan ram, u32 rig, u32 which) {
    const u32 slot = rig + 0xB0 * which;
    if (!there(ram, slot, 0x220))
        return;
    const u32 model = rd32(ram, slot + 0x200);
    if (!there(ram, model, 0x88 + 2 * 0x28))
        return;
    items_.push_back({rig, slot + 0x210, kTextures, 0, 0});
    u32 base = 0, offset = 0;
    gs::RigBatch b{}; // the same with its bones, for the whole pass
    std::vector<gs::RigBatch> pass;
    bool good = true;
    const auto over = [&] {
        if (good && !pass.empty())
            items_.push_back({rig, u32(joins_.size()), kJoined, 0, 0}), joins_.push_back(std::move(pass));
        pass.clear(), b = {}, good = true;
    };
    for (u32 list = 0; list < 20; list++) { // ten a pass
        if (list == 10)
            over(), base = offset = 0;
        const u32 mesh = rd32(ram, model + 0x88 + 4 * list);
        if (!there(ram, mesh, 8))
            continue;
        const u32 n = rd32(ram, mesh);
        u32 entry = rd32(ram, mesh + 4);
        if (n > 4096 || !there(ram, entry, 16 * n))
            continue;
        for (const u32 end = entry + 16 * n; entry < end; entry += 16) {
            const u32 word = rd32(ram, entry), from = rd32(ram, entry + 4) & 0x1FFFFFFF, bytes = 16 * (word & 0xFFFF);
            if ((word >> 28 & 7) != 3)
                break;
            if ((rd32(ram, entry + 8) & 0xFFFFFF) == 0 && bytes == 0) { // so many bones follow
                if (from > n || entry + 16 * from >= end) {
                    good = false;
                    break;
                }
                for (u32 k = 0; k < from; k++) {
                    entry += 16;
                    const u32 slot = (rd32(ram, entry + 12) & 0x3FF) - 0x0E, bone = rd32(ram, entry + 4) & 0x1FFFFFFF;
                    if (slot % 4 || slot / 4 >= gs::MeshSkin::kBones || !there(ram, bone, 64))
                        good = false;
                    else
                        b.bone[slot / 4] = bone;
                }
            } else if (!there(ram, from, bytes)) {
                break;
            } else if (bytes == 16) { // the double buffer
                for (u32 k = 0; k < 4; k++)
                    if (const u32 code = rd32(ram, from + 4 * k); code >> 24 == 3)
                        base = code & 0x3FF;
                    else if (code >> 24 == 2)
                        offset = code & 0x3FF;
            } else {
                items_.push_back({rig, from, bytes, base, offset});
                b.at = from, b.bytes = bytes, b.base = base, b.offset = offset, pass.push_back(b);
            }
        }
    }
    over();
}

bool DrawPrepare::list(ByteSpan ram) {
    while (next_ == items_.size()) {
        if (turn_ == 4)
            return false;
        items_.clear(), joins_.clear(), next_ = 0;
        if (turn_++ == 2) {
            rest(ram);
            continue;
        }
        if (turn_ == 4) {
            if (eyes(ram); !still_.all.empty() && !still_.eyes.empty())
                items_.push_back({0, 0, kStill, 0, 0});
            continue;
        }
        const u32 who = rd32(ram, 0x2A9420 + 4 * (turn_ - 1));
        if (!there(ram, who, 0xF10))
            continue;
        if (const u32 rig = rd32(ram, who + 0xF08); there(ram, rig, 0x200))
            fighter(ram, rig);
    }
    return true;
}

void DrawPrepare::one(ByteSpan ram, gs::ModelSink& to) {
    const Item i = items_[next_++];
    if (i.bytes == kTextures)
        return textures(ram, to, i.owner, i.at);
    to.owner(i.owner);
    if (i.bytes == kStill) {
        next_ -= to.still(ram, still_);
    } else if (i.bytes == kJoined) {
        gs::MeshSkin lights;
        gs::ModelAt at;
        std::memset(static_cast<void*>(&lights), 0, sizeof lights), std::memset(static_cast<void*>(&at), 0, sizeof at);
        u32 first = 0;
        to.add_rig(ram, at, lights, joins_[i.at], first);
    } else if (i.bytes)
        to.has_posed(ram, i.at, i.bytes, i.base, i.offset);
    else
        to.has(ram, i.at, i.base != 0);
    to.owner(0);
}

} // namespace t4r::fight
