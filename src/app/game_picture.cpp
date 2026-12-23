#include "app/game_picture.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "fight/dispatch.h"
#include "fight/draw_frame.h"

namespace t4r {

void GamePicture::restore(const std::string& gs_bin) {
    std::ifstream f(gs_bin, std::ios::binary);
    const Bytes b{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    if (!gs_.restore(b))
        std::fprintf(stderr, "picture: no GS state at %s: the stage has no textures\n", gs_bin.c_str());
}

void GamePicture::draw(std::span<u8> ram, const Canvas& cv) {
    static const bool timed = std::getenv("T4R_PICTURE_TIME") != nullptr; // developer aid: where the time goes
    const auto now = [] { return std::chrono::steady_clock::now(); };
    const auto t0 = now();
    fight::dispatch_set_sp(0x01FFFF00);
    fight::dispatch(ram, 0x1FFA70, nullptr, 0);
    fight::draw_list_open(true);
    fight::draw_frame(ram, fight::hook_call_f);
    fight::draw_list_open(false);
    const auto t1 = now();
    for (const u32 list : {fight::kDrawList, fight::kDrawFrame})
        if (geometry_.chain(ram, {}, list) == 0)
            std::fprintf(stderr, "picture: the display list at 0x%X is broken\n", list);
    const auto t2 = now();
    if (timed)
        std::fprintf(stderr, "picture: FRAME %llX %llX\n", (unsigned long long)gs_.regs.ctx[0].frame, (unsigned long long)gs_.regs.ctx[1].frame);
    if (cv.painter()) {
        gs_.sync();
        cv.scene();
    } else {
        gs_.read_frame(0, 10, 0, 640, 448, cv.px);
        for (int i = 0; i < 640 * 448; i++)
            cv.px[i] |= 0xFF000000u;
    }
    if (timed) {
        const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        const gs::Gs::Stats& n = gs_.stats;
        std::fprintf(stderr, "picture: list %.2f ms (%u bytes), geometry and transfers %.2f ms, drawing %.2f ms; draws %.2f textures %.2f surfaces %.2f "
                             "transfers %.2f ms, %zu flushes %zu textures %zu texels %zu transfers %zu prims %zu states\n",
                     ms(t0, t1), fight::draw_list_at() - fight::kDrawList, ms(t1, t2), ms(t2, now()), n.draw_ms, n.texture_ms, n.surface_ms, n.transfer_ms,
                     n.flushes, n.textures, n.texels, n.transfers, n.prims, n.states);
        gs_.stats = {};
    }
}

} // namespace t4r
