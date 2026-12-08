#pragma once

// The engine's fight screen (J6): the stage built from the disc (src/scene/fight_scene.h) rendered by
// the calibrated FightRenderer, with a fixed overview camera for now - the J4 view core takes the camera
// once the fight state is wired in. It owns an offscreen SDL_GPU device (a hidden window, as
// t4r_fightshot does): the engine presents by software blit, so this works headless too.

#include <array>
#include <string>
#include <vector>

#include "app/screen.h"
#include "disc/gs_vram.h"
#include "input/pad.h"
#include "render/fight_renderer.h"
#include "scene/fight_char.h"
#include "scene/fight_scene.h"
#include "scene/fight_state.h"
#include "scene/hud.h"
#include "scene/text.h"

struct SDL_GPUDevice;

namespace t4r {

class FightScreen : public Screen {
public:
    ~FightScreen() override;
    bool init(Engine&, std::string& err);
    void draw(Engine&, Framebuffer&) override;
    void on_pad(Engine&, uint32_t pressed) override;

private:
    void* window_ = nullptr;    // hidden, claimed for the GPU device
    SDL_GPUDevice* dev_ = nullptr;
    FightRenderer rend_;
    std::vector<FightVertex> verts_;
    std::size_t opaque_n_ = 0;
    std::vector<std::uint8_t> rgba_; // per-frame readback (rw*rh*4)
    int rw_ = 640, rh_ = 448;        // the game's fight resolution
    TextPrinter text_;               // HUD/announcement text over the 3D frame (hud.md)
    bool text_ok_ = false;
    HudSprites hud_;                 // the fight HUD sprites (records 1096/1097)
    HudState hud_state_;             // refreshed from fight_ every frame
    bool hud_ok_ = false;
    FightState fight_;               // the live round state machine on an engine-owned RAM image
    bool fight_ok_ = false;
    bool start_edge_ = false;        // Start pressed since the last frame
    int ko_frame_ = -1;              // --ko N: zero P1's health on frame N (a scripted KO demo)
    int stage_no_ = 5;               // stage number for the top line (from the stage record)
    int frame_ = 0;                  // frames drawn
    std::string info_;
    bool ready_ = false;
};

} // namespace t4r
