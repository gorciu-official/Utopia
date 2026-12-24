#include <types.h>
#include <arch/aarch64/context.h>
#include <mm/pmm.h>

static uintptr_t kernel_stack_tops[CPU_ARCH_MAX_CPUS];

void arch_set_kernel_stack(uint32_t cpu_id, uintptr_t stack_top) {
    kernel_stack_tops[cpu_id] = stack_top;
}

registers_t* arch_place_resume_frame(const registers_t* saved) {
    bool to_user = (saved->spsr_el1 & AARCH64_SPSR_MODE_MASK) == AARCH64_SPSR_EL0T;
    uintptr_t top = to_user ? kernel_stack_tops[current_processor_id()] : saved->sp;

    registers_t* frame = (registers_t*)(top - sizeof(registers_t));
    memcpy(frame, saved, sizeof(registers_t));
    return frame;
}
