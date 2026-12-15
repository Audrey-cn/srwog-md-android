// Core::MemoryManager static backing (see include/core/memory.h).
#include <atomic>
#include "core/memory.h"

namespace Core {
std::atomic<u64> MemoryManager::guest_base_{0};
std::atomic<u64> MemoryManager::guest_size_{0};
} // namespace Core
