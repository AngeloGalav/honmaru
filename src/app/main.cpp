// t4r: Tekken 4 Revisited (plan J2). The player brings their own disc; nothing ships with the game.
//   t4r <iso> [--screen browser|fight|movie|...] [--shot out.png] [--mod dir] [--width N] [--height N] [--frames N]
//         [--movie N] [--select rec[:tex]] [--pose 0..3] [--motion N] [--stage rec]
// Headless: set SDL_VIDEODRIVER=dummy (the --shot and --frames paths need no display).

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "app/engine.h"

using namespace t4r;

int main(int argc, char** argv) {
    Engine::Options opt;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&](const char* what) -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs %s\n", a.c_str(), what);
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--screen")
            opt.screen = next("a screen name");
        else if (a == "--shot")
            opt.shot_path = next("a path");
        else if (a == "--frames")
            opt.frames = std::stoi(next("a number"));
        else if (a == "--movie")
            opt.movie = std::stoi(next("a movie number 0..27"));
        else if (a == "--select") {
            int r = -1, it = 0;
            std::sscanf(next("rec[:texture]").c_str(), "%d:%d", &r, &it);
            opt.select_rec = r;
            opt.select_item = it;
        }
        else if (a == "--from-state") {
            opt.from_state = next("a tools/refframes export directory");
            opt.screen = "fight";
        } else if (a == "--stage")
            opt.stage_rec = std::stoi(next("a record number"));
        else if (a == "--idle")
            opt.idle_motion = std::stoi(next("a motion entry"));
        else if (a == "--ko") {
            const std::string v = next("a frame number or list");
            if (v.find(',') != std::string::npos)
                opt.ko_list = v;
            else
                opt.ko_frame = std::stoi(v);
        }
        else if (a == "--pad")
            opt.pad_script = next("frame:button or from-to:button, comma-separated");
        else if (a == "--lose-fight")
            opt.lose_fight = std::stoi(next("a fight number"));
        else if (a == "--import-sys")
            opt.import_sys = next("a system data file");
        else if (a == "--export-sys")
            opt.export_sys = next("a path");
        else if (a == "--pose")
            opt.pose = std::stoi(next("0..3")) & 3;
        else if (a == "--motion")
            opt.motion = std::stoi(next("a number"));
        else if (a == "--mtime")
            opt.mtime = std::stof(next("a number"));
        else if (a == "--mod")
            opt.mod_dir = next("a directory");
        else if (a == "--width")
            opt.width = std::stoi(next("a number"));
        else if (a == "--height")
            opt.height = std::stoi(next("a number"));
        else if (a == "--fullscreen")
            opt.fullscreen = true;
        else if (a == "--software")
            opt.software = true;
        else if (a == "--supersample")
            opt.over = std::clamp(std::stoi(next("a number")), 1, 4);
        else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        } else if (opt.iso.empty())
            opt.iso = a;
        else {
            std::fprintf(stderr, "extra argument %s\n", a.c_str());
            return 2;
        }
    }
    if (opt.iso.empty()) {
        std::fprintf(stderr, "usage: t4r <iso> [--screen browser] [--shot out.png] [--mod dir]"
                             " [--width N] [--height N] [--fullscreen] [--software] [--supersample N] [--frames N]"
                             " [--select rec[:tex]]\n");
        return 2;
    }

    Engine engine;
    std::string err;
    if (!engine.init(opt, err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    return opt.shot_path.empty() ? engine.run() : engine.run_shot();
}
