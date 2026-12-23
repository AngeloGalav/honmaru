#include "app/engine.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>

#include "app/browser.h"
#include "app/mode_screen.h"
#include "app/fight_screen.h"
#include "app/movie_screen.h"
#include "app/title_screen.h"
#include "app/png.h"
#include "app/screen.h"
#include "app/select_screen.h"
#include "app/text_screen.h"
#include "save/cardfile.h"
#include "save/rankings.h"
#include "save/sysdata.h"

namespace t4r {

namespace {
// --pad "frame:button,..." pad edges for headless front-end tests (up/down/left/right/select/
// start/triangle/circle/cross/square/l1/r1/l2/r2/l3/r3).
uint32_t pad_bit(const std::string& s) {
    static const struct {
        const char* name;
        uint32_t bit;
    } kBits[] = {
        {"up", kPadUp},     {"down", kPadDown},   {"left", kPadLeft},   {"right", kPadRight},
        {"select", kPadSelect}, {"start", kPadStart}, {"l3", kPadL3},   {"r3", kPadR3},
        {"l1", kPadL1},     {"r1", kPadR1},       {"l2", kPadL2},       {"r2", kPadR2},
        {"triangle", kPadTriangle}, {"circle", kPadCircle}, {"cross", kPadCross},
        {"square", kPadSquare},
    };
    for (const auto& b : kBits)
        if (s == b.name)
            return b.bit;
    return 0;
}
} // namespace

bool Engine::init(const Options& opt, std::string& err) {
    opt_ = opt;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    // Audio is optional: a machine with no working output still gets the game, silent.
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
        std::fprintf(stderr, "audio: %s (continuing without sound)\n", SDL_GetError());
    // Same for the game controller subsystem: without it the keyboard still drives the pad.
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
        std::fprintf(stderr, "input: %s (keyboard only)\n", SDL_GetError());
    window_ = SDL_CreateWindow("Tekken 4 Revisited", opt.width, opt.height, SDL_WINDOW_RESIZABLE);
    if (!window_) {
        err = std::string("SDL window: ") + SDL_GetError();
        return false;
    }
    if (opt.fullscreen)
        SDL_SetWindowFullscreen((SDL_Window*)window_, true);
    if (!opt.software) {
        gpu_ = std::make_unique<GpuPainter>();
        if (std::string gerr; gpu_->open((SDL_Window*)window_, gerr)) {
            std::fprintf(stderr, "picture: on the GPU (%s)\n", gpu_->driver());
        } else {
            std::fprintf(stderr, "picture: %s; drawn by the processor instead\n", gerr.c_str());
            gpu_.reset();
        }
    }
    // The game always renders at the GS resolution (640x448); render_and_present scales that to the
    // window, letterboxed. Screens therefore draw in the game's own coordinates at any window size.
    fb_.resize(kGameWidth, kGameHeight);
    vfs_ = std::make_unique<Vfs>();
    if (!vfs_->open(opt.iso, opt.mod_dir, err))
        return false;
    pad_.open();
    // --import-sys: read a system data file's options/progress block (saves.md §5).
    if (!opt_.import_sys.empty() && !load_sys_file(opt_.import_sys))
        std::fprintf(stderr, "import-sys: failed\n");
    if (!progress_imported_) { // fresh game: the rankings start at their per-character defaults
        rankings_.resize(kRankingsSize);
        ElfImage elf;
        std::string eerr;
        const Bytes boot = vfs_->disc().boot_elf(); // ElfImage keeps a span into it
        if (elf.load(boot, eerr))
            rankings_init_defaults(elf, rankings_.data());
    }
    std::string aerr;
    if (!audio_.open(aerr)) // not fatal: headless runs have no real audio
        std::fprintf(stderr, "audio: %s (continuing without sound)\n", aerr.c_str());
    if (!sound_.open(opt.iso, vfs_->disc(), opt.frames <= 0 && opt.shot_path.empty() && !std::getenv("T4R_UNPACED"), aerr))
        std::fprintf(stderr, "sound: %s\n", aerr.c_str());
    if (opt.screen == "browser")
        push_screen(std::make_unique<BrowserScreen>());
    else if (opt.screen == "fight") {
        auto s = std::make_unique<FightScreen>();
        if (!s->init(*this, err))
            return false;
        push_screen(std::move(s));
    }
    else if (opt.screen == "front") {
        auto s = std::make_unique<FrontScreen>();
        if (!s->init(*this, err))
            return false;
        push_screen(std::move(s));
    }
    else if (opt.screen == "text") {
        auto s = std::make_unique<TextScreen>();
        if (!s->init(*this, err))
            return false;
        push_screen(std::move(s));
    }
    else if (opt.screen == "movie") {
        auto s = std::make_unique<MovieScreen>();
        if (!s->init(*this, opt.movie, err))
            return false;
        push_screen(std::move(s));
    }
    else if (opt.screen == "title") {
        // Boot flow: the title sits on top of the ported main menu, started from the disc (boot.md).
        auto m = std::make_unique<FrontScreen>();
        if (!m->init(*this, err))
            return false;
        push_screen(std::move(m));
        auto s = std::make_unique<TitleScreen>();
        if (!s->init(*this, err))
            return false;
        push_screen(std::move(s));
    }
    else if (opt.screen == "select") {
        auto s = std::make_unique<SelectScreen>();
        SelectScreen::Out out;
        if (!s->init(*this, out, err))
            return false;
        push_screen(std::move(s));
    }
    else if (opt.screen == "arcade" || opt.screen == "story" || opt.screen == "vs" ||
             opt.screen == "team" || opt.screen == "survival" || opt.screen == "practice" ||
             opt.screen == "training") {
        // Game kinds (menus.md §2): the select-then-fight screens.
        const std::map<std::string, int> kinds = {{"arcade", 0},
                                                  {"story", 2},
                                                  {"vs", 3},
                                                  {"team", 4},
                                                  {"survival", 6},
                                                  {"practice", 7},
                                                  {"training", 8}};
        auto s = std::make_unique<ModeScreen>();
        if (!s->init(*this, kinds.at(opt.screen), err))
            return false;
        push_screen(std::move(s));
    }
    else {
        err = "unknown screen: " + opt.screen;
        return false;
    }
    return true;
}

MemoryCard& Engine::card() {
    if (!card_) {
        std::filesystem::path root;
        if (const char* at = std::getenv("T4R_SAVES"); at && *at) {
            root = at;
        } else if (char* pref = SDL_GetPrefPath(nullptr, "t4r")) {
            root = std::filesystem::path(reinterpret_cast<const char8_t*>(pref)) / "memcard";
            SDL_free(pref);
        }
        std::fprintf(stderr, "saves: %s\n", root.string().c_str());
        card_ = std::make_unique<MemoryCard>(root);
    }
    return *card_;
}

Engine::~Engine() {
    stack_.clear();
    gpu_.reset(); // before its window
    sound_.close();
    audio_.close(); // before SDL_Quit: the stream belongs to the audio subsystem
    if (window_)
        SDL_DestroyWindow((SDL_Window*)window_);
    SDL_Quit();
}

void Engine::pump_events() {
    // Poll only: run() paces the frames (a wait here would add up to 16 ms to each one).
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_QUIT)
            quit_ = true;
        if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE)
            quit_ = true;
        if (ev.type == SDL_EVENT_KEY_DOWN && (ev.key.key == SDLK_F11 || (ev.key.key == SDLK_RETURN && ev.key.mod & SDL_KMOD_ALT))) {
            if (!ev.key.repeat)
                SDL_SetWindowFullscreen((SDL_Window*)window_, !(SDL_GetWindowFlags((SDL_Window*)window_) & SDL_WINDOW_FULLSCREEN));
            continue; // not the pad's Start
        }
        if (ev.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN)
            SDL_HideCursor();
        if (ev.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN)
            SDL_ShowCursor();
        pad_.feed(ev);
    }
}

