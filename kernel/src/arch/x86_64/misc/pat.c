#include <arch/x86_64/common.h>
#include <arch/x86_64/msr.h>

#define IA32_PAT 0x277

#define PAT_UNCACHEABLE     0x00ULL
#define PAT_WRITE_COMBINING 0x01ULL
#define PAT_WRITE_THROUGH   0x04ULL
#define PAT_WRITE_PROTECTED 0x05ULL
#define PAT_WRITE_BACK      0x06ULL
#define PAT_UNCACHED        0x07ULL

#define PAT_ENTRY(index, type) ((type) << ((index) * 8))

#define PAT_LAYOUT                        \
    (PAT_ENTRY(0, PAT_WRITE_BACK)       | \
     PAT_ENTRY(1, PAT_WRITE_THROUGH)    | \
     PAT_ENTRY(2, PAT_UNCACHED)         | \
     PAT_ENTRY(3, PAT_UNCACHEABLE)      | \
     PAT_ENTRY(4, PAT_WRITE_PROTECTED)  | \
     PAT_ENTRY(5, PAT_WRITE_COMBINING)  | \
     PAT_ENTRY(6, PAT_UNCACHED)         | \
     PAT_ENTRY(7, PAT_UNCACHEABLE))

void arch_x86_64_setup_pat(void) {
    write_msr(IA32_PAT, PAT_LAYOUT);
}
