// SPDX-License-Identifier: GPL-2.0-or-later
#include "../native/shadps4_vk/include/android_present_worker.h"
#include <atomic>
#include <cassert>
#include <semaphore>

using namespace std::chrono_literals;
struct Job;
using Worker = AndroidFrames::PresentWorker<Job>;

struct Job {
    Worker* owner;
    unsigned sequence;
    bool submit;
    std::binary_semaphore* hold;
};

static std::atomic<unsigned> completed;
static std::atomic<unsigned> active;

static void present(const Job& job) {
    const auto id = job.sequence;
    assert(active.fetch_add(1) == 0);
    assert(completed.load() == id);
    if (job.submit) job.owner->Submitted();
    if (job.hold) job.hold->acquire();
    assert(id == job.sequence);
    ++completed;
    assert(active.fetch_sub(1) == 1);
}

int main() {
    {
        Worker worker(present);
        std::binary_semaphore release(0);
        // The producer can run before presentation finishes, but it cannot
        // reuse a frame or destroy a surface while that frame is outstanding.
        worker.Submit({&worker, 0, true, &release});
        assert(completed.load() == 0);
        assert(!worker.DrainUntil(std::chrono::steady_clock::now() + 1ms));
        release.release();
        worker.Drain();
        assert(completed.load() == 1);
        assert(worker.DrainUntil(std::chrono::steady_clock::now()));
        // A skipped frame never calls Submitted; the producer still wakes.
        worker.Submit({&worker, 1, false, nullptr});
        assert(completed.load() == 2);
        for (unsigned i = 2; i < 10002; ++i) {
            worker.Submit({&worker, i, i % 7 != 0, nullptr});
        }
    }
    assert(active.load() == 0 && completed.load() == 10002);
}
