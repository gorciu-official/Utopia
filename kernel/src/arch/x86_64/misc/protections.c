#include <arch/x86_64/common.h>
#include <lib/screen.h>

#define CPUID_7_UMIP (1 << 9)
#define CPUID_7_SMEP (1 << 7)

#define CPU_CR4_UMIP (1UL << 11)
#define CPU_CR4_SMEP (1UL << 20)

#define CPUID_HAS_X(bit, reg) \
    ({ \
        unsigned int a, b, c, d; \
        (void)__cpuid_count(7,0, &a, &b, &c, &d); \
        (bit & reg); \
    })

#define SET_CR4(bit) \
    do { \
        unsigned long cr4 = arch_x86_64_read_cr4(); \
        cr4 |= (bit); \
        arch_x86_64_write_cr4(cr4); \
    } while (0)

#define ON_OFF_STR(b) \
    ((b) ? "on" : "off")

void arch_x86_64_enable_protections(void) {
    bool umip_supported = CPUID_HAS_X(c, CPUID_7_UMIP);
    bool smep_supported = CPUID_HAS_X(b, CPUID_7_SMEP);

    if (umip_supported) SET_CR4(CPU_CR4_UMIP);
    if (smep_supported) SET_CR4(CPU_CR4_SMEP);

    printk(
        KMT_DEBUG, "CPU", "Hardware protections status update: for CPU %d: umip=%s smep=%s",
        current_processor_id(), ON_OFF_STR(umip_supported), ON_OFF_STR(smep_supported)
    );
}
