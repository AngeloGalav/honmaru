#include "game/picture.h"

#include <chrono>
#include <cstdio>
#include <cstring>

#include "fight/dispatch.h"
#include "fight/draw_frame.h"
#include "fight/draw_nodes.h"

namespace t4r {

bool GamePicture::Models::has(ByteSpan ram, u32 model) {
    model &= 0x1FFFFFFF;
    const u32 sum = gs::stage_model_sum(ram, model);
    if (sum == 0 || to->size() >= 0xFFFF)
        return false;
    Known& k = known_[model];
    if (k.sum != sum)
        k = {sum, gs::stage_model(ram, model), 0, {}, nullptr};
    if (k.mesh && (!k.looks || images_.changed(k.pages, k.made))) {
        k.pages.clear();
        auto looks = std::make_shared<std::vector<std::shared_ptr<const gs::Material>>>();
        for (const gs::MeshPart& p : k.mesh->parts)
            looks->push_back(images_.material(p, k.pages));
        k.looks = std::move(looks), k.made = images_.now();
    }
    last_ = k.mesh, looks_ = k.looks;
    return last_ != nullptr;
}

size_t GamePicture::send(ByteSpan ram) {
    size_t tags = 0;
    for (const u32 list : {fight::kDrawList, fight::kDrawFrame}) {
        const size_t n = geometry_.chain(ram, {}, list);
        if (n == 0)
            std::fprintf(stderr, "picture: the display list at 0x%X is broken\n", list);
        tags += n;
    }
    return tags;
}

void GamePicture::draw(std::span<u8> ram, const Canvas& cv) {
    const auto now = [] { return std::chrono::steady_clock::now(); };
    const auto t0 = now();
    fight::dispatch_set_sp(0x01FFFF00);
    fight::dispatch(ram, 0x1FFA70, nullptr, 0);
    Lists& l = lists_[turn_];
    l.models.clear();
    stage_.to = &l.models;
    fight::draw_models_to(models ? &stage_ : nullptr);
    fight::draw_list_open(true);
    fight::draw_frame(ram, fight::hook_call_f);
    fight::draw_list_open(false);
    fight::draw_models_to(nullptr);
    const auto t1 = now();
    if (cv.painter()) {
        l.size = fight::draw_list_most() + 16 - fight::kDrawList;
        if (l.size > l.room)
            l.room = l.size + 65536, l.bytes = std::make_unique_for_overwrite<u8[]>(l.room);
        std::memcpy(l.bytes.get(), ram.data() + fight::kDrawList, l.size);
        const auto work = [this, ram, &l] {
            const auto t = std::chrono::steady_clock::now();
            geometry_.copy_of = {fight::kDrawList, {l.bytes.get(), l.size}};
            geometry_.models = l.models;
            send(ram);
            gs_.sync();
            spent.geometry += u32(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count());
        };
        if (cv.painter()->later(work)) {
            turn_ = (turn_ + 1) % std::size(lists_);
            cv.scene(wide);
            spent.lists += u32(std::chrono::duration_cast<std::chrono::microseconds>(now() - t0).count());
            return;
        }
    }
    geometry_.models = l.models;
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