void Engine::gpu_begin() {
    if (!gpu_)
        return;
    int w = opt_.width, h = opt_.height;
    SDL_GetWindowSizeInPixels((SDL_Window*)window_, &w, &h);
    gpu_drew_ = false;
    gpu_->begin(w, h, opt_.over > 0 ? opt_.over : h <= 1440 ? 2 : 1);
}

void Engine::render_and_present() {
    gpu_begin();
    if (!stack_.empty())
        stack_.back()->draw(*this, fb_);
    if (gpu_) {
        if (!gpu_drew_)
            gpu_->end_pixels(fb_.pixels(), fb_.width(), fb_.height());
        gpu_->present();
        return;
    }
    SDL_Surface* win = SDL_GetWindowSurface((SDL_Window*)window_);
    if (!win)
        return;
    SDL_FillSurfaceRect(win, nullptr, SDL_MapSurfaceRGB(win, 0, 0, 0));
    // Fit the 640x448 frame into the window, keeping the 10:7 aspect (letterbox bars stay black).
    SDL_Rect dst;
    float s = std::min(float(win->w) / fb_.width(), float(win->h) / fb_.height());
    dst.w = int(fb_.width() * s);
    dst.h = int(fb_.height() * s);
    dst.x = (win->w - dst.w) / 2;
    dst.y = (win->h - dst.h) / 2;
    SDL_Surface* src = SDL_CreateSurfaceFrom(fb_.width(), fb_.height(), SDL_PIXELFORMAT_RGBA32, fb_.pixels(),
                                             int(fb_.pitch()));
    SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_NONE); // the frame is opaque; never blend it onto the bars
    SDL_BlitSurfaceScaled(src, nullptr, win, &dst, SDL_SCALEMODE_NEAREST);
    SDL_DestroySurface(src);
    SDL_UpdateWindowSurface((SDL_Window*)window_);
}

