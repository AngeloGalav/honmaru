// t4r: Tekken 4 from the player's own disc. Nothing of the game ships with it.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <system_error>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h> // on Windows a program without a terminal begins elsewhere

#include "linux/app.h"

#ifdef _WIN32
#include <io.h>
#endif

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

// What went wrong, where the player sees it: Windows gives the program no terminal.
int fail(const std::string& what, int code) {
    std::fprintf(stderr, "%s\n", what.c_str());
#ifdef _WIN32
    if (!std::getenv("T4R_NO_BOXES")) // for tests
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "honmaru", what.c_str(), nullptr);
#endif
    return code;
}

#ifdef _WIN32
// What the program says goes to log.txt beside the saves, unless it was started with somewhere for it to go.
void keep_log() {
    if (_get_osfhandle(_fileno(stderr)) >= 0)
        return;
    if (char* user = SDL_GetPrefPath(nullptr, "t4r")) {
        if (std::freopen((std::string(user) + "log.txt").c_str(), "w", stderr))
            std::setvbuf(stderr, nullptr, _IONBF, 0);
        SDL_free(user);
    }
}

// The disc image, when none was named: the one beside the program, if there is just one.
std::string image_beside() {
    std::string found;
    if (const char* here = SDL_GetBasePath()) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(here, ec), end; !ec && it != end; it.increment(ec)) {
            std::string kind = it->path().extension().string();
            std::transform(kind.begin(), kind.end(), kind.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
            if (kind == ".iso") {
                if (!found.empty())
                    return {};
                found = it->path().string();
            }
        }
    }
    return found;
}
constexpr const char* kNoImage = "Which disc image?\n\nPut your own image of Tekken 4 (the US release, SLUS-20328) beside t4r.exe, or drop it on t4r.exe.";
#endif
}

int main(int argc, char** argv) {
#ifdef _WIN32
    keep_log();
#endif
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
            return fail("what is " + a + "?\n" + kUsage, 2);
        }
    }
#ifdef _WIN32
    if (o.iso.empty() && (o.iso = image_beside()).empty())
        return fail(kNoImage, 2);
#endif
    if (o.iso.empty())
        return fail(kUsage, 2);
    App app;
    if (std::string err; !app.open(o, err)) {
        return fail(err, 1);
    }
    return app.run();
}
