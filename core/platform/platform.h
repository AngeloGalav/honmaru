#pragma once

// What the game needs of the machine it runs on. The core (core/) holds the game and has no window, graphics, sound or file
// library in it; a port (ports/<name>/) gives it these. docs/ARCHITECTURE.md has the whole picture.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r {

class Disc;
namespace gs {
class Painter;
}

// Bytes at a place: the disc's image.
class ByteSource {
public:
    virtual ~ByteSource() = default;
    virtual u64 size() const = 0;
    virtual bool read_at(u64 at, void* to, size_t n) = 0; // all of them, or false
};

// Jobs 0 to n - 1, on as many threads as the port likes. start() may return before they are done; the caller helps in wait().
class Workers {
public:
    virtual ~Workers() = default;
    virtual void start(size_t n, std::function<void(size_t)> job) = 0;
    virtual void wait() = 0;
    void run(size_t n, std::function<void(size_t)> job) { start(n, std::move(job)), wait(); }
};

// The same on the caller's thread alone.
class NoWorkers final : public Workers {
public:
    void start(size_t n, std::function<void(size_t)> job) override {
        for (size_t i = 0; i < n; i++)
            job(i);
    }
    void wait() override {}
};

// One job at a time on a thread of its own: the game's reads of the disc, or a part of a frame's drawing.
class Reader {
public:
    virtual ~Reader() = default;
    virtual void start(std::function<void()> job) = 0; // the one before is over
    virtual bool done() = 0;                           // without waiting
    virtual void wait() = 0;
};

// Where the saves are: folders and files by their path from the store's root, as "folder/file"; "" is the root.
class SaveStore {
public:
    struct Entry {
        std::string name;
        bool folder = false;
        u64 size = 0;
        s64 changed = 0; // seconds since 1970
    };
    virtual ~SaveStore() = default;
    virtual bool prepare() = 0;                                               // the root is there, or is made
    virtual std::optional<Entry> find(const std::string& path) = 0;
    virtual std::vector<Entry> list(const std::string& folder) = 0;           // in any order
    virtual bool read(const std::string& path, Bytes& to) = 0;
    virtual bool write(const std::string& path, ByteSpan bytes) = 0;          // whole: a write cut short leaves the old file
    virtual bool make_folder(const std::string& path) = 0;
    virtual bool remove(const std::string& path) = 0;                         // a file, or an empty folder
};

// One film of the disc, picture by picture (docs/formats/mpeg2_fmv.md); core/video has the stream and its sound.
class FilmDecoder {
public:
    struct Picture {
        int width = 0, height = 0;
        std::vector<u32> rgba; // 0xAABBGGRR
    };
    virtual ~FilmDecoder() = default;
    virtual bool open(const Disc& disc, int film, std::string& err) = 0;
    virtual bool next(Picture& out) = 0; // false at the end
    virtual void read_audio(size_t frames, std::vector<s16>& out) = 0; // up to so many stereo frames, added to `out`
    // One that goes by the time, and gives the port the sound itself: the number of the picture that next() gave last. It is asked every
    // field then, and leaves `out` alone while the picture stays. Below 0: a picture is wanted every two fields.
    virtual int at() const { return -1; }
};

// One line of the display page: what the port lets the player choose about the picture.
struct Setting {
    std::string name;                // capitals, digits and . : - ' ( ) are the letters there are
    std::string help;                // one or two lines
    std::vector<std::string> values; // in the same letters
    int value = 0;
};

class Platform {
public:
    virtual ~Platform() = default;
    // The display page's lines, and a choice made on it, which holds at once and next time. None: there is no such page.
    virtual std::vector<Setting> display() { return {}; }
    virtual void set_display(size_t line, int value) { (void)line, (void)value; }
    // The picture's width over its height as the player sees it: 4:3 on the console. Wider: the stages show more at the sides.
    virtual float shape() const { return 4.0f / 3; }
    // On a wider picture, the fight's life bars go from side to side of it instead of the console's.
    virtual bool wide_bars() const { return false; }
    // The films, in a picture of shape(): without their top and bottom.
    virtual bool cut_films() const { return false; }
    // On a wider picture, the story's paintings are drawn out to its sides instead of keeping the console's shape.
    virtual bool wide_stories() const { return false; }
    // The fighters' select without its 30 seconds: a row of the game's options that the console doesn't have, kept by the port.
    virtual bool endless_select() const { return false; }
    virtual void set_endless_select(bool on) { (void)on; }
    // The fight's sums by the processor alone where the console's bits cost most: a row of the game's options, kept by the port. Off: as on the PS2.
    virtual bool fast_math() const { return false; }
    virtual void set_fast_math(bool on) { (void)on; }
    // A row to leave the program with, where programs are left that way.
    virtual bool can_quit() { return false; }
    virtual void quit() {}
    // Draws in the place of the core's own rasteriser and keeps the picture; none: the core gives pixels.
    virtual gs::Painter* painter() { return nullptr; }
    virtual Workers& workers() = 0;
    // Reads the disc beside the game, as the console did; none: each read is over at once, and the game stands still for it.
    virtual Reader* reader() { return nullptr; }
    // Prepares a part of the frame's drawing beside the game, once a frame and for some milliseconds. The game waits for it before the frame's
    // drawing is over, so it wants a core with time to spare. None: the game's thread does all of it.
    virtual Reader* helper() { return nullptr; }
    // Another one, on a core of its own: what comes while the first is at work is done there. None: the first does it after, or the game's thread.
    virtual Reader* second_helper() { return nullptr; }
    // The works it may take, a bit for each Side::Work (platform/side.h); asked at each step. A port whose second helper has the core of another busy thread
    // can keep it to what is wanted soonest. Without the cloth (~(1u << Side::kCloth)) the first helper does that; the second takes
    // it only if it still waits when the next step begins.
    virtual u32 second_takes() { return ~0u; }
    // Whether the first helper takes the cloth before the picture's works (the rigs, the stage). The game waits less for the cloth then, and the second helper has
    // more of those works to do. No: after all else there is. Only where the second does not take the cloth; asked at each step.
    virtual bool cloth_first() { return true; }
    // A picture with the 3D scene is about to be drawn, on the game's thread: between the game's step and all of the drawing. A port whose graphics thread is
    // still at the picture before may wait for it here, where the two would hold each other up; the helpers have the cloth, the stage's pieces and the
    // see-through things from the step meanwhile. Not called for a frame that is not drawn, nor in the menus. It may only wait: nothing of the game's may be called.
    virtual void before_draw() {}
    virtual SaveStore& saves() = 0;
    virtual std::unique_ptr<FilmDecoder> film() = 0; // none: films are passed over
    // A film's sound, interleaved stereo, played after what was given before. The game's own goes through GameSound (game/sound.h).
    virtual void film_sound(const s16* pcm, size_t frames, int rate) = 0;
    virtual void film_sound_stop() = 0;
};

} // namespace t4r