// The --pad script: "frame:button,..." or "from-to:button,..." injected on each frame (headless tests).
uint32_t Engine::script_bits(int frame) {
    uint32_t bits = 0;
    for (size_t a = 0; a < opt_.pad_script.size();) {
        size_t comma = opt_.pad_script.find(',', a);
        std::string item =
            opt_.pad_script.substr(a, comma == std::string::npos ? std::string::npos : comma - a);
        a = comma == std::string::npos ? opt_.pad_script.size() : comma + 1;
        size_t colon = item.find(':');
        if (colon == std::string::npos)
            continue;
        // "N:button" presses on frame N; "A-B:button" holds from frame A through frame B.
        const std::string when = item.substr(0, colon);
        const size_t dash = when.find('-');
        const int from = std::stoi(when.substr(0, dash));
        const int to = dash == std::string::npos ? from : std::stoi(when.substr(dash + 1));
        if (frame >= from && frame <= to)
            bits |= pad_bit(item.substr(colon + 1));
    }
    return bits;
}

int Engine::run() {
    int frames = 0;
    // Interactive runs are paced to the PS2's NTSC field rate (59.94 Hz): the screens advance the game
    // one tick per frame, so an unpaced loop would run the fight as fast as the machine draws. A late
    // frame starts the next one at once (no catch-up burst). Headless runs (--frames) are not paced.
    // Debt (D21 rule 5): the tick and the draw are still one call; a fixed-step loop that ticks
    // independently of the render rate needs them split.
    constexpr Uint64 kFrameNs = 1001000000ull / 60; // 16.683 ms
    const bool paced = opt_.frames <= 0 && !std::getenv("T4R_UNPACED");
    Uint64 next = SDL_GetTicksNS() + kFrameNs;
    while (!quit_) {
        pump_events();
        const uint32_t script = script_bits(frames);
        uint32_t edges = pad_.edges() | script;
        held_ = pad_.state().buttons | script; // script bits count as held for that frame
        if (!stack_.empty())
            stack_.back()->on_pad(*this, edges);
        if (std::getenv("T4R_PAD_DEBUG"))
            std::fprintf(stderr, "pad f=%d edges=0x%x stack=%zu\n", frames, edges, stack_.size());
        while (!stack_.empty() && stack_.back()->quit_requested)
            stack_.pop_back();
        if (stack_.empty())
            quit_ = true;
        render_and_present();
        sound_.frame();
        if (++frames >= opt_.frames && opt_.frames > 0)
            quit_ = true;
        if (paced) {
            const Uint64 now = SDL_GetTicksNS();
            if (now < next) {
                SDL_DelayPrecise(next - now);
                next += kFrameNs;
            } else {
                next = now + kFrameNs;
            }
        }
    }
    export_sys();
    return 0;
}

