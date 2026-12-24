#pragma once

// The core's workers on the C++ library's threads.

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "platform/platform.h"

namespace t4r {

class Threads final : public Workers {
public:
    // n threads with the caller's own; 0: as many as the machine has, up to 12.
    explicit Threads(int n = 0) {
        if (n <= 0)
            n = std::clamp(int(std::thread::hardware_concurrency()), 1, 12);
        for (int i = 1; i < n; i++)
            threads_.emplace_back([this] { loop(); });
    }
    ~Threads() override {
        wait();
        {
            std::lock_guard l(m_);
            quit_ = true;
            generation_++;
        }
        cv_.notify_all();
        for (std::thread& t : threads_)
            t.join();
    }
    void start(size_t n, std::function<void(size_t)> job) override {
        wait();
        {
            std::lock_guard l(m_);
            job_ = std::move(job), n_ = n, next_ = 0, left_ = n;
            generation_++;
        }
        running_ = true;
        cv_.notify_all();
    }
    void wait() override {
        if (!running_)
            return;
        work();
        std::unique_lock l(m_);
        done_.wait(l, [this] { return left_ == 0 && inside_ == 0; });
        running_ = false;
    }

private:
    void work() {
        size_t did = 0;
        for (size_t i; (i = next_.fetch_add(1)) < n_; did++)
            job_(i);
        if (did) {
            std::lock_guard l(m_);
            left_ -= did;
        }
    }
    void loop() {
        u64 seen = 0;
        for (;;) {
            {
                std::unique_lock l(m_);
                cv_.wait(l, [&] { return generation_ != seen; });
                seen = generation_;
                if (quit_)
                    return;
                if (left_ == 0) // woken after the end
                    continue;
                inside_++;
            }
            work();
            std::lock_guard l(m_);
            inside_--;
            if (left_ == 0 && inside_ == 0)
                done_.notify_one();
        }
    }
    std::vector<std::thread> threads_;
    std::mutex m_;
    std::condition_variable cv_, done_;
    std::function<void(size_t)> job_;
    std::atomic<size_t> next_{0};
    size_t n_ = 0, left_ = 0;
    int inside_ = 0;
    u64 generation_ = 0;
    bool quit_ = false, running_ = false; // running_: the caller's alone
};

// One job at a time on a thread of its own.
class OneThread final : public Reader {
public:
    ~OneThread() override {
        {
            std::lock_guard l(m_);
            quit_ = true;
        }
        cv_.notify_all();
        thread_.join();
    }
    void start(std::function<void()> job) override {
        {
            std::lock_guard l(m_);
            job_ = std::move(job), busy_ = true;
        }
        cv_.notify_all();
    }
    bool done() override {
        std::lock_guard l(m_);
        return !busy_;
    }
    void wait() override {
        std::unique_lock l(m_);
        cv_.wait(l, [this] { return !busy_; });
    }

private:
    void loop() {
        std::unique_lock l(m_);
        for (;;) {
            cv_.wait(l, [this] { return busy_ || quit_; });
            if (!busy_)
                return;
            l.unlock();
            job_();
            l.lock();
            busy_ = false;
            cv_.notify_all();
        }
    }
    std::mutex m_;
    std::condition_variable cv_;
    std::function<void()> job_;
    bool busy_ = false, quit_ = false;
    std::thread thread_{[this] { loop(); }}; // last: the others are there when it begins
};

} // namespace t4r
