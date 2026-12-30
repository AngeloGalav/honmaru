#pragma once

// Work done beside the game on one or two helpers (Platform::helper, second_helper), in parts that don't touch each other. All that is to be
// done is on one board, and a helper that has begun takes parts from it, the oldest work first, until none is left. When the game needs some
// work done it takes what is left of it itself, and waits only for a part of it a helper is in the middle of, whatever else the helper goes on to. So a helper whose core is busy with
// something else costs next to nothing: it finds no parts left when it gets to run, whenever that is.

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

#include "platform/platform.h"

namespace t4r {

class Side {
public:
    enum Work { kCrowd, kMotion, kPose, kCloth, kPeople, kPoses, kNodes, kSprites, kRigs, kStage, kLate, kFlocks, kTidy, kPrepare, kWorks };

    // Who helps, or null. Only while nothing is going on.
    void helpers(Reader* first, Reader* second) { helper_[0] = first, helper_[1] = second; }
    bool any() const { return helper_[0] || helper_[1]; }
    bool idle() const { return (helper_[0] && helper_[0]->done()) || (helper_[1] && helper_[1]->done()); } // one of them would begin at once
    // work(k) for k below n, on any thread; the parts' data stay as they are until over(which) is back. The same work each time for a `which`.
    template <class F>
    void start(Work which, u32 n, F work) {
        if (!board_)
            board_ = std::make_shared<Board>();
        Job& job = board_->jobs[which];
        if (!job.work)
            job.work = std::move(work);
        job.state.store(n, std::memory_order_release);
        for (u32 h = 0; h < 2 && n; h++)
            if (helper_[h] && helper_[h]->done()) // else it is at the board, or has yet to get there
                helper_[h]->start([board = board_, h] { board->run(h); }), n--;
    }
    // Of the work begun last: whether a part of it still waits for someone to take it, or a helper is in the middle of one.
    bool waits(Work which) const { return board_ && board_->jobs[which].left(); }
    bool busy(Work which) const { return board_ && (board_->jobs[which].state.load(std::memory_order_acquire) & (kBusy | kBusy << 1)) != 0; }
    void take(Work which) { // a part that waits, here and now
        if (board_)
            board_->jobs[which].part(0);
    }
    void over(Work which) {
        if (!board_)
            return;
        Job& job = board_->jobs[which];
        while (job.part(0))
            ;
        for (u32 h = 0; h < 2; h++) { // none is left to take, so a helper that lets go of `held` does not take it again
            const auto busy = [&] { return (job.state.load(std::memory_order_acquire) & kBusy << h) != 0; };
            while (busy() && other(which))
                ;
            for (u32 k = 0; k < kSpins && busy(); k++)
                ;
            if (busy())
                const std::lock_guard until(job.held[h]);
        }
    }

private:
    // While a helper is in the middle of some of a picture's work, some more of the same picture's: all of it has to be there before the picture is. (Not so the
    // cloth: a helper has time for that later. Nor the next fight's models.)
    bool other(Work which) {
        if (which < kSprites)
            return false;
        for (u32 w = kSprites; w < kPrepare; w++)
            if (w != which && board_->jobs[w].part(0))
                return true;
        return false;
    }
    static constexpr u32 kBusy = 0x40000000u, kNext = 0x100; // a bit for each helper, the parts in the low byte, those taken above it
    static constexpr u32 kSpins = 500; // some hundredths of a millisecond, before the thread sleeps
    struct Job {
        std::function<void(u32)> work;
        std::atomic<u32> state{0};
        std::mutex held[2]; // by a helper, for as long as its busy bit is set
        bool left() const {
            const u32 s = state.load(std::memory_order_acquire);
            return (s & (kBusy - 1)) >> 8 < (s & 0xFF);
        }
        bool part_held(u32 h) {
            if (!left())
                return false;
            const std::lock_guard hold(held[h]);
            return part(kBusy << h);
        }
        bool part(u32 busy) { // one of them, if one is left
            u32 s = state.load(std::memory_order_acquire), k;
            do {
                k = (s & (kBusy - 1)) >> 8;
                if (k >= (s & 0xFF))
                    return false;
            } while (!state.compare_exchange_weak(s, (s + kNext) | busy, std::memory_order_acq_rel, std::memory_order_acquire));
            work(k);
            if (busy)
                state.fetch_and(~busy, std::memory_order_release);
            return true;
        }
    };
    struct Board {
        Job jobs[kWorks];
        void run(u32 h) {
            for (bool found = true; found;) {
                found = false;
                for (Job& job : jobs)
                    while (job.part_held(h))
                        found = true;
            }
        }
    };
    std::shared_ptr<Board> board_; // a helper's own copy may outlive the game's
    Reader* helper_[2] = {};
};

Side& side(); // the game's thread's

} // namespace t4r
