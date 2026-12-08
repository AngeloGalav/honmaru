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
#include "input/pad.h"
#include "vfs/vfs.h"

union SDL_Event;

namespace t4r {

class Screen;

class Engine {
public:
    struct Options {
        std::string iso, mod_dir, shot_path;
        std::string screen = "browser";
        int width = 1280, height = 720;
        int frames = 0; // >0: quit after this many frames (headless smoke test)
        int select_rec = -1;    // browser: start with this record selected (for headless checks)
        int select_item = 0;    // browser: and this texture (block/image) of it
        int stage_rec = 1014;   // fight: stage record (1014 = the ko_match1 beach, stage.md)
        int stage = -1;         // fight: stage id (>= 0 overrides stage_rec: records 991 + 4s)
        int file0 = 56;         // fight: P0 character file (modes.md §4.2)
        int file1 = 13;         // fight: P1 character file
        int idle_motion = -1;   // fight: >= 0 overrides both fighters with this own-bank entry
        int ko_frame = -1;      // fight: scripted KO of P1 on this frame (-1 = none)
        std::string ko_list;    // fight: "N,M,..." scripted KOs, one per round (overrides --ko)
        std::string pad_script; // "frame:button,..." injected pad edges (front-end headless tests)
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
    const Options& options() const { return opt_; }
    Options& options_mut() { return opt_; } // the front-end sets the next fight's parameters
    Framebuffer& fb() { return fb_; }
    void quit() { quit_ = true; }
    void push_screen(std::unique_ptr<Screen> s) { stack_.push_back(std::move(s)); }

private:
    void pump_events();
    void render_and_present();

    Options opt_;
    void* window_ = nullptr; // SDL_Window*
    std::unique_ptr<Vfs> vfs_;
    Pad pad_;
    AudioDevice audio_;
    Framebuffer fb_;
    std::vector<std::unique_ptr<Screen>> stack_;
    bool quit_ = false;
};

} // namespace t4r
