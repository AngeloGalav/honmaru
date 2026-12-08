#include "app/engine.h"

#include <SDL3/SDL.h>

#include <cstdio>

#include "app/browser.h"
#include "app/fight_screen.h"
#include "app/menu_screen.h"
#include "app/png.h"
#include "app/screen.h"
#include "app/text_screen.h"

namespace t4r {

bool Engine::init(const Options& opt, std::string& err) {
    opt_ = opt;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    window_ = SDL_CreateWindow("Tekken 4 Revisited", opt.width, opt.height, 0);
    if (!window_) {
        err = std::string("SDL window: ") + SDL_GetError();
        return false;
    }
    fb_.resize(opt.width, opt.height);
    vfs_ = std::make_unique<Vfs>();
    if (!vfs_->open(opt.iso, opt.mod_dir, err))
        return false;
    pad_.open();
    std::string aerr;
    if (!audio_.open(aerr)) // not fatal: headless runs have no real audio
        std::fprintf(stderr, "audio: %s (continuing without sound)\n", aerr.c_str());
    if (opt.screen == "browser")
        push_screen(std::make_unique<BrowserScreen>());
    else if (opt.screen == "fight") {
        auto s = std::make_unique<FightScreen>();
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
    else if (opt.screen == "menu") {
        auto s = std::make_unique<MenuScreen>();
        if (!s->init(*this, err))
            return false;
        push_screen(std::move(s));
    }
    else {
        err = "unknown screen: " + opt.screen;
        return false;
    }
    return true;
}

Engine::~Engine() {
    stack_.clear();
    audio_.close(); // before SDL_Quit: the stream belongs to the audio subsystem
    if (window_)
        SDL_DestroyWindow((SDL_Window*)window_);
    SDL_Quit();
}

void Engine::pump_events() {
    SDL_Event ev;
    if (!SDL_WaitEventTimeout(&ev, 16))
        return;
    do {
        if (ev.type == SDL_EVENT_QUIT)
            quit_ = true;
        if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE)
            quit_ = true;
        pad_.feed(ev);
    } while (SDL_PollEvent(&ev));
}

void Engine::render_and_present() {
    if (!stack_.empty())
        stack_.back()->draw(*this, fb_);
    SDL_Surface* win = SDL_GetWindowSurface((SDL_Window*)window_);
    if (!win)
        return;
    SDL_Surface* src = SDL_CreateSurfaceFrom(fb_.width(), fb_.height(), SDL_PIXELFORMAT_RGBA32, fb_.pixels(),
                                             int(fb_.pitch()));
    SDL_BlitSurface(src, nullptr, win, nullptr);
    SDL_DestroySurface(src);
    SDL_UpdateWindowSurface((SDL_Window*)window_);
}

int Engine::run() {
    int frames = 0;
    while (!quit_) {
        pump_events();
        uint32_t edges = pad_.edges();
        if (!stack_.empty())
            stack_.back()->on_pad(*this, edges);
        while (!stack_.empty() && stack_.back()->quit_requested)
            stack_.pop_back();
        if (stack_.empty())
            quit_ = true;
        render_and_present();
        audio_.feed_silence(32);
        if (opt_.frames > 0 && ++frames >= opt_.frames)
            quit_ = true;
    }
    return 0;
}

int Engine::run_shot() {
    for (int i = 1; i < opt_.frames; i++) // --frames N: let the screen tick N-1 times first, then shoot
        if (!stack_.empty())
            stack_.back()->draw(*this, fb_);
    if (!stack_.empty())
        stack_.back()->draw(*this, fb_);
    if (!write_png(opt_.shot_path, fb_.width(), fb_.height(), fb_.pixels())) {
        std::fprintf(stderr, "cannot write %s\n", opt_.shot_path.c_str());
        return 1;
    }
    std::printf("wrote %s (%dx%d)\n", opt_.shot_path.c_str(), fb_.width(), fb_.height());
    return 0;
}

} // namespace t4r
