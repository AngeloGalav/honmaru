#pragma once

// The engine: SDL window + main loop, the screen stack, and the systems the fight code will use (VFS,
// virtual pad, audio). Screens never touch SDL; the engine feeds them pad edges and takes framebuffer
// draws. --shot renders one frame and writes a PNG, headless (plan J2).

#include <memory>
#include <string>
#include <vector>

#include "app/framebuffer.h"
#include "app/screen.h"
#include "audio/audio.h"
#include "audio/sound_system.h"
#include "input/pad.h"
#include "render/gpu_painter.h"
#include "save/memory_card.h"
#include "vfs/vfs.h"

union SDL_Event;

namespace t4r {

// The game's drawing resolution (GS 640x448, camera.md §4); the window shows a scaled copy.
constexpr int kGameWidth = 640, kGameHeight = 448;

class Screen;

class Engine {
public:
    struct Options {
        std::string iso, mod_dir, shot_path;
        std::string screen = "front"; // the game's own flow: the notice, the opening film, the menus
        int width = 1280, height = 720;
        bool software = false; // draw with the processor, at the console's own size
        int over = 0;          // GPU: pixels drawn for each one shown, each way; 0: two up to 1440 lines, then one
        bool fullscreen = false; // SDL fullscreen desktop, letterboxed from 640x448
        int frames = 0; // >0: quit after this many frames (headless smoke test)
        int movie = 1;  // movie screen: which FMV to play (0..27; modes.md §3)
        int select_rec = -1;    // browser: start with this record selected (for headless checks)
        int select_item = 0;    // browser: and this texture (block/image) of it
        std::string from_state; // fight: render a capture's moment (J8.0; tools/refframes export dir)
        int stage_rec = 1014;   // fight: stage record (1014 = the ko_match1 beach, stage.md)
        int stage = -1;         // fight: stage id (>= 0 overrides stage_rec: records 991 + 4s)
        int file0 = 56;         // fight: P0 character file (modes.md §4.2)
        int file1 = 13;         // fight: P1 character file
        int idle_motion = -1;   // fight: >= 0 overrides both fighters with this own-bank entry
        int ko_frame = -1;      // fight: scripted KO of P1 on this frame (-1 = none)
        std::string ko_list;    // fight: "N,M,..." scripted KOs, one per round (overrides --ko)
        int lose_fight = -1;    // front-end tests: P0 loses ladder fight N (1-based) instead of --ko
        std::string pad_script; // "frame:button" / "from-to:button", comma-separated: injected pad input (front-end headless tests)
        std::string import_sys; // system data file to import the options/progress block from
        std::string export_sys; // write the options/progress block back to this file on exit
        int pose = 0;           // browser: character test pose 0..3 (bind, bend7, bend14, both)
        int motion = -1;        // browser: start playing this motion entry (-1 = first, or bends)
        float mtime = -1.f;     // browser: freeze the motion clock at this frame for --shot (-1 = play)
    };

    ~Engine();
    bool init(const Options&, std::string& err);
    // One --shot frame: render the requested screen once and write the PNG. Returns the exit code.
    int run_shot();
    // The normal loop: events, pad, screen draw, present, until quit.
    int run();

    Vfs& vfs() { return *vfs_; }
    AudioDevice& audio() { return audio_; }    // the films'
    SoundSystem& sound() { return sound_; } // the game's own
    GpuPainter* gpu() { return gpu_.get(); } // null: the software way
    void gpu_drew() { gpu_drew_ = true; }    // the screen has ended its frame there, and fb is not to be shown
    MemoryCard& card();                      // the saves' folder: T4R_SAVES, or the user's own data folder
    // The pad bits held this frame (virtual pad + the --pad script) and the full pad state:
    // the fight screen feeds these through the ported pad pipeline every frame (input.md).
    uint32_t pad_held() const { return held_; }
    const PadState& pad_state() const { return pad_.state(); }
    // The options/progress block standing in for the game's at 0x36C2B8 (saves.md §5.2): option
    // bytes at +0x00.., unlock bits at +0x60+char id (bit = costume, fn 0x001EC350).
    uint8_t* progress() { return progress_; }
    std::vector<uint8_t>& rankings() { return rankings_; } // the rankings block (saves.md §5.3)
    bool progress_imported() const { return progress_imported_; }
    const Options& options() const { return opt_; }
    Options& options_mut() { return opt_; } // the front-end sets the next fight's parameters
    Framebuffer& fb() { return fb_; }
    void quit() { quit_ = true; }
    void push_screen(std::unique_ptr<Screen> s) { stack_.push_back(std::move(s)); }
    // Write the system data file (progress + rankings, saves.md §5.1) to `path`; true on success.
    bool write_sys_file(const std::string& path);
    // Read a system data file (or card image) into the progress + rankings blocks.
    bool load_sys_file(const std::string& path);

  private:
    void pump_events();
    uint32_t script_bits(int frame); // the --pad script bits for this frame
    void render_and_present();
    void export_sys() { if (!opt_.export_sys.empty()) write_sys_file(opt_.export_sys); }

    Options opt_;
    void* window_ = nullptr; // SDL_Window*
    std::unique_ptr<Vfs> vfs_;
    uint8_t progress_[0x88] = {}; // the options/progress block (saves.md §5.2)
    std::vector<uint8_t> rankings_; // the rankings block, 0x2820 once initialized (§5.3)
    bool progress_imported_ = false; // --import-sys filled it (else screens apply defaults)
    Pad pad_;
    uint32_t held_ = 0; // pad + script bits held on the current frame
    AudioDevice audio_;
    SoundSystem sound_;
    std::unique_ptr<MemoryCard> card_;
    std::unique_ptr<GpuPainter> gpu_;
    bool gpu_drew_ = false;
    void gpu_begin();
    Framebuffer fb_;
    std::vector<std::unique_ptr<Screen>> stack_;
    bool quit_ = false;
};

} // namespace t4r
