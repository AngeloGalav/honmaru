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
constexpr float kShapes[] = {4.0f / 3, 16.0f / 9, 16.0f / 10};

// The settings by name: where each is, and its most.
struct Kept {
    const char* name;
    int DisplaySettings::* at;
    int least, most;
};
constexpr Kept kKept[] = {{"fullscreen", &DisplaySettings::fullscreen, 0, 1}, {"width", &DisplaySettings::width, 320, 16384}, {"height", &DisplaySettings::height, 240, 16384},
                          {"shape", &DisplaySettings::shape, 0, 2}, {"detail", &DisplaySettings::detail, 0, 3}, {"filter", &DisplaySettings::filter, 0, 2}, {"vsync", &DisplaySettings::vsync, 0, 1},
                          {"bars", &DisplaySettings::bars, 0, 1}, {"films", &DisplaySettings::films, 0, 2}, {"stories", &DisplaySettings::stories, 0, 1}, {"endless_select", &DisplaySettings::endless, 0, 1}, {"fast_math", &DisplaySettings::fast_math, 0, 1}};
} // namespace

void DisplaySettings::load(const std::filesystem::path& from) {
    std::ifstream in(from);
    std::string name;
    for (int value; in >> name >> value;)
        for (const Kept& k : kKept)
            if (name == k.name)
                this->*k.at = std::clamp(value, k.least, k.most);
}

void DisplaySettings::save(const std::filesystem::path& to) const {
    std::ofstream out(to);
    for (const Kept& k : kKept)
        out << k.name << ' ' << this->*k.at << '\n';
    if (!out)
        std::fprintf(stderr, "settings: cannot write %s\n", to.string().c_str());
}

std::vector<std::pair<int, int>> App::sizes() const {
    std::vector<std::pair<int, int>> all = {{960, 720}, {1280, 720}, {1280, 800}, {1280, 960}, {1600, 900}, {1920, 1080}, {1920, 1200}, {2560, 1440}, {2560, 1600}, {3840, 2160}};
    if (SDL_Rect most; window_ && SDL_GetDisplayBounds(SDL_GetDisplayForWindow(window_), &most))
        std::erase_if(all, [&](const auto& s) { return s.first > most.w || s.second > most.h; });
    if (std::find(all.begin(), all.end(), std::pair{settings_.width, settings_.height}) == all.end())
        all.push_back({settings_.width, settings_.height});
    std::sort(all.begin(), all.end());
    return all;
}

// The display page. By the processor there is only the window.
std::vector<Setting> App::display() {
    Setting size{"WINDOW", "The window's size. In full screen the picture\nhas the screen's own.", {}, 0};
    for (const auto& s : sizes()) {
        if (s == std::pair{settings_.width, settings_.height})
            size.value = int(size.values.size());
        size.values.push_back(std::to_string(s.first) + "X" + std::to_string(s.second));
    }
    std::vector<Setting> all = {{"SCREEN", "A window or the full screen.\nF11 changes it too.", {"WINDOW", "FULL SCREEN"}, settings_.fullscreen}, size};
    if (gpu_) {
        all.push_back({"ASPECT RATIO", "4:3 is the console's. The wider ones show more\nof the stage at the sides.", {"4:3", "16:9", "16:10"}, settings_.shape});
        all.push_back({"LIFE BARS", "In a fight: 4:3 keeps the console's place, 16:9\ngoes to the sides of a wide picture.", {"4:3", "16:9"}, settings_.bars});
        all.push_back({"MOVIES", "4:3 is how they were made. 16:9 draws them out,\n16:9 CUT leaves out their top and bottom.", {"4:3", "16:9", "16:9 CUT"}, settings_.films});
        all.push_back({"STORY PICTURES", "The paintings that tell a story. 4:3 is how they\nwere made, 16:9 draws them out.", {"4:3", "16:9"}, settings_.stories});
        all.push_back({"RESOLUTION", "How finely the picture is drawn. Above the screen's\nown, its edges get smoother.", {"CONSOLE", "SCREEN", "SCREEN X2", "SCREEN X3"}, settings_.detail});
        all.push_back({"TEXTURE FILTER", "Smooth filters everything, Console what the game\nfiltered, Sharp nothing.", {"SMOOTH", "CONSOLE", "SHARP"}, settings_.filter});
        all.push_back({"VSYNC", "Waits for the screen, so that the picture\ndoes not tear.", {"OFF", "ON"}, settings_.vsync});
    }
    return all;
}

