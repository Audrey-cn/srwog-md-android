// SPDX-License-Identifier: GPL-2.0-or-later
#include "../native/shadps4_vk/include/android_frame_history.h"
#include <cassert>

int main() {
    AndroidFrames::Window w;
    uint64_t now = 1;
    assert(!w.Add(now, 100, 100, 100, 100, true));
    for (unsigned i = 0; i < 120; ++i) {
        now += i % 20 == 0 ? 50000000 : 16666667;
        assert(w.Add(now, 1, 2, 3, 4, i % 2, 2, 1) == (i == 119));
    }
    assert(w.P95() == 16666667);
    assert(w.draws == 60 && w.elapsed == now - 1);
    assert(w.acquire == 120 && w.compose == 240 && w.submit == 360 && w.present == 480);
    assert(w.gpu_wait == 240 && w.queue_lock == 120);
    assert(w.present - w.gpu_wait - w.queue_lock == 120);
    w.Next();
    assert(!w.gpu_wait && !w.queue_lock);
    assert(w.frames == 0 && w.draws == 0 && w.elapsed == 0 && w.previous == now);
    assert(!w.Add(now += 10000000, 0, 0, 0, 0, false));
    assert(w.frames == 1 && w.elapsed == 10000000);
    assert(!w.Add(now += 3000000000ULL, 0, 0, 0, 0, false));
    assert(w.frames == 0 && w.elapsed == 0);
    assert(!w.Add(now - 1, 0, 0, 0, 0, false));
    assert(w.frames == 0);
}
