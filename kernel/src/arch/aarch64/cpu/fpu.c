#include <types.h>
#include <arch/common.h>
#include <arch/aarch64/fpu.h>
#include <mm/pmm.h>

size_t arch_fpu_state_size(void) {
    return sizeof(aarch64_fpu_state_t);
}

void arch_fpu_init_state(void* state) {
    memset(state, 0, sizeof(aarch64_fpu_state_t));
}

bool arch_fpu_state_valid(const void* state) {
    (void)state;
    return true;
}
