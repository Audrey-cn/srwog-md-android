// SPDX-License-Identifier: GPL-2.0-or-later
// Host test: c++ -std=c++17 -pthread android/native/tests/presented_touch_viewport.cpp -o /tmp/presented-touch-test
#include "../shadps4_vk/include/ps4rt_display_scale.h"

#include <cassert>
#include <cmath>
#include <limits>
#include <thread>

using namespace Ps4RtGraphics;

int main() {
    const PresentedTouchViewport fit{300, 0, 2100, 1080, 2400, 1080};
    const PresentedTouchViewport crop{200, 45, 2200, 1035, 2400, 1080};
    float gx = -1, gy = -1;
    assert(fit.Unproject(.5f, .5f, 2400, 1080, gx, gy) && gx == .5f && gy == .5f);
    assert(!fit.Unproject(.05f, .5f, 2400, 1080, gx, gy));
    assert(!crop.Unproject(.2f, .01f, 2400, 1080, gx, gy));
    assert(!fit.Unproject(.5f, .5f, 2399, 1080, gx, gy));
    assert(!fit.Unproject(std::numeric_limits<float>::quiet_NaN(), .5f, 2400, 1080, gx, gy));
    assert(fit.Unproject(.125f, 0.f, 2400, 1080, gx, gy) && gx == 0.f && gy == 0.f);
    assert(!fit.Unproject(.875f, .5f, 2400, 1080, gx, gy));

    PublishPresentedTouchViewport(fit);
    const auto first = ReadPresentedTouchViewport();
    PublishPresentedTouchViewport(fit);
    assert(ReadPresentedTouchViewport().revision == first.revision);
    InvalidatePresentedTouchViewport();
    const auto invalidated = ReadPresentedTouchViewport();
    assert(!invalidated.viewport.Valid() && invalidated.revision != first.revision);
    PublishPresentedTouchViewport(crop);
    assert(ReadPresentedTouchViewport().revision != invalidated.revision);
    std::thread writer([&] {
        for (int i = 0; i < 2000; ++i) PublishPresentedTouchViewport(i % 2 ? fit : crop);
    });
    for (int i = 0; i < 2000; ++i) {
        auto snapshot = ReadPresentedTouchViewport();
        assert(snapshot.viewport == fit || snapshot.viewport == crop);
    }
    writer.join();
}
