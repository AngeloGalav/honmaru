// t4r: Tekken 4 from the player's own disc. Nothing of the game ships with it.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

#include "linux/app.h"

using namespace t4r;

namespace {
constexpr const char* kUsage =
    "usage: t4r <disc image> [options]\n"
    "  --width N, --height N   the window's size\n"
    "  --fullscreen            F11 or Alt+Enter while playing\n"
    "  --supersample 1..4      pixels drawn for each one shown, each way\n"
    "  --software              draw with the processor, at the console's size\n"
    "  --keyboard-player-2     the keyboard is the second player's (else a second gamepad is)\n"
    "  --import-sys FILE       take the options, unlocks and records from a PS2 save or a card's image\n"
    "  --export-sys FILE       write them there at the end\n"
    "  --frames N, --pad \"frame:button,...\"   for tests: N frames without waiting, with these buttons (--pad2: player two)\n";
}

int main(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        const auto text = [&]() -> std::string {
            if (i + 1 < argc)
                return argv[++i];
            std::fprintf(stderr, "%s needs a value\n%s", a.c_str(), kUsage);
            std::exit(2);
        };
        const auto number = [&] {
            const std::string v = text();
            char* end = nullptr;
            const long n = std::strtol(v.c_str(), &end, 10);
            if (v.empty() || *end || n < 0 || n > 1000000000) {
                std::fprintf(stderr, "%s: %s is not a number it can use\n", a.c_str(), v.c_str());
                std::exit(2);
            }
            return int(n);
        };
        if (a == "--width") o.width = std::max(number(), 64);
        else if (a == "--height") o.height = std::max(number(), 64);
        else if (a == "--fullscreen") o.fullscreen = true;
        else if (a == "--software") o.software = true;
        else if (a == "--supersample") o.over = std::clamp(number(), 1, 4);
        else if (a == "--import-sys") o.import_sys = text();
        else if (a == "--export-sys") o.export_sys = text();
        else if (a == "--frames") o.frames = number();
        else if (a == "--pad") o.pad_script = text();
        else if (a == "--pad2") o.pad2_script = text();
        else if (a == "--keyboard-player-2") o.keyboard_second = true;
        else if (a[0] != '-' && o.iso.empty()) o.iso = a;
        else {
            std::fprintf(stderr, "what is %s?\n%s", a.c_str(), kUsage);
            return 2;
        }
    }
    if (o.iso.empty()) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    App app;
    if (std::string err; !app.open(o, err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    return app.run();
}
