#pragma once

#include <types.h>
#include <constants.h>

#define CPU_ARCH_MAX_CPUS 256

#define RISCV64_SSTATUS_SIE 2

extern void arch_early_init(void);
extern void arch_general_init(void);
extern void arch_late_init(void);
extern void arch_ap_init(void);
extern void arch_boot_aps(void);

#if ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
typedef struct {
    uint64_t id;
    uint64_t kernel_stack_top;
    uint64_t scratch_sp;
    uint64_t default_stack_top;
} cpu_t;
#endif

static inline uint32_t current_processor_id(void) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile ("cpuid"
        : "=a" (eax), "=b" (ebx), "=c" (ecx), "=d" (edx)
        : "0" (1));
    return (ebx >> 24);
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    cpu_t* cpu;
    asm volatile("mv %0, tp" : "=r"(cpu));
    return cpu->id;
#endif
}

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
#include <arch/x86_64/registers.h>
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
#include <arch/riscv64/registers.h>
#endif

extern void arch_print_backtrace(registers_t* regs);
extern void arch_fb_backtrace(registers_t *regs);

static inline uintptr_t read_pf_addr(void) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    uintptr_t value;
    __asm__ volatile ("mov %%cr2, %0" : "=r"(value));
    return value;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    return 0;
#endif
}

static inline void arch_wfi() {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    __asm__ volatile("hlt" ::: "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    __asm__ volatile("wfi" ::: "memory");
#endif
}

static inline void arch_cli() {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    __asm__ volatile("cli" ::: "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    __asm__ volatile("csrci sstatus, %0" :: "i"(RISCV64_SSTATUS_SIE) : "memory");
#endif
}

static inline void write_cr3(uint64_t val) {
    (void)val;
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    __asm__ volatile("mov %0, %%cr3" :: "r"(val) : "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    uint64_t satp = (9ULL << 60) | (val >> 12);
    __asm__ volatile(
        "csrw satp, %0\n"
        "sfence.vma\n"
        :: "r"(satp) : "memory"
    );
#endif
}

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
#define arch_invi(int_no) \
    __asm__ volatile("int %0" :: "i"(int_no) : "memory")
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
// TODO: this is a bad idea but I don't have any better
#define arch_invi(int_no) \
    __asm__ volatile("wfi" ::: "memory")
#endif

static inline uint64_t arch_save_interrupts(void) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    uint64_t flags;
    __asm__ volatile("pushfq; pop %0" : "=r"(flags) :: "memory");
    __asm__ volatile("cli" ::: "memory");
    return flags;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    uint64_t flags;
    __asm__ volatile("csrrci %0, sstatus, %1"
        : "=r"(flags) : "i"(RISCV64_SSTATUS_SIE) : "memory");
    return flags;
#else
    return 0;
#endif
}

static inline void arch_restore_interrupts(uint64_t flags) {
    (void)flags;
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    if (flags & (1 << 9)) {
        __asm__ volatile("sti" ::: "memory");
    }
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    if (flags & RISCV64_SSTATUS_SIE) {
        __asm__ volatile("csrsi sstatus, %0" :: "i"(RISCV64_SSTATUS_SIE) : "memory");
    }
#endif
}

void arch_set_kernel_stack(uint32_t cpu_id, uintptr_t stack_top);

#define ARCH_FPU_STATE_ALIGN 64

size_t arch_fpu_state_size(void);
void arch_fpu_init_state(void* state);
void arch_fpu_save(void* state);
void arch_fpu_restore(const void* state);
bool arch_fpu_state_valid(const void* state);

int arch_init_serial();
void arch_serial_putchar(char c);
