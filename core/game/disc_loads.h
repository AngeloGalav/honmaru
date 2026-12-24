#pragma once

// The game's own reads of the disc into its RAM (docs/specs/loader.md §4.4). On the console another processor did them while the game went on,
// and the game asks every frame whether one is over; so with a port's Reader they are done beside it, one at a time as there. What was read goes
// into the RAM when the game asks and it is over, never before: no other thread writes there. Without a Reader a read is over at once.

#include <span>
#include <string>

#include "disc/disc.h"
#include "platform/platform.h"

namespace t4r {

class GameSound;

class DiscLoads {
public:
    explicit DiscLoads(Reader* reader) : reader_(reader) {}
    ~DiscLoads() { forget(); }
    // Mode 0: to `to` in the RAM; 6: a sound bank, to `to` in the sound's.
    void start(std::span<u8> ram, const Disc& disc, GameSound* sound, u32 sector, u32 to, u32 bytes, u32 mode);
    bool over(std::span<u8> ram, GameSound* sound); // and what was read is there
    void take_back(u32 sector, u32 mode);           // it is let run out, and leaves nothing
    u32 reads() const { return reads_; }            // how many came into the RAM
    void forget();                                  // the same for whatever runs, and waits for it

private:
    void deliver(std::span<u8> ram, GameSound* sound);

    Reader* const reader_;
    bool on_ = false, wanted_ = false;
    u32 reads_ = 0;
    u32 sector_ = 0, to_ = 0, mode_ = 0;
    Bytes data_;
    std::string failed_;
};

} // namespace t4r
