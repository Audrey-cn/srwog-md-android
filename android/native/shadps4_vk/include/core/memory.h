// Android adaptation of ps4rt/shadPS4 Core::MemoryManager (AGENTS.md §1.6, supervisor red line).
// Guest virtual addresses are NOT host addresses: everything goes through
// host = g_guest_base + vaddr, where g_guest_base is ps4_m0's arena (GuestContext::mem_base).
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "common/enum.h"
#include "common/singleton.h"
#include "common/types.h"
#include "core/address_space.h"

namespace Vulkan { class Rasterizer; }

namespace Core {
class MemoryManager {
public:
    void SetRasterizer(Vulkan::Rasterizer* rasterizer_) { rasterizer = rasterizer_; }
    AddressSpace& GetAddressSpace() { return impl; }
    bool IsValidGpuMapping(VAddr virtual_addr, u64 size) {
        const u64 base = GuestBase();
        // The PS4 GPU can address 40 bits; our arena is 8 GiB (and any vaddr must be inside it).
        if (base == 0) return false;
        if (virtual_addr >= GuestSize()) return false;
        return size <= GuestSize() - virtual_addr && virtual_addr + size < 0x100'0000'0000ULL;
    }
    u64 ClampRangeSize(VAddr virtual_addr, u64 size) {
        if (GuestBase() == 0 || virtual_addr >= GuestSize()) return 0;
        const u64 room = GuestSize() - virtual_addr;
        return size < room ? size : room;
    }
    // Copies a range of guest memory page by page (tolerating unmapped tail pages).
    void CopySparseMemory(VAddr source, u8* dest, u64 size) {
        const u64 clamped = ClampRangeSize(source, size);
        if (clamped == 0) { std::memset(dest, 0, size); return; }
        std::memcpy(dest, HostPtr(source), clamped);
        if (clamped < size) std::memset(dest + clamped, 0, size - clamped);
    }
    bool TryWriteBacking(void* address, const void* data, u64 size) {
        const u64 vaddr = reinterpret_cast<uintptr_t>(address);
        if (!IsValidGpuMapping(vaddr, size)) return false;
        std::memcpy(HostPtr(vaddr), data, size);
        return true;
    }
    void InvalidateMemory(VAddr address, u64 size) {
        // M1 first frame: the runtime writes fences/inline data directly at base+vaddr, and the
        // video core re-reads them on draw; no CPU-side cache to invalidate yet.
        (void)address; (void)size; invalidates_.fetch_add(1, std::memory_order_relaxed);
    }
    Vulkan::Rasterizer* GetRasterizer() const { return rasterizer; }

    static u64 GuestBase() { return guest_base_.load(std::memory_order_acquire); }
    static u64 GuestSize() { return guest_size_.load(std::memory_order_acquire); }
    static void SetGuestArena(u64 base, u64 size) {
        guest_base_.store(base, std::memory_order_release);
        guest_size_.store(size, std::memory_order_release);
    }
    static u8* HostPtr(VAddr vaddr) { return reinterpret_cast<u8*>(GuestBase() + vaddr); }

private:
    static std::atomic<u64> guest_base_;
    static std::atomic<u64> guest_size_;
    std::atomic<u64> invalidates_{0};
    AddressSpace impl;
    Vulkan::Rasterizer* rasterizer{};
};
using Memory = Common::Singleton<MemoryManager>;
} // namespace Core
