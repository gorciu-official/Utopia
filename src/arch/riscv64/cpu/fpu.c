#include <types.h>
#include <arch/common.h>

size_t arch_fpu_state_size(void) {
    return 0;
}

void arch_fpu_init_state(void* state) {
    (void)state;
}

void arch_fpu_save(void* state) {
    (void)state;
}

void arch_fpu_restore(const void* state) {
    (void)state;
}

bool arch_fpu_state_valid(const void* state) {
    (void)state;
    return true;
}
