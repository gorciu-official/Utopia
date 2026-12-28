#pragma once

#include <types.h>
#include <constants.h>

typedef struct registers registers_t;

// --- max number of CPUs that the architecture can support. used in some static structures
//       so shouldn't really be too large
#define CPU_ARCH_MAX_CPUS 256

// --- other constants
#define ARCH_FPU_STATE_ALIGN 64
#define RISCV64_SSTATUS_SIE 2
#define AARCH64_DAIF_IRQ_MASKED (1 << 7)

// --- common functions each architecture must implement. those may be stubs if an architecture
//       does not need to perform any initialization steps at a given point in system
//       initialization

// a) init
extern void arch_early_init(void);
extern void arch_general_init(void);
extern void arch_late_init(void);
extern void arch_ap_init(void);
extern void arch_boot_aps(void);
extern void arch_incredibly_early_setup(void);

// b) backtrace print
extern void arch_print_backtrace(registers_t* regs);
extern void arch_fb_backtrace(registers_t *regs);

// c) serial driver hooks
int arch_init_serial();
void arch_serial_putchar(char c);

// d) stack
void arch_set_kernel_stack(uint32_t cpu_id, uintptr_t stack_top);

// e) fpu hooks
size_t arch_fpu_state_size(void);
void arch_fpu_init_state(void* state);
void arch_fpu_save(void* state);
void arch_fpu_restore(const void* state);
bool arch_fpu_state_valid(const void* state);

// f) power management
extern void arch_pm_do_reboot(void);
extern int arch_pm_do_shutdown(void);

// --- architecture specific implementation of inline functions

#if ARCHITECTURE == ARCHITECTURE_CODE_RISCV64

#include <arch/riscv64/registers.h>

// common per-processor structure
typedef struct {
    uint64_t id;
    uint64_t kernel_stack_top;
    uint64_t scratch_sp;
    uint64_t default_stack_top;
} cpu_t;

static inline uint32_t current_processor_id(void) {
    cpu_t* cpu;
    asm volatile("mv %0, tp" : "=r"(cpu));
    return cpu->id;
}

static inline uintptr_t read_pf_addr(void) {
    return 0;
}

#elif ARCHITECTURE == ARCHITECTURE_CODE_x86_64

#include <arch/x86_64/registers.h>

static inline uint32_t current_processor_id(void) {
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile ("cpuid"
        : "=a" (eax), "=b" (ebx), "=c" (ecx), "=d" (edx)
        : "0" (1));
    return (ebx >> 24);
}

static inline uintptr_t read_pf_addr(void) {
    uintptr_t value;
    __asm__ volatile ("mov %%cr2, %0" : "=r"(value));
    return value;
}

#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64

#include <arch/aarch64/registers.h>

static inline int current_processor_id() {
    return 0;
}

#endif

// --- random

static inline void arch_cpu_relax(void) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64 || ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    __asm__ volatile("pause" ::: "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    __asm__ volatile("yield" ::: "memory");
#endif
}

static inline void arch_wfi() {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    __asm__ volatile("hlt" ::: "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64 || ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    __asm__ volatile("wfi" ::: "memory");
#endif
}

static inline void arch_cli() {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    __asm__ volatile("cli" ::: "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    __asm__ volatile("csrci sstatus, %0" :: "i"(RISCV64_SSTATUS_SIE) : "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    __asm__ volatile("msr daifset, #2" ::: "memory");
#endif
}

static inline void arch_set_page_table_root(uint64_t val) {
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
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    __asm__ volatile(
        "dsb ishst\n"
        "msr ttbr0_el1, %0\n"
        "isb\n"
        "tlbi vmalle1\n"
        "dsb nsh\n"
        "ic iallu\n"
        "dsb nsh\n"
        "isb\n"
        :: "r"(val) : "memory"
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
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
#define arch_invi(int_no) \
    __asm__ volatile("svc #0" ::: "memory")
#endif

// --- userspace thread pointer

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
#include <arch/x86_64/msr.h>
#endif

static inline uint64_t arch_read_thread_pointer(void) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    return read_msr(IA32_FS_BASE);
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    uint64_t value;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(value));
    return value;
#else
    return 0;
#endif
}

static inline void arch_write_thread_pointer(uint64_t value) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    write_msr(IA32_FS_BASE, value);
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    __asm__ volatile("msr tpidr_el0, %0" :: "r"(value));
#else
    (void)value;
#endif
}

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
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    uint64_t flags;
    __asm__ volatile("mrs %0, daif; msr daifset, #2" : "=r"(flags) :: "memory");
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
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    if (!(flags & AARCH64_DAIF_IRQ_MASKED)) {
        __asm__ volatile("msr daifclr, #2" ::: "memory");
    }
#endif
}
