// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace AndroidFrames {

// One producer, one outstanding frame. The producer owns frame preparation
// and resource lifetime. It can resume guest work after the queue submit,
// but must drain before reusing the presenter or tearing down its surface.
template <typename Job>
class PresentWorker {
public:
    using Handler = void (*)(const Job&);
    explicit PresentWorker(Handler run) : handler(run), thread([this] { Loop(); }) {}
    ~PresentWorker() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        changed.notify_all();
        thread.join();
    }

    void Submit(const Job& next) {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return !busy; });
        pending = next;
        submitted = false;
        busy = true;
        changed.notify_all();
        // An abandoned frame (resize, unavailable surface) has no submit.
        changed.wait(lock, [&] { return submitted || !busy; });
    }

    void Submitted() {
        std::lock_guard lock(mutex);
        submitted = true;
        changed.notify_all();
    }

    void Drain() {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return !busy; });
    }

    bool DrainUntil(std::chrono::steady_clock::time_point deadline) {
        std::unique_lock lock(mutex);
        return changed.wait_until(lock, deadline, [&] { return !busy; });
    }

private:
    void Loop() {
        std::unique_lock lock(mutex);
        while (true) {
            changed.wait(lock, [&] { return busy || stopping; });
            if (!busy) return;
            lock.unlock();
            handler(pending);
            lock.lock();
            busy = false;
            changed.notify_all();
        }
    }

    Handler handler;
    std::mutex mutex;
    std::condition_variable changed;
    Job pending{};
    bool stopping{}, busy{}, submitted{};
    std::thread thread;
};
} // namespace AndroidFrames
