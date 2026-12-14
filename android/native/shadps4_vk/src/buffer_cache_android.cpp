// M2d Android work copy helper for BufferCache (upstream SRWOGMDRecomp stays read-only —
// AGENTS.md §1/§1.6). Implements the MarkCpuModified() declared by the shadow header
// include/video_core/buffer_cache/buffer_cache.h.
//
// Why it exists (root cause of the first-scenario-map 3D vertex explosion, 2026-12-14):
//   Upstream shadPS4 detects CPU writes to guest buffers through write-fault page tracking
//   ("A guest write sets its bit in the fault handler before the store",
//   buffer_cache/memory_tracker.h:105). On Android that mechanism is dormant:
//   AddressSpace::Protect is a no-op (docs/13 #12), so the CPU-modified bits are only ever
//   set once by RegionManager's cpu.Fill() at region creation (region_manager.h:33).
//   After the first upload clears them, later CPU writes (the game loading a new scene's
//   geometry into an already-used guest range) are never noticed, SynchronizeMemory's
//   ForEachUploadRange yields nothing, and the GPU keeps drawing the previous contents —
//   the dark-green streaking triangles seen at map entry.
//   ps4_gnm_notify_cpu_write (m1c_host.cpp:323) only covers libSceVideodec/libSceFont/
//   sceKernelMtypeprotect, not the game's own vertex writes.
//
// Fix pattern is the one already used for textures on Android (texture_cache_android.cpp:1377
// "On Android (no mprotect write-watch), record the XXH3 baseline"): hash the guest range and
// mark it CPU-modified when the hash changes. This file only provides the explicit set-bit
// primitive; the hashing lives in the draw path (vk_rasterizer_android.cpp).
//
// MarkCpuModified is deliberately narrower than InvalidateMemory: it does NOT flush
// GPU-modified data back to guest memory, so it is safe and cheap to call from the draw
// path for read-only vertex streams.

#include "video_core/buffer_cache/buffer_cache.h"
#include "video_core/buffer_cache/memory_tracker.h"

namespace VideoCore {

void BufferCache::MarkCpuModified(VAddr device_addr, u64 size) {
    if (!memory_tracker || size == 0) {
        return;
    }
    memory_tracker->MarkRegionAsCpuModified(device_addr, size);
}

} // namespace VideoCore
