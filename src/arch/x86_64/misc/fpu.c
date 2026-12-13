#include <types.h>
#include <arch/common.h>
#include <arch/x86_64/common.h>
#include <mm/pmm.h>

#define CR4_OSXSAVE        (1UL << 18)
#define FXSAVE_AREA_SIZE   512
#define FCW_DEFAULT        0x037F
#define MXCSR_DEFAULT      0x1F80
#define MXCSR_OFFSET       24

static bool xsave_enabled(void) {
    return arch_x86_64_read_cr4() & CR4_OSXSAVE;
}

static size_t xsave_area_size(void) {
    unsigned int eax, ebx, ecx, edx;
    __cpuid_count(0xD, 0, &eax, &ebx, &ecx, &edx);
    return ebx;
}

size_t arch_fpu_state_size(void) {
    if (!xsave_enabled()) return FXSAVE_AREA_SIZE;
    return xsave_area_size();
}

void arch_fpu_init_state(void* state) {
    memset(state, 0, arch_fpu_state_size());
    *(uint16_t*)state = FCW_DEFAULT;
    *(uint32_t*)((uint8_t*)state + MXCSR_OFFSET) = MXCSR_DEFAULT;
}

void arch_fpu_save(void* state) {
    if (xsave_enabled())
        __asm__ volatile("xsave64 (%0)" :: "r"(state), "a"(~0U), "d"(~0U) : "memory");
    else
        __asm__ volatile("fxsave64 (%0)" :: "r"(state) : "memory");
}

#define XSAVE_HEADER_OFFSET 512
#define XSAVE_HEADER_SIZE   64
#define MXCSR_RESERVED      0xFFFF0000U

static uint64_t read_xcr0(void) {
    uint32_t lo, hi;
    __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
    return ((uint64_t)hi << 32) | lo;
}

static bool xsave_header_valid(const uint8_t* state) {
    const uint64_t* header = (const uint64_t*)(state + XSAVE_HEADER_OFFSET);

    if (header[0] & ~read_xcr0()) return false;
    for (size_t i = 1; i < XSAVE_HEADER_SIZE / sizeof(uint64_t); i++)
        if (header[i]) return false;
    return true;
}

bool arch_fpu_state_valid(const void* state) {
    const uint8_t* bytes = state;

    if (*(const uint32_t*)(bytes + MXCSR_OFFSET) & MXCSR_RESERVED) return false;
    return !xsave_enabled() || xsave_header_valid(bytes);
}

void arch_fpu_restore(const void* state) {
    if (xsave_enabled())
        __asm__ volatile("xrstor64 (%0)" :: "r"(state), "a"(~0U), "d"(~0U) : "memory");
    else
        __asm__ volatile("fxrstor64 (%0)" :: "r"(state) : "memory");
}