int Engine::run_shot() {
    // --frames N with --pad: feed the scripted edges each frame (screens pop and push like in run()),
    // then draw the last frame and write the PNG.
    for (int i = 0; i < opt_.frames - 1; i++) {
        if (!stack_.empty()) {
            const uint32_t script = script_bits(i);
            held_ = script;
            stack_.back()->on_pad(*this, script);
            if (std::getenv("T4R_PAD_DEBUG") && (script || i > opt_.frames - 3))
                std::fprintf(stderr, "shot f=%d edges=0x%x stack=%zu\n", i, script,
                             stack_.size());
            while (!stack_.empty() && stack_.back()->quit_requested)
                stack_.pop_back();
            if (stack_.empty())
                break;
            gpu_begin();
            stack_.back()->draw(*this, fb_);
            if (gpu_)
                gpu_->present();
        }
    }
    gpu_begin();
    if (!stack_.empty())
        stack_.back()->draw(*this, fb_);
    int w = fb_.width(), h = fb_.height();
    std::vector<u32> shown(fb_.pixels(), fb_.pixels() + size_t(w) * size_t(h));
    if (gpu_ && gpu_drew_)
        gpu_->read(shown, w, h);
    if (!write_png(opt_.shot_path, w, h, shown.data())) {
        std::fprintf(stderr, "cannot write %s\n", opt_.shot_path.c_str());
        return 1;
    }
    std::printf("wrote %s (%dx%d)\n", opt_.shot_path.c_str(), w, h);
    export_sys();
    return 0;
}

bool Engine::load_sys_file(const std::string& path) {
    // Read a system data file (or a whole card image) into the progress + rankings blocks.
    std::ifstream f;
    if (std::filesystem::is_regular_file(path))
        f.open(path, std::ios::binary);
    if (!f.is_open()) {
        std::fprintf(stderr, "load-sys: cannot read %s\n", path.c_str());
        return false;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
    if (card_is_card(data)) { // a whole card image: take the game's file out of it
        std::string cerr;
        if (!card_read_file(data, "BASLUS-20328Tekken-4/BASLUS-20328Tekken-4", data, cerr)) {
            std::fprintf(stderr, "load-sys: %s\n", cerr.c_str());
            return false;
        }
    }
    std::vector<uint8_t> plain;
    std::string serr;
    if (!sys_decode(data.data(), data.size(), plain, serr)) {
        std::fprintf(stderr, "load-sys: %s\n", serr.c_str());
        return false;
    }
    std::memcpy(progress_, plain.data() + kProgressOff, kProgressSize);
    progress_imported_ = true;
    rankings_.resize(kRankingsSize);
    std::memcpy(rankings_.data(), plain.data() + kRankingsFileOff, kRankingsSize);
    return true;
}

bool Engine::write_sys_file(const std::string& path) {    std::vector<uint8_t> plain(kSysSize, 0);
    std::vector<uint8_t> buf(kSysSize);
    uint32_t sz = uint32_t(kSysSize);
    std::memcpy(plain.data() + 1, &sz, 4); // the size field is unaligned (saves.md §5.1)
    std::memcpy(plain.data() + kProgressOff, progress_, kProgressSize);
    if (rankings_.size() == size_t(kRankingsSize))
        std::memcpy(plain.data() + kRankingsFileOff, rankings_.data(), kRankingsSize);
    sys_encode(plain.data(), buf.data());
    std::ofstream f(path, std::ios::binary);
    if (!f.is_open())
        return false;
    f.write(reinterpret_cast<const char*>(buf.data()), kSysSize);
    std::printf("wrote %s (%d bytes)\n", path.c_str(), kSysSize);
    return true;
}

} // namespace t4r
