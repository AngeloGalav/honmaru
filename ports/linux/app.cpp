#include "linux/app.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "linux/aids.h"
#include "linux/video/film_ffmpeg.h"
#include "save/cardfile.h"
#include "save/sysdata.h"

namespace t4r {

namespace {
constexpr const char* kSystemFolder = "BASLUS-20328Tekken-4"; // on the memory card (saves.md §1)
const std::string kSystemFile = std::string(kSystemFolder) + "/" + kSystemFolder;
} // namespace

bool App::open(const Options& options, std::string& err) {
    options_ = options;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    // Without sound or pads the game still plays: silent, on the keyboard.
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
        std::fprintf(stderr, "sound: %s\n", SDL_GetError());
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
        std::fprintf(stderr, "pads: %s (keyboard only)\n", SDL_GetError());
    if (!open_disc(disc_, options.iso, err))
        return false;
    std::filesystem::path root;
    if (const char* at = std::getenv("T4R_SAVES"); at && *at) {
        root = at;
    } else if (char* user = SDL_GetPrefPath(nullptr, "t4r")) {
        root = std::filesystem::path(reinterpret_cast<const char8_t*>(user)) / "memcard";
        SDL_free(user);
    }
    std::fprintf(stderr, "saves: %s\n", root.string().c_str());
    saves_ = std::make_unique<FolderSaves>(root);
    if (!options.import_sys.empty() && !import_system(options.import_sys))
        return err = "nothing imported", false;

    window_ = SDL_CreateWindow("Tekken 4", options.width, options.height, SDL_WINDOW_RESIZABLE);
    if (!window_) {
        err = std::string("SDL window: ") + SDL_GetError();
        return false;
    }
    if (options.fullscreen)
        SDL_SetWindowFullscreen(window_, true);
    if (!options.software) {
        gpu_ = std::make_unique<GpuPainter>();
        if (std::string why; gpu_->open(window_, why)) {
            std::fprintf(stderr, "picture: on the GPU (%s)\n", gpu_->driver());
        } else {
            std::fprintf(stderr, "picture: %s; drawn by the processor instead\n", why.c_str());
            gpu_.reset();
        }
    }
    pad_.open();
    std::string silent;
    if (!film_sound_.open(silent))
        std::fprintf(stderr, "sound: %s\n", silent.c_str());
    game_ = std::make_unique<Game>(*this, disc_);
    if (!start_game(*game_, err)) // the console's start, unless an aid says otherwise
        return false;
    if (!sound_out_.open(game_->sound(), options.frames <= 0 && !std::getenv("T4R_UNPACED"), silent))
        std::fprintf(stderr, "sound: %s\n", silent.c_str());
    return true;
}

App::~App() {
    sound_out_.close(); // its thread reads the game's
    game_.reset();
    gpu_.reset(); // before its window
    film_sound_.close();
    if (window_)
        SDL_DestroyWindow(window_);
    SDL_Quit();
}

std::unique_ptr<FilmDecoder> App::film() { return std::make_unique<video::FfmpegFilm>(); }

void App::events() {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_QUIT || (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE))
            quit_ = true;
        if (ev.type == SDL_EVENT_KEY_DOWN && (ev.key.key == SDLK_F11 || (ev.key.key == SDLK_RETURN && ev.key.mod & SDL_KMOD_ALT))) {
            if (!ev.key.repeat)
                SDL_SetWindowFullscreen(window_, !(SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN));
            continue; // not the pad's Start
        }
        if (ev.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN)
            SDL_HideCursor();
        if (ev.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN)
            SDL_ShowCursor();
        pad_.feed(ev);
    }
}

void App::show(const Game::Shown& shown) {
    pixels_ = shown.pixels;
    if (!gpu_) {
        after_frame(*this, *game_);
        return show_pixels(shown.pixels);
    }
    if (shown.painted)
        gpu_->end({{shown.fade[0], shown.fade[1], shown.fade[2]}, shown.fade_amount}, shown.again);
    else
        gpu_->end_pixels(shown.pixels, Game::kWidth, Game::kHeight);
    after_frame(*this, *game_); // the picture can be read until it is presented
    gpu_->present();
}

