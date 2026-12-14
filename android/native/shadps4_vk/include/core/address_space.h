// Android adaptation: AddressSpace over the 8 GiB guest arena (host = base + vaddr).
#pragma once
#include <boost/icl/interval_set.hpp>
#include <sys/mman.h>

#include "common/enum.h"
#include "common/types.h"

namespace Core {
enum class MemoryPermission : u32 {
    None = 0,
    Read = 1 << 0,
    Write = 1 << 1,
    ReadWrite = Read | Write,
    Execute = 1 << 2,
    ReadWriteExecute = Read | Write | Execute,
};
DECLARE_ENUM_FLAG_OPERATORS(MemoryPermission)

class AddressSpace {
public:
    // No-op on Android for M1: the arena is fully writable and page tracking is not yet
    // enabled (conservative flush strategy; mprotect + SIGSEGV tracking lands after first
    // frame, see docs/12).
    void Protect(VAddr virtual_addr, u64 size, MemoryPermission perms) {
        (void)virtual_addr; (void)size; (void)perms;
    }
    boost::icl::interval_set<VAddr> GetUsableRegions() {
        boost::icl::interval_set<VAddr> result;
        // The bounded arena is 8 GiB (ps4_memory_layout.h PS4_GUEST_ARENA_SIZE) and
        // the PRTA window sits at 4-8 GiB — advertise the whole arena, not 4 GiB.
        result.insert(boost::icl::interval<VAddr>::closed(0, 0x2'0000'0000ULL - 1));
        return result;
    }
    VAddr SystemReservedVirtualBase() const { return 0x7'0000'0000ULL; }
    u64 SystemReservedVirtualSize() const { return 0x1'0000'0000ULL; }
};
} // namespace Core
