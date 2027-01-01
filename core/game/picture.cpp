#include "base/rounding.h"
#include "base/probe.h"
#include "game/picture.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "fight/draw_fighters.h"
#include "fight/dispatch.h"
#include "fight/draw_frame.h"
#include "fight/draw_nodes.h"
#include "platform/side.h"

namespace t4r {

constexpr u32 kSoon = 600; // frames
constexpr size_t kSplits = 8; // sets of looks of one model that are split and joined: each may be another mesh for the painter
// Of the next fight's models, a picture of the VS screen (which stays until all are made: fight/fight_load.h, vs_held).
constexpr u32 kToldAPicture = 8;                             // new textures for the painter
constexpr auto kPreparedTime = std::chrono::milliseconds(4); // where no helper makes them: as many as begin within so long, one at the least

#if defined(T4R_CHECK_KEPT) // says so where something taken for what it was is not
constexpr bool kCheckKept = true;
#else
constexpr bool kCheckKept = false;
#endif

bool GamePicture::Models::look(Known& k) {
    gs::Images& images = now_->images;
    now_->sheets.packs = stock_.packs;
    if (!k.looks || !images.still(k.under)) {
        made++;
        k.under.clear();
        auto looks = std::make_shared<std::vector<std::shared_ptr<const gs::Material>>>();
        for (const gs::MeshPart& p : k.mesh->parts)
            looks->push_back(images.material(p, k.under));
        const bool same = k.looks && *k.looks == *looks; // the images that came were the same ones
        k.looks = std::move(looks), images.made(k.under);
        const bool all = k.all = std::find(k.looks->begin(), k.looks->end(), nullptr) == k.looks->end();
        if (!same) {
            const auto known = std::find_if(k.before.begin(), k.before.end(), [&](const auto& b) { return *b.looks == *k.looks; });
            if (known != k.before.end()) {
                k.looks = known->looks, k.solid = known->solid, k.joined = known->joined, k.faded = known->faded, k.tried = known->tried;
            } else {
                const bool may = all && k.before.size() < kSplits;
                k.solid = may && stock_.solids ? gs::split_solid(*k.mesh, *k.looks, now_->texels) : gs::Solid{};
                k.joined = {nullptr, k.solid.mesh ? k.solid.looks : k.looks, false};
                if (k.solid.mesh)
                    k.solid.row = gs::Runs::kind(*k.solid.mesh, *k.solid.looks);
                if (may && stock_.joins && k.mesh->pairs == 1)
                    k.joined = gs::join_pairs(*k.mesh, *k.looks, now_->texels, stock_.solids);
                else
                    k.joined.mesh = may && stock_.joins ? gs::join_parts(k.solid.mesh ? *k.solid.mesh : *k.mesh, k.joined.looks, now_->texels, k.joined.turned, stock_.sheets ? &now_->sheets : nullptr) : nullptr;
                if (k.joined.mesh)
                    k.joined.row = gs::Runs::kind(*k.joined.mesh, *k.joined.looks);
                k.faded = {}, k.tried = !may;
                if (may)
                    k.before.push_back({k.looks, k.solid, k.joined, {}});
            }
            k.row = gs::Runs::kind(*k.mesh, *k.looks);
        }
    }
    if (k.fades && !k.tried && stock_.joins && k.all) {
        k.tried = true, k.faded = {nullptr, k.looks, true};
        k.faded.mesh = gs::join_parts(*k.mesh, k.faded.looks, now_->texels, k.faded.turned, stock_.sheets ? &now_->sheets : nullptr, true);
        if (k.faded.mesh)
            k.faded.row = gs::Runs::kind(*k.faded.mesh, *k.faded.looks);
        for (Known::Made& b : k.before)
            if (*b.looks == *k.looks)
                b.faded = k.faded, b.tried = true;
    }
    from_ = &k, lit_ = !k.mesh->shades.empty(), bones_ = k.mesh->bones;
    return k.all;
}

namespace {
// What is only added to the picture has its strength in the blend's own number, another for each: of the Mall's fountain every drop was a draw by itself,
// some two hundred of them. In the corners' colours the strength is the same light, and they are all alike.
constexpr u64 kAdds = 0x68, kWhole = 128; // the colour times that number (128 is one), and what is there
bool adds(const gs::FlatLook& look) { return (look.blend & 0xFF) == kAdds && (look.prim & 0x70) == 0x50; } // with a texture and without fog
gs::FlatLook at_one(const gs::FlatLook& look) {
    gs::FlatLook one = look;
    one.blend = (look.blend & ~(0xFFull << 32)) | kWhole << 32;
    return one;
}
u32 strength(const gs::FlatLook& look) { return u32(look.blend >> 32 & 0xFF); }
u32 brightest(std::span<const gs::FlatCorner> corners) {
    u32 most = 0;
    for (const gs::FlatCorner& c : corners)
        most = std::max({most, c.rgba & 255, c.rgba >> 8 & 255, c.rgba >> 16 & 255});
    return most;
}
u32 brightest(const gs::Material& m) {
    if (!m.tex || !m.colours || m.how != 0 || m.tex->idx.empty())
        return 255;
    std::array<bool, 256> used{};
    for (const u8 i : m.tex->idx)
        used[i] = true;
    u32 most = 0;
    for (size_t i = 0; i < 256; i++)
        if (const u32 c = (*m.colours)[i]; used[i])
            most = std::max({most, c & 255, c >> 8 & 255, c >> 16 & 255});
    return most;
}
// The corners with so much of their colour. Where that is more than a corner can have, the rest comes in the same shapes once more.
void add_lit(std::vector<gs::FlatCorner>& to, std::span<const gs::FlatCorner> corners, u32 by) {
    const bool twice = (brightest(corners) * by + 64) >> 7 > 255;
    for (u32 turn = 0; turn < (twice ? 2u : 1u); turn++)
        for (gs::FlatCorner c : corners) {
            const auto part = [&](u32 at) {
                const u32 all = ((c.rgba >> at & 255) * by + 64) >> 7; // at most 508
                return (turn ? all - std::min(all, 255u) : std::min(all, 255u)) << at;
            };
            c.rgba = part(0) | part(8) | part(16) | (c.rgba & 0xFF000000);
            to.push_back(c);
        }
}
} // namespace

u32 GamePicture::Models::add_flat(const gs::FlatLook& look, std::span<const gs::FlatCorner> corners) {
    if (to->size() >= 0xFFF0)
        return ~0u;
    const auto held = hold();
    if (adds(look) && strength(look) != kWhole)
        if (const auto made = flat_look(at_one(look), corners); made && fits(flat_of(at_one(look)), corners))
            return put_flat(made, look, corners, strength(look));
    const auto made = flat_look(look, corners);
    return made ? put_flat(made, look, corners, kWhole) : ~0u;
}

// Its material, or null: the texture is none of these images.
std::shared_ptr<const gs::Material> GamePicture::Models::flat_look(const gs::FlatLook& look, std::span<const gs::FlatCorner> corners) {
    Flat& flat = flat_of(look);
    if (same_flat(flat, look))
        return flat.made;
    gs::MeshPart part; // as a model's header has them
    const auto put = [&](u32 k, u64 value, u32 reg) { part.head[k][0] = u32(value), part.head[k][1] = u32(value >> 32), part.head[k][2] = reg; };
    put(0, 0, 0xE68E), put(1, look.blend, 0x42), put(2, look.edges, 0), put(3, look.texture, 0), put(4, look.test, 0x47);
    part.prim = look.prim & ~0x200u;
    float used[2][2] = {{1e9f, -1e9f}, {1e9f, -1e9f}};
    const float wide = float(1u << (look.texture >> 26 & 15)), high = float(1u << (look.texture >> 30 & 15));
    for (const gs::FlatCorner& c : corners) {
        const float s = look.prim & 0x100 ? c.s / wide : c.s / c.q, t = look.prim & 0x100 ? c.t / high : c.t / c.q;
        used[0][0] = std::min(used[0][0], s), used[0][1] = std::max(used[0][1], s), used[1][0] = std::min(used[1][0], t), used[1][1] = std::max(used[1][1], t);
    }
    flat.made = nullptr, flat.under.clear(), flat.top = 0;
    bool cut = false;
    auto made = now_->images.material(part, flat.under, used, &cut);
    if (!made || made->shadow)
        return nullptr;
    if (adds(look))
        flat.top = brightest(*made);
    if (!cut) // else it goes by these corners
        flat.look = look, flat.of = now_, now_->images.made(flat.under), flat.made = made;
    return made;
}

// Whether the texture's light on these corners stays within one: what is over is cut off before the strength counts.
bool GamePicture::Models::fits(const Flat& flat, std::span<const gs::FlatCorner> corners) { return (flat.top * brightest(corners)) >> 7 <= 255; }

u32 GamePicture::Models::put_flat(std::shared_ptr<const gs::Material> made, const gs::FlatLook& look, std::span<const gs::FlatCorner> corners, u32 by) {
    auto& m = to->emplace_back();
    m.what = gs::Geometry::Model::kFlat, m.look = std::move(made), m.prim = look.prim, m.linear = look.linear, m.corners.clear();
    if (by == kWhole)
        m.corners.assign(corners.begin(), corners.end());
    else
        add_lit(m.corners, corners, by);
    return u32(to->size() - 1);
}

bool GamePicture::Models::more_flat(u32 number, const gs::FlatLook& look, std::span<const gs::FlatCorner> corners) {
    const auto held = hold();
    if (number >= to->size())
        return false;
    Flat* flat = nullptr;
    bool lit = false;
    if (adds(look) && strength(look) != kWhole) {
        const gs::FlatLook one = at_one(look);
        flat = &flat_of(one), lit = same_flat(*flat, one) && fits(*flat, corners);
    }
    if (!lit && !same_flat(*(flat = &flat_of(look)), look))
        return false;
    auto& m = (*to)[number];
    // What draws with the picture so far sees the one before it.
    if (m.what != gs::Geometry::Model::kFlat || m.look != flat->made || m.look->screen || m.look->kept)
        return false;
    if (lit)
        add_lit(m.corners, corners, strength(look));
    else
        m.corners.insert(m.corners.end(), corners.begin(), corners.end());
    return true;
}

gs::Geometry::Model& GamePicture::Models::placed(gs::Geometry::Model& m, const gs::ModelAt& at, bool held) {
    constexpr size_t kPlain = offsetof(gs::ModelAt, world);
    std::memcpy(static_cast<void*>(&m.at), &at, lit() ? sizeof at : kPlain);
    held ? give_held(m) : give(m);
    if (again)
        asked_.push_back(known_);
    return m;
}

void GamePicture::Models::look_again() {
    const auto held = hold();
    if (now_->images.now() == when_ || asked_.size() != to->size())
        return;
    for (size_t k = 0; k < asked_.size(); k++)
        look(*asked_[k]), give_held((*to)[k]);
}

bool GamePicture::Models::has(ByteSpan ram, u32 model, bool fades) {
    model &= 0x1FFFFFFF;
    if (to->size() >= 0xFFFF)
        return false;
    { // the stage has many a model more than once
        const auto held = hold();
        Set::Near& near = now_->near[Set::near_of(model)];
        if (near.model != model || !near.it) {
            const auto e = now_->known.find(model);
            near = {model, e != now_->known.end() ? &e->second : nullptr};
        }
        if (near.it && near.it->mesh) {
            // What was drawn in the last picture too is still there, so its words are only read now and then; what is loaded anew was not.
            Known& k = *near.it;
            if (k.anew == stock_.anew && (k.seen == stock_.frames || (k.seen + 1 == stock_.frames && (stock_.frames + (model >> 6)) % kLooked != 0 && rd32(ram, model + 0x14) == k.end))) {
#if defined(T4R_CHECK_KEPT)
                if (k.sum != gs::stage_model_sum(ram, model) || k.heads != gs::heads_sum(ram.subspan(model), *k.mesh, true))
                    std::fprintf(stderr, "kept: the model at 0x%X is another one\n", model);
#endif
                return k.seen = stock_.frames, k.fades |= fades, look(*(known_ = &k)), true;
            }
        }
    }
    const u32 sum = gs::stage_model_sum(ram, model); // from the memory, while others look theirs up
    if (sum == 0)
        return false;
    const auto held = hold();
    Known& k = now_->known[model];
    if (const ByteSpan from = ram.subspan(model); k.sum != sum || (k.mesh && k.heads != gs::heads_sum(from, *k.mesh, true))) {
        k = {.sum = sum, .mesh = gs::stage_model(ram, model)}, k.end = rd32(ram, model + 0x14);
        k.heads = k.mesh ? gs::heads_sum(from, *k.mesh, true) : 0;
    }
    k.seen = stock_.frames, k.anew = stock_.anew, k.fades |= fades;
    if (!k.mesh)
        return false;
    look(*(known_ = &k)); // the shadows' picture has no material yet
    return true;
}

bool GamePicture::Models::asked(ByteSpan ram, const gs::StillModel& still, gs::Geometry::Model& m) {
    if (!has(ram, still.model, still.fades))
        return false;
    std::memset(static_cast<void*>(&m.at), 0, sizeof m.at);
    std::memcpy(m.at.clip, still.world, sizeof m.at.clip);
    for (u32 r = 0; r < 4; r++)
        m.at.clip[r][3] = r == 3;
    m.at.alpha = 1, m.at.turned = still.turned;
    give(m);
    return true;
}

bool GamePicture::Models::has_moving(ByteSpan ram, u32 model, gs::MovingModel& from, u32 which, bool last) {
    model &= 0x1FFFFFFF;
    if (to->size() >= 0xFFFF)
        return false;
    if (!from.mesh && which == 0)
        from.read(ram, model);
    const auto mesh = from.drawn(ram, model, last);
    if (!mesh)
        return false;
    const auto held = hold();
    Moving& m = now_->moving[u64(model) << 8 | which];
    const auto alike = [](const gs::MeshPart& a, const gs::MeshPart& b) { return std::memcmp(a.head, b.head, sizeof a.head) == 0 && a.prim == b.prim; };
    if (!m.looks || !now_->images.still(m.under) || !std::equal(m.parts.begin(), m.parts.end(), mesh->parts.begin(), mesh->parts.end(), alike)) {
        m.under.clear(), m.parts = mesh->parts;
        auto looks = std::make_shared<std::vector<std::shared_ptr<const gs::Material>>>();
        bool cut = false; // by the corners' places, which may be others in the next frame
        for (const gs::MeshPart& p : mesh->parts) {
            float used[2][2] = {{1e9f, -1e9f}, {1e9f, -1e9f}};
            for (u32 c = p.first; c < p.first + p.count; c++) {
                const gs::MeshCorner& at = mesh->corners[mesh->order[c]];
                used[0][0] = std::min(used[0][0], at.s), used[0][1] = std::max(used[0][1], at.s);
                used[1][0] = std::min(used[1][0], at.t), used[1][1] = std::max(used[1][1], at.t);
            }
            looks->push_back(now_->images.material(p, m.under, p.count && !p.scrolls ? used : nullptr, &cut));
        }
        own(mesh, std::move(looks)), now_->images.made(m.under);
        const bool all = std::find(looks_->begin(), looks_->end(), nullptr) == looks_->end();
        m.looks = all && !cut ? looks_ : nullptr;
        return all;
    }
    own(mesh, m.looks);
    return true;
}

GamePicture::Models::Known* GamePicture::Models::posed(ByteSpan ram, u32 at, u32 bytes, u32 base, u32 offset) {
    at &= 0x1FFFFFFF;
    if (at > ram.size() || bytes > ram.size() - at || bytes < 64 || to->size() >= 0xFF00)
        return nullptr;
    const u32 asked = bytes ^ base << 16 ^ offset, anew = stock_.anew;
    Known& k = now_->known[at];
    const ByteSpan block = ram.subspan(at, bytes);
    const bool still = k.mesh && k.end == asked && k.anew == anew &&
                       (k.seen == stock_.frames || (k.seen + 1 == stock_.frames && (stock_.frames + (at >> 6)) % kLooked != 0 && k.head == gs::heads_sum(block, *k.mesh, false)));
    if (still && !kCheckKept)
        return k.seen = stock_.frames, k.mesh->bones || k.mesh->pairs ? &k : nullptr;
    u32 sum = asked;
    for (u32 k = 0; k < 8; k++)
        sum = (sum ^ rd32(ram, at + (u32(u64(bytes - 4) * k / 7) & ~3u))) * 0x9E3779B1u, sum ^= sum >> 15;
    bool same = k.sum == sum;
    if (kCheckKept && still && !(same && k.heads == gs::heads_sum(block, *k.mesh, true)))
        std::fprintf(stderr, "kept: the block at 0x%X is another one\n", at);
    if (same && k.mesh && (k.seen != stock_.frames || k.anew != anew)) { // its headers too: all of them where it may be another one, and now and then
        if (k.anew != anew || k.seen + 1 != stock_.frames || (stock_.frames + (at >> 6)) % kLooked == 0)
            same = k.heads == gs::heads_sum(block, *k.mesh, true);
        else
            same = k.head == gs::heads_sum(block, *k.mesh, false);
    }
    if (!same) {
        k = {.sum = sum, .mesh = gs::bake(block, base, offset)};
        if (k.mesh)
            k.heads = gs::heads_sum(block, *k.mesh, true), k.head = gs::heads_sum(block, *k.mesh, false);
    }
    k.seen = stock_.frames, k.anew = anew, k.end = asked;
    return k.mesh && (k.mesh->bones || k.mesh->pairs) ? &k : nullptr;
}

bool GamePicture::Models::has_posed(ByteSpan ram, u32 at, u32 bytes, u32 base, u32 offset) {
    const auto held = hold();
    Known* const k = posed(ram, at, bytes, base, offset);
    return k && (look(*k) || k->mesh->pairs == 2); // a silhouette has no material: its header's registers do
}

u32 GamePicture::Models::add_rig(ByteSpan ram, const gs::ModelAt& at, const gs::MeshSkin& lights, std::span<const gs::RigBatch> batches, u32& first) {
    if (batches.empty() || !stock_.joins)
        return 0;
    const auto held = hold();
    Rig& rig = now_->rigs[batches[0].at];
    rig.seen = stock_.frames;
    if (rig.times > kSplits && stock_.frames - rig.made < kSoon)
        return 0;
    bool same = rig.of.size() == batches.size();
    rig.of.resize(batches.size());
    std::vector<Known*> known(batches.size());
    for (size_t b = 0; b < batches.size(); b++) {
        const gs::RigBatch& it = batches[b];
        Known* const k = known[b] = posed(ram, it.at, it.bytes, it.base, it.offset);
        if (!k)
            return rig.of.clear(), 0;
        Rig::Batch& was = rig.of[b];
        const size_t bones = k->mesh->bones * sizeof was.bone[0]; // those after them are another batch's
        if (was.at != it.at || was.mesh != k->mesh->id || std::memcmp(was.bone, it.bone, bones) != 0)
            was.at = it.at, was.mesh = k->mesh->id, std::memcpy(was.bone, it.bone, sizeof was.bone), same = false;
    }
    if (!same) {
        rig.meshes.clear(), rig.bones.clear();
        rig.times = stock_.frames - rig.made < kSoon ? u8(rig.times + (rig.times < 255)) : u8(1);
        rig.made = stock_.frames;
        if (rig.times > kSplits)
            return 0;
        std::vector<std::shared_ptr<const gs::Looks>> looks; // they stay while the join reads them
        std::vector<gs::SkinBatch> parts;
        for (size_t b = 0; b < batches.size(); b++) {
            if (!look(*known[b]))
                return rig.of.clear(), rig.times--, 0; // its images are still to come
            looks.push_back(known[b]->looks), parts.push_back({known[b]->mesh, *looks.back(), batches[b].bone});
        }
        for (gs::Joined& j : gs::join_skins(parts, now_->texels))
            rig.meshes.push_back({.mesh = std::move(j.mesh)}), rig.bones.push_back(std::move(j.bones));
    }
    if (rig.meshes.empty())
        return 0;
    first = u32(to->size());
    for (size_t k = 0; k < rig.meshes.size(); k++) {
        if (!look(rig.meshes[k])) {
            to->resize(first);
            return 0;
        }
        const auto skin = std::make_shared<gs::MeshSkin>();
        std::memcpy(static_cast<void*>(skin.get()), &lights, offsetof(gs::MeshSkin, bone));
        for (size_t b = 0; b < rig.bones[k].size(); b++)
            if (const u32 from = rig.bones[k][b])
                std::memcpy(skin->bone[b], ram.subspan(from, sizeof skin->bone[b]).data(), sizeof skin->bone[b]);
            else // none came: nothing
                std::memset(skin->bone[b], 0, sizeof skin->bone[b]);
        drawn(at, true).skin = skin;
    }
    return u32(rig.meshes.size());
}

void GamePicture::Stock::frame_done() {
    if (const auto stage = sets.find(0); stage != sets.end() && stage->second.images.settled())
        stage_since = frames;
    frames++;
    u32 turn = 0; // an owner's at a time, its models and its images in frames of their own
    for (auto& [of, set] : sets) {
        if (frames % 256 == turn) {
            set.near.fill({});
            std::erase_if(set.known, [&, own = of == 0 || of == gs::ModelSink::kPeople](const auto& e) { return frames - e.second.seen > gs::kKeptFrames && !(own && e.second.seen >= stage_since); });
            std::erase_if(set.rigs, [&](const auto& e) { return frames - e.second.seen > gs::kKeptFrames; });
        }
        if (frames % 256 == turn + 1)
            set.images.tidy(frames), set.texels.clear(), set.sheets.tidy();
        turn += 2;
    }
}

// What the preparation makes goes through here: the materials are looked at after each model.
struct GamePicture::Told final : gs::ModelSink {
    GamePicture& of;
    u32 who = 0;
    explicit Told(GamePicture& p) : of(p) {}
    void tell() {
        if (const auto looks = of.stage_.take_looks())
            tell(*looks);
    }
    void tell(const gs::Looks& looks) {
        for (u32 k = 0; k < looks.size(); k++)
            if (const auto& m = looks[k]; m && m->tex && of.told_.insert(m.get()).second) {
                const std::lock_guard held(of.news_lock_);
                of.news_made_.push_back(m);
            }
    }
    void owner(u32 o) override { of.stage_.owner(who = o); }
    void textures_anew() override { of.stock_.ready = false, of.told_.clear(), of.stage_.textures_anew(), of.stock_.ready = true; }
    void textures(ByteSpan r, u32 at, u32 bytes) override {
        if (who != 0 && who != kPeople) // a fighter's: of both costumes, and the picture is to find the places as they would be without this
            of.stage_.keep_places();
        of.stage_.textures(r, at, bytes);
    }
    void image(ByteSpan, u32, u32, u32, u32, u32, u32, u32, u32, u32) override {}
    u32 add_flat(const gs::FlatLook&, std::span<const gs::FlatCorner>) override { return ~0u; }
    bool more_flat(u32, const gs::FlatLook&, std::span<const gs::FlatCorner>) override { return false; }
    bool has(ByteSpan r, u32 model, bool fades) override { const bool is = of.stage_.has(r, model, fades); return tell(), is; }
    bool still(ByteSpan r, const gs::StillModels& stage) override {
        if (!of.stock_.rows)
            return false;
        if (!of.still_) {
            std::vector<gs::Geometry::Model> list(stage.all.size());
            for (size_t k = 0; k < list.size(); k++)
                if (const gs::StillModel& m = stage.all[k]; !m.model || !of.stage_.asked(r, m, list[k]) || m.faces)
                    list[k].row = 0;
            std::vector<gs::EyeBox> eyes(stage.eyes.size());
            for (size_t k = 0; k < eyes.size(); k++)
                std::copy(std::begin(stage.eyes[k].low), std::end(stage.eyes[k].low), eyes[k].low), std::copy(std::begin(stage.eyes[k].high), std::end(stage.eyes[k].high), eyes[k].high);
            of.still_ = std::make_unique<gs::Runs::Still>(std::move(list), std::move(eyes), of.stock_.sheets, of.stock_.packs, stage.walks);
            return true;
        }
        if (const gs::Runs::Row* const row = of.still_->some())
            return tell(gs::Runs::Still::looks(*row)), true;
        of.geometry_.runs().take(std::move(of.still_->rows)), of.still_ = nullptr;
        return false;
    }
    bool has_moving(ByteSpan, u32, gs::MovingModel&, u32, bool) override { return false; }
    bool lit() const override { return false; }
    u32 add(const gs::ModelAt&) override { return ~0u; }
    u32 add_later(const gs::ModelAt&) override { return ~0u; }
    void came(u32, bool) override {}
    bool has_posed(ByteSpan r, u32 at, u32 bytes, u32 base, u32 offset) override { const bool is = of.stage_.has_posed(r, at, bytes, base, offset); return tell(), is; }
    u32 add_posed(const gs::ModelAt&, const gs::MeshSkin&) override { return ~0u; }
    u32 add_rig(ByteSpan r, const gs::ModelAt& at, const gs::MeshSkin& lights, std::span<const gs::RigBatch> batches, u32& first) override { return of.stage_.add_rig(r, at, lights, batches, first); }
    u32 add_shadow_start() override { return ~0u; }
    u32 add_keep(u32) override { return ~0u; }
    u32 add_shadow_end(u32) override { return ~0u; }
    u32 add_jointed(const gs::ModelAt&, const gs::MeshJoints&) override { return ~0u; }
    u32 add_group(u32) override { return ~0u; }
    void group(u32) override {}
};

T4R_THREAD_LOCAL GamePicture* s_preparing = nullptr; // a work is the same each time, the picture may be another one

void GamePicture::make() {
    const ee::Chopping chopping; // as in draw_frame: the models' numbers are to be the same ones
    Told sink(*this);
    const auto began = std::chrono::steady_clock::now();
    prepare_.make(making_from_, sink, [&, first = true]() mutable {
        const u32 pace = pace_.load(std::memory_order_relaxed);
        return pace != kStop && (std::exchange(first, false) || pace == kAsLong || std::chrono::steady_clock::now() - began < kPreparedTime);
    });
}

void GamePicture::made() {
    if (std::exchange(making_, false))
        stock_.frame_done(), stage_.to = nullptr, unseen_.clear(); // the next look at a model reads it again
}

void GamePicture::prepare_pause() {
    if (making_)
        pace_ = kStop, side().over(Side::kPrepare), made();
}

void GamePicture::prepare_none() {
    prepare_pause();
    if (prepare_.begun())
        prepare_.reset(), still_ = nullptr, told_.clear(), news_.clear(), news_made_.clear(), prepared_ = stock_.ready = false, stock_.put_back();
}

void GamePicture::prepare(ByteSpan ram, const Canvas& cv, bool all) {
    if (!models)
        return;
    if (making_ && all)
        pace_ = kAsLong, side().over(Side::kPrepare);
    else if (making_ && side().waits(Side::kPrepare)) // no helper has come to it since the last picture
        pace_ = kShort, side().take(Side::kPrepare);
    if (const bool now = !making_ || !(side().waits(Side::kPrepare) || side().busy(Side::kPrepare)); now) {
        made();
        const ee::Chopping chopping;
        stock_.shared = false, stock_.made_for(cv.painter());
        Told sink(*this);
        making_from_ = ram;
        const bool fresh = !prepare_.begun(); // the game still sets the stage up in the step after: its models come with the next picture
        if (prepare_.begin(ram, sink) && (!fresh || all) && !prepared_) {
            stage_.to = &unseen_;
            while (!making_ && !prepared_)
                if (!prepare_.list(ram)) {
                    prepared_ = true, stage_.to = nullptr;
                } else if (all) {
                    pace_ = kAsLong, make();
                    stock_.frame_done(), unseen_.clear();
                } else {
                    making_ = true, pace_ = kAsLong;
                    if (s_preparing = this; side().any()) {
                        side().start(Side::kPrepare, 1, [of = &s_preparing](u32) { (*of)->make(); });
                    } else {
                        pace_ = kShort, make(), made();
                        break;
                    }
                }
        }
        if (prepared_ || !prepare_.begun())
            stock_.put_back();
    }
    {
        const std::lock_guard held(news_lock_);
        news_.insert(news_.end(), std::make_move_iterator(news_made_.begin()), std::make_move_iterator(news_made_.end())), news_made_.clear();
    }
    size_t n = 0;
    for (; n < news_.size() && (all || n < kToldAPicture); n++)
        if (cv.painter())
            cv.painter()->prepare(news_[n]->tex, news_[n]->colours);
    news_.erase(news_.begin(), news_.begin() + std::ptrdiff_t(n));
}

bool GamePicture::pass(std::span<u8> ram) {
    constexpr u32 kFresh = 0x356C0C, kQueued = 0x357434; // the stage's textures, the people's: they are to come
    if (!models || fight::exact_picture || stage_.to == nullptr || rd32(ram, kFresh) != 0 || rd32(ram, kQueued) != 0)
        return false;
    stock_.put_back();
    fight::dispatch_set_sp(0x01FFFF00);
    fight::bones_may_wait(false);
    fight::dispatch(ram, 0x1FFA70, nullptr, 0);
    Unseen none(stage_);
    stock_.set(stock_.shared, helped);
    fight::draw_unseen(true);
    gs::ModelSink* nobody[gs::ModelSink::kPieces];
    std::fill(std::begin(nobody), std::end(nobody), &none);
    fight::draw_beside(helped ? nobody : nullptr, helped ? &none : nullptr, helped ? &none : nullptr);
    fight::draw_models_to(&none);
    fight::draw_list_open(true);
    fight::draw_frame(ram, fight::hook_call_f);
    fight::draw_list_open(false);
    fight::draw_models_to(nullptr), fight::draw_beside(nullptr, nullptr, nullptr);
    fight::draw_unseen(false);
    fight::stage_ahead_drop();
    return true;
}

size_t GamePicture::send(ByteSpan ram) {
    size_t tags = 0;
    for (const u32 list : {fight::kDrawList, fight::kDrawFrame}) {
        const size_t n = geometry_.chain(ram, {}, list);
        if (n == 0)
            std::fprintf(stderr, "picture: the display list at 0x%X is broken\n", list);
        tags += n;
    }
    geometry_.frame_done();
    return tags;
}

// The models of a picture that is done. Each lets go of its mesh and its looks, whose counts nobody has touched for two pictures: they come from the
// memory. A helper does that after the drawing, when it has nothing else to do.
namespace {
struct Old {
    gs::Geometry::ModelList groups[gs::ModelSink::kStage]; // the stage's stay for the next time
    bool full = false;
    void empty() {
        for (auto& g : groups)
            g.drop();
    }
};
} // namespace
T4R_THREAD_LOCAL Old s_old; // a work is the same each time, so it is not the picture's own

GamePicture::~GamePicture() {
    prepare_pause();
    fight::stage_ahead_drop(), fight::stage_ahead_to(nullptr);
    side().over(Side::kTidy), s_old = {};
}

void GamePicture::let_go(gs::Geometry::ModelList (&groups)[gs::ModelSink::kGroups]) {
    side().over(Side::kTidy);
    s_old.empty(); // nothing is left, but for a frame that ended in the middle
    s_old.full = models && helped;
    for (u32 k = 0; k < std::size(s_old.groups); k++)
        if (s_old.full)
            std::swap(groups[k], s_old.groups[k]); // their room stays in use
        else
            groups[k].drop();
    for (u32 k = gs::ModelSink::kStage; k < gs::ModelSink::kGroups; k++)
        groups[k].clear();
}

void GamePicture::draw(std::span<u8> ram, const Canvas& cv) {
    const auto now = [] { return std::chrono::steady_clock::now(); };
    const auto t0 = now();
    if (preparing()) // the VS screen was over too soon: better here than when a fighter is first seen
        prepare(ram, cv, true);
    stock_.put_back();
    fight::dispatch_set_sp(0x01FFFF00);
    fight::bones_may_wait(models && helped);
    fight::dispatch(ram, 0x1FFA70, nullptr, 0);
    Lists& l = lists_[turn_];
    l.models.clear();
    stage_.to = &l.models, stage_.owner(0);
    let_go(l.groups);
    flocks_.groups = broken_.groups = rigs_[0].groups = rigs_[1].groups = l.groups, stock_.set(stock_.shared, helped), stock_.made_for(cv.painter());
    fight::draw_beside(models && helped ? pieces_to_ : nullptr, models && helped ? &flocks_ : nullptr, models && helped ? &broken_ : nullptr);
    fight::draw_rigs_beside(models && helped ? rigs_to_ : nullptr);
    fight::draw_models_to(models ? &stage_ : nullptr);
    fight::draw_list_open(true);
    fight::draw_frame(ram, fight::hook_call_f);
    fight::draw_list_open(false);
    fight::draw_models_to(nullptr), fight::draw_beside(nullptr, nullptr, nullptr), fight::draw_rigs_beside(nullptr);
    fight::stage_ahead_drop(); // if the stage was not drawn
    for (u32 k = gs::ModelSink::kStage; k < gs::ModelSink::kGroups; k++)
        std::swap(l.groups[k], ahead_[k]);
    fight::stage_ahead_to(models && helped ? pieces_to_ : nullptr);
    stock_.frame_done(); // (it goes by the counts the next one changes)
    if (s_old.full)
        side().start(Side::kTidy, 1, [old = &s_old](u32) { old->empty(); }); // while the next step begins
    prepare_none();
    const auto t1 = now();
    if (cv.painter()) {
        l.size = fight::draw_list_most() + 16 - fight::kDrawList;
        if (l.size > l.room)
            l.room = l.size + 65536, l.bytes = std::make_unique_for_overwrite<u8[]>(l.room);
        std::memcpy(l.bytes.get(), ram.data() + fight::kDrawList, l.size);
        const auto work = [this, ram, &l] {
            const auto t = std::chrono::steady_clock::now();
            geometry_.copy_of = {fight::kDrawList, {l.bytes.get(), l.size}};
            geometry_.models = l.models, std::copy(std::begin(l.groups), std::end(l.groups), geometry_.groups);
            send(ram);
            {
                T4R_PROBE(kSync);
                gs_.sync();
            }
            spent.geometry += u32(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count());
        };
        if (cv.painter()->later(work)) {
            turn_ = (turn_ + 1) % std::size(lists_);
            cv.scene(wide);
            spent.lists += u32(std::chrono::duration_cast<std::chrono::microseconds>(now() - t0).count());
            return;
        }
    }
    geometry_.models = l.models, std::copy(std::begin(l.groups), std::end(l.groups), geometry_.groups);
    send(ram);
    const auto t2 = now();
    if (timed)
        std::fprintf(stderr, "picture: FRAME %llX %llX\n", (unsigned long long)gs_.regs.ctx[0].frame, (unsigned long long)gs_.regs.ctx[1].frame);
    if (cv.painter()) {
        gs_.sync();
        cv.scene(wide);
    } else {
        gs_.read_frame(0, 10, 0, 640, 448, cv.px);
        for (int i = 0; i < 640 * 448; i++)
            cv.px[i] |= 0xFF000000u;
    }
    const auto us = [](auto a, auto b) { return u32(std::chrono::duration_cast<std::chrono::microseconds>(b - a).count()); };
    spent.lists += us(t0, t1), spent.geometry += us(t1, t2), spent.rest += us(t2, now());
    if (timed) {
        const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        const gs::Gs::Stats& n = gs_.stats;
        std::fprintf(stderr, "picture: list %.2f ms (%u bytes), geometry and transfers %.2f ms, drawing %.2f ms; draws %.2f textures %.2f surfaces %.2f "
                             "transfers %.2f ms, %zu flushes %zu textures %zu texels %zu transfers %zu prims %zu states, %zu parts remembered\n",
                     ms(t0, t1), fight::draw_list_at() - fight::kDrawList, ms(t1, t2), ms(t2, now()), n.draw_ms, n.texture_ms, n.surface_ms, n.transfer_ms,
                     n.flushes, n.textures, n.texels, n.transfers, n.prims, n.states, n.remembered);
        gs_.stats = {};
    }
}

} // namespace t4r
