// Android: Ps4RtCopy with a single inline worker (AGENTS.md §1.6 / 总工程师 Phase 1④:
// "先单线程 inline 跑通，后续再并行").
// ParallelFor/Async run on the calling thread; Enabled() is false so callers keep the
// inline path; QueueCopy executes immediately (upstream's512 KiB batching only
// amortises wakeups — meaningless with zero worker threads).
// The full thread pool lives in shim/ps4rt_copy.cpp (portable, std::thread) and can be
// swapped in later by replacing this file in COMMON_SOURCES.
// AfterCopies runs the callback immediately: every prior Async()/QueueCopy has already
// completed on this thread, which satisfies upstream's "once every task has finished"
// contract (shim/ps4rt_copy.h:40-43).
// TODO(evidence): M1d — if copy-thread throughput becomes the bottleneck on K90,
// switch to shim/ps4rt_copy.cpp and re-measure.
#include "ps4rt_copy.h"

#include <cstddef>
#include <functional>

namespace Ps4RtCopy {

void ParallelFor(std::size_t count, const std::function<void(std::size_t)>& task) {
    for (std::size_t i = 0; i < count; i++) task(i);
}

bool Enabled() { return false; }

void Async(std::function<void()> task) {
    if (task) task();
}

void QueueCopy(const Item& item) {
    if (item.run) item.run(item);
}

void FlushBatch() {
    // Nothing is batched — QueueCopy already ran inline.
}

void WaitAsync() {
    // Everything so far ran inline on this thread; nothing pending.
}

void AfterCopies(std::function<void()> callback) {
    if (callback) callback();
}

} // namespace Ps4RtCopy
