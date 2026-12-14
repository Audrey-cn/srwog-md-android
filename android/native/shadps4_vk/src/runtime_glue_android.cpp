// Symbols referenced by ps4rt_toggles.h that the Windows-only shim runtime used to provide.
#include <cstdint>
#include <setjmp.h>

extern "C" __thread sigjmp_buf* runtime_fault_recover = nullptr;
extern "C" std::uint64_t runtime_disabled_optimizations = 0;

extern "C" __attribute__((returns_twice)) int ps4rt_setjmp(sigjmp_buf buffer) {
    return sigsetjmp(buffer, 0);
}