// The processor's picture, as large as fits the window, with black around it.
void App::show_pixels(const u32* px) {
    SDL_Surface* const to = SDL_GetWindowSurface(window_);
    if (!to)
        return;
    SDL_FillSurfaceRect(to, nullptr, SDL_MapSurfaceRGB(to, 0, 0, 0));
    const float s = std::min(float(to->w) / Game::kWidth, float(to->h) / Game::kHeight);
    SDL_Rect at{0, 0, int(Game::kWidth * s), int(Game::kHeight * s)};
    at.x = (to->w - at.w) / 2, at.y = (to->h - at.h) / 2;
    SDL_Surface* const from = SDL_CreateSurfaceFrom(Game::kWidth, Game::kHeight, SDL_PIXELFORMAT_RGBA32, const_cast<u32*>(px), Game::kWidth * 4);
    SDL_SetSurfaceBlendMode(from, SDL_BLENDMODE_NONE);
    SDL_BlitSurfaceScaled(from, nullptr, to, &at, SDL_SCALEMODE_NEAREST);
    SDL_DestroySurface(from);
    SDL_UpdateWindowSurface(window_);
}

bool App::shown_picture(std::vector<u32>& px, int& w, int& h) {
    if (gpu_)
        return gpu_->read(px, w, h);
    if (!pixels_)
        return false;
    w = Game::kWidth, h = Game::kHeight;
    px.assign(pixels_, pixels_ + size_t(w) * size_t(h));
    return true;
}

int App::run() {
    // The console's 59.94 fields a second. A late frame starts the next one at once, without catching up.
    constexpr Uint64 kField = 1001000000ull / 60;
    const bool paced = options_.frames <= 0 && !std::getenv("T4R_UNPACED");
    Uint64 next = SDL_GetTicksNS() + kField;
    for (int frame = 0; !quit_ && (options_.frames <= 0 || frame < options_.frames); frame++) {
        events();
        const PadState& p = pad_.state();
        if (gpu_) {
            int w = options_.width, h = options_.height;
            SDL_GetWindowSizeInPixels(window_, &w, &h);
            gpu_->begin(w, h, options_.over > 0 ? options_.over : h <= 1440 ? 2 : 1);
        }
        show(game_->frame(pad_game_raw(p.buttons | scripted_buttons(options_.pad_script, frame), p.lx, p.ly)));
        sound_out_.frame();
        if (!paced)
            continue;
        const Uint64 now = SDL_GetTicksNS();
        if (now < next)
            SDL_DelayPrecise(next - now);
        next = std::max(now, next) + kField;
    }
    return options_.export_sys.empty() || export_system(options_.export_sys) ? 0 : 1;
}

// The game's options, unlocks and records, from the file the console keeps or a whole card's image, checked, into the saves. What
// was there is kept beside it.
bool App::import_system(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::vector<u8> data(std::istreambuf_iterator<char>(in), {}), plain;
    std::string why = in.is_open() ? "" : "cannot read it";
    if (why.empty() && card_is_card(data)) {
        const std::vector<u8> card = std::move(data);
        card_read_file(card, kSystemFile, data, why);
    }
    if (why.empty())
        sys_decode(data.data(), data.size(), plain, why);
    if (!why.empty()) {
        std::fprintf(stderr, "import: %s: %s\n", path.c_str(), why.c_str());
        return false;
    }
    Bytes old;
    if (!saves_->prepare() || !(saves_->find(kSystemFolder) || saves_->make_folder(kSystemFolder)))
        return false;
    if (saves_->find(kSystemFile) && !(saves_->read(kSystemFile, old) && saves_->write(kSystemFile + ".before-import", old)))
        return false;
    return saves_->write(kSystemFile, data);
}

bool App::export_system(const std::string& path) {
    Bytes data;
    if (!saves_->find(kSystemFile) || !saves_->read(kSystemFile, data)) {
        std::fprintf(stderr, "export: no save yet\n");
        return false;
    }
    std::ofstream to(path, std::ios::binary);
    to.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return bool(to);
}

} // namespace t4r
