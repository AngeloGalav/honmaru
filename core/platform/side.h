#pragma once

// Work done beside the game on a helper (Platform::helper), in parts that don't touch each other. The helper takes them in turn; when the
// game needs them done it takes what is left itself, and waits only for a part the helper is in the middle of. So a helper whose core is
// busy with something else costs next to nothing: its job finds no parts left when it gets to run, whenever that is.

#include <atomic>
#include <functional>
#include <memory>

#include "platform/platform.h"

namespace t4r {

class Side {
public:
    // work(k) for k below n, on either thread; the parts' data stay as they are until over() is back. The one before is over.
    template <class Work>
    void start(Reader* helper, u32 n, Work work) {
        if (!job_)
            job_ = std::make_shared<Job>();
        if (!job_->work)
            job_->work = std::move(work);
        job_->state.store(n, std::memory_order_release);
        helper_ = helper;
        if (helper->done()) // else it still has an old job to begin: that one may find these parts, or nobody does
            helper->start([job = job_] { job->run(); });
    }
    void over() {
        if (!job_)
            return;
        while (job_->part())
            ;
        if (job_->state.load(std::memory_order_acquire) & kBusy)
            helper_->wait();
    }

private:
    static constexpr u32 kBusy = 0x80000000u, kNext = 0x100; // the parts in the low byte, those taken above it
    struct Job {
        std::function<void(u32)> work;
        std::atomic<u32> state{0};
        bool take(u32 busy, u32& k) {
            u32 s = state.load(std::memory_order_acquire);
            do {
                k = (s & ~kBusy) >> 8;
                if (k >= (s & 0xFF))
                    return false;
            } while (!state.compare_exchange_weak(s, (s + kNext) | busy, std::memory_order_acq_rel, std::memory_order_acquire));
            return true;
        }
        bool part() { // the game's
            u32 k;
            if (!take(0, k))
                return false;
            work(k);
            return true;
        }
        void run() { // the helper's
            for (u32 k; take(kBusy, k); state.fetch_and(~kBusy, std::memory_order_release))
                work(k);
        }
    };
    std::shared_ptr<Job> job_; // the helper's own copy may outlive the game's
    Reader* helper_ = nullptr;
};

} // namespace t4r
