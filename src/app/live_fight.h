#pragma once

// The fight as the game's own RAM holds it (J8.5): the stage and the fighters loaded from the disc, then
// each frame the camera, the stage's objects, the fighters' bones and lights and the HUD read from the RAM
// the ported mode-4 handler runs on. No fight logic here.

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "base/bytes.h"
#include "disc/gs_vram.h"
#include "disc/maptk4.h"
#include "render/fight_renderer.h"
#include "scene/fight_char.h"
#include "scene/fight_scene.h"
#include "scene/hud_lists.h"
#include "scene/tex_atlas.h"

struct SDL_GPUDevice;

namespace t4r {

class Vfs;

class LiveFight {
public:
    LiveFight() = default;
    ~LiveFight();
    LiveFight(const LiveFight&) = delete;
    LiveFight& operator=(const LiveFight&) = delete;

    // Whether what is loaded is the stage and the fighters the RAM asks for.
    bool matches(std::span<const u8> ram) const;
    bool load(Vfs&, std::span<const u8> ram, std::string& err);
    // The 3D picture of this frame, then the HUD's lists over it (which are reset, as the drawer does).
    bool draw(std::span<u8> ram, u32* px, int w, int h, std::string& err);

private:
    struct Key {
        u32 stage = ~0u;
        std::vector<u32> files; // each fighter's character file
        bool operator==(const Key&) const = default;
    };
    struct Fighter {
        SceneCharacter chr;
        u32 file = 0;
    };
    // A stage container: its models, its texture window, and its run-time objects in RAM.
    struct Part {
        Stage stage;
        const GsVram* vram = nullptr;
        std::vector<u32> objects; // per instance; 0 = none
        std::vector<float> fade;
    };
    static Key key_of(std::span<const u8> ram);
    bool load_stage(Vfs&, u32 stage, std::string& err);
    void find_objects(std::span<const u8> ram);
    void update_objects(std::span<u8> ram);
    void stage_vertices(bool all);
    bool create_device(std::string& err);

    Key key_;
    bool ready_ = false, created_ = false;
    std::vector<Part> parts_;
    std::vector<GsVram> slots_;
    std::vector<std::unique_ptr<Fighter>> fighters_;
    TexAtlas atlas_;
    SceneCamera cam_;
    SceneLights lights_;
    std::vector<FightVertex> verts_;
    std::vector<GsDraw> draws_;
    FightRenderer rend_;
    std::vector<u8> rgba_;
    HudLists hud_;
    void* window_ = nullptr;
    SDL_GPUDevice* dev_ = nullptr;
};

} // namespace t4r