void App::set_endless_select(bool on) {
    settings_.endless = on;
    settings_.save(settings_file_);
}

void App::set_fast_math(bool on) {
    settings_.fast_math = on;
    settings_.save(settings_file_);
}

void App::set_display(size_t line, int value) {
    switch (line) {
    case 0: SDL_SetWindowFullscreen(window_, (settings_.fullscreen = value) != 0); break;
    case 1:
        if (const auto all = sizes(); value >= 0 && size_t(value) < all.size()) {
            settings_.width = all[size_t(value)].first, settings_.height = all[size_t(value)].second;
            SDL_SetWindowSize(window_, settings_.width, settings_.height);
        }
        break;
    case 2: settings_.shape = value; break;
    case 3: settings_.bars = value; break;
    case 4: settings_.films = value; break;
    case 5: settings_.stories = value; break;
    case 6: settings_.detail = value, options_.over = 0; break;
    case 7: settings_.filter = value; break;
    case 8:
        settings_.vsync = value;
        if (gpu_ && !gpu_->vsync(value != 0))
            std::fprintf(stderr, "vsync: %s\n", SDL_GetError());
        break;
    default: return;
    }
    apply_look();
    settings_.save(settings_file_);
}

float App::shape() const { return !gpu_ ? 4.0f / 3 : film_up_ ? (settings_.films == 0 ? 4.0f / 3 : 16.0f / 9) : kShapes[settings_.shape]; }

void App::apply_look() {
    if (gpu_)
        gpu_->look = {shape(), options_.over > 0 ? options_.over : settings_.detail, GpuPainter::Look::Filter(settings_.filter), GpuPainter::Look::Film(settings_.films)};
}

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
        settings_file_ = root.string() + "-settings.txt";
    } else if (char* user = SDL_GetPrefPath(nullptr, "t4r")) {
        root = std::filesystem::path(reinterpret_cast<const char8_t*>(user)) / "memcard";
        settings_file_ = root.parent_path() / "settings.txt";
        SDL_free(user);
    }
    std::fprintf(stderr, "saves: %s\n", root.string().c_str());
    saves_ = std::make_unique<FolderSaves>(root);
    if (!options.import_sys.empty() && !import_system(options.import_sys))
        return err = "nothing imported", false;

    settings_.load(settings_file_);
    const int width = options.width > 0 ? options.width : settings_.width, height = options.height > 0 ? options.height : settings_.height;
    window_ = SDL_CreateWindow("Tekken 4", width, height, SDL_WINDOW_RESIZABLE);
    if (!window_) {
        err = std::string("SDL window: ") + SDL_GetError();
        return false;
    }
    if (options.fullscreen || settings_.fullscreen)
        SDL_SetWindowFullscreen(window_, true);
    if (!options.software) {
        gpu_ = std::make_unique<GpuPainter>();
        if (std::string why; gpu_->open(window_, why)) {
            std::fprintf(stderr, "picture: on the GPU (%s)\n", gpu_->driver());
            if (!settings_.vsync)
                gpu_->vsync(false);
        } else {
            std::fprintf(stderr, "picture: %s; drawn by the processor instead\n", why.c_str());
            gpu_.reset();
        }
    }
    apply_look();
    pad_.keyboard = options_.keyboard_second ? 1 : 0;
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
                set_display(0, !(SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN));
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
        if (gpu_) {
            if (const bool film = game_->film() != nullptr; film != film_up_)
                film_up_ = film, apply_look();
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(window_, &w, &h);
            gpu_->begin(w, h);
        }
        const auto word = [&](int player, const std::string& script) {
            const PadState p = pad_.state(player);
            return pad_game_raw(p.buttons | scripted_buttons(script, frame), p.lx, p.ly);
        };
        std::optional<u32> second;
        if (pad_.present(1) || !options_.pad2_script.empty())
            second = word(1, options_.pad2_script);
        show(game_->frame(word(0, options_.pad_script), second));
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
