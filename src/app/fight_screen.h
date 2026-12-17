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
#include "scene/hud_lists.h"
#include "scene/text.h"

struct SDL_GPUDevice;

namespace t4r {

class FightScreen : public Screen {
public:
    ~FightScreen() override;
    bool init(Engine&, std::string& err);
    void draw(Engine&, Framebuffer&) override;
    void on_pad(Engine&, uint32_t pressed) override;
    // Where to write the match result when the fight ends and self-quits: 1 P0 won, 2 P1, 3 tie.
    void set_end_result(int* out) { end_result_ = out; }

private:
    void* window_ = nullptr;    // hidden, claimed for the GPU device
    SDL_GPUDevice* dev_ = nullptr;
    FightRenderer rend_;
    TexAtlas atlas_;
    CharLights char_lights_; // the capture's character light rig (invalid: the stand-in shading)
    std::vector<FightVertex> verts_;
    std::size_t opaque_n_ = 0;
    // Animated part of the frame: the stage lists are built once, the fighters re-skinned and
    // re-projected every frame (their stance loop until the fight core drives their motions).
    struct Fighter {
        SceneCharacter chr;
        bool shared = false;
        int entry = 0;
        float xform[16];
        bool captured = false; // posed from a --from-state capture (skinned straight to world)
    };
    void rebuild_vertices();
    // Skin a fighter from a fight RAM image: S_k = B_k^-1 * W_k over its rig's bones
    // (character_render.md §2.1). False when the rig is not plausible.
    static bool skin_from_ram(const std::vector<std::uint8_t>& ram, std::uint32_t fighter, Fighter& out);
    bool seeded_ = false; // T4R_FIGHT_SEED: the live fight RAM poses the fighters every frame
    std::vector<FightVertex> stage_opaque_, stage_trans_;
    std::vector<FightVertex> stage_ordered_; // every stage batch, in order (gs_blend.md)
    std::vector<GsDraw> stage_draws_;
    GsVram oracle_vram_;            // T4R_ORACLE_VRAM diagnostic
    std::vector<GsVram> slot_vram_; // the stage's texture slots (stage_geometry.md §1.7)
    std::vector<Fighter> fighters_;
    SceneCamera cam_;
    std::vector<std::pair<size_t, size_t>> fighter_ranges_; // each fighter's span in verts_
    bool from_state_ = false; // --from-state: the HUD comes from the capture, no live round flow
    bool animate_ = true; // re-skin the fighters every frame (T4R_STATIC=1 freezes the pose)
    std::vector<std::uint8_t> rgba_; // per-frame readback (rw*rh*4)
    int rw_ = 640, rh_ = 448;        // the game's fight resolution
    TextPrinter text_;               // HUD/announcement text over the 3D frame (hud.md)
    bool text_ok_ = false;
    HudSprites hud_;                 // the fight HUD sprites (records 1096/1097)
    HudState hud_state_;             // refreshed from fight_ every frame
    bool hud_ok_ = false;
    HudLists hud_lists_;             // the game's own HUD lists, drawn when the fight is live
    FightState fight_;               // the live round state machine on an engine-owned RAM image
    bool fight_ok_ = false;
    std::vector<std::pair<int, int>> ko_frames_; // --ko: {frame, side} scripted KOs (1 = P1)
    size_t ko_next_ = 0;             // next scripted KO to fire
    int stage_no_ = 5;               // stage number for the top line (from the stage record)
    int* end_result_ = nullptr;      // written when the match ends (arcade ladder)
    int over_frames_ = 0;            // frames since the match ended, before self-quitting
    int fade_ = 0;                   // the 0x1C fade value, held through 0x1D/0x1E (0..128)
    int frame_ = 0;                  // frames drawn
    std::string info_;
    bool ready_ = false;
};

} // namespace t4r
