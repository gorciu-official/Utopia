#include <types.h>
#include <arch/memory.h>

// a quite clankered VMM backend implementation for aarch64

#define PTE_VALID         (1ULL << 0)
#define PTE_TYPE_BLOCK    (0ULL << 1)
#define PTE_TYPE_PAGE     (1ULL << 1)
#define PTE_TABLE         (3ULL << 0)

#define ATTR_NORMAL_IDX   0ULL
#define ATTR_DEVICE_IDX   1ULL
#define ATTR_MMIO_IDX     2ULL
#define PTE_ATTR_SHIFT    2
#define PTE_ATTR_MASK     (7ULL << PTE_ATTR_SHIFT)

#define PTE_AP_RW_EL1     (0ULL << 6)
#define PTE_AP_RW_ALL     (1ULL << 6)
#define PTE_AP_RO_EL1     (2ULL << 6)
#define PTE_AP_RO_ALL     (3ULL << 6)
#define PTE_AP_MASK       (3ULL << 6)

#define PTE_SH_NON_SHARE  (0ULL << 8)
#define PTE_SH_INNER      (3ULL << 8)
#define PTE_SH_MASK       (3ULL << 8)

#define PTE_AF            (1ULL << 10)
#define PTE_NG            (1ULL << 11)

#define PTE_PXN           (1ULL << 53)
#define PTE_UXN           (1ULL << 54)

#define PTE_ADDR_MASK     0x0000FFFFFFFFF000ULL
#define TLBI_VA_MASK      0x00000FFFFFFFFFFFULL

static inline uint64_t arm64_phys_to_oa(uint64_t phys) {
    return phys & PTE_ADDR_MASK;
}

static inline uint64_t arm64_oa_to_phys(pte_t pte) {
    return pte & PTE_ADDR_MASK;
}

static uint64_t arm64_build_common_attrs(vm_flags_t flags, bool is_page) {
    uint64_t attrs = PTE_VALID | PTE_AF;
    attrs |= is_page ? PTE_TYPE_PAGE : PTE_TYPE_BLOCK;

    bool is_device = (flags & VMF_DEVICE) != 0;
    bool is_mmio = (flags & VMF_MMIO) != 0;
    uint64_t mair_idx = is_mmio ? ATTR_MMIO_IDX : (is_device ? ATTR_DEVICE_IDX : ATTR_NORMAL_IDX);
    attrs |= (mair_idx << PTE_ATTR_SHIFT);

    attrs |= is_device ? PTE_SH_NON_SHARE : PTE_SH_INNER;

    bool writable = (flags & VMF_WRITE) != 0;
    bool user     = (flags & VMF_USER)  != 0;
    if (user) {
        attrs |= writable ? PTE_AP_RW_ALL : PTE_AP_RO_ALL;
    } else {
        attrs |= writable ? PTE_AP_RW_EL1 : PTE_AP_RO_EL1;
    }

    if (!(flags & VMF_GLOBAL)) {
        attrs |= PTE_NG;
    }

    bool exec = (flags & VMF_EXEC) != 0;
    if (!exec || is_device) {
        attrs |= PTE_UXN | PTE_PXN;
    } else {
        attrs |= user ? PTE_PXN : PTE_UXN;
    }

    return attrs;
}

pte_t arch_pte_table(uint64_t child_phys) {
    return arm64_phys_to_oa(child_phys) | PTE_TABLE;
}

pte_t arch_pte_leaf(uint64_t phys, vm_flags_t flags, bool huge) {
    bool is_page = !huge;
    return arm64_phys_to_oa(phys) | arm64_build_common_attrs(flags, is_page);
}

pte_t arch_pte_with_flags(pte_t existing, vm_flags_t flags) {
    bool is_page = (existing & PTE_TYPE_PAGE) != 0;
    uint64_t preserved_low = existing & ~(PTE_ATTR_MASK | PTE_AP_MASK |
                                          PTE_SH_MASK | PTE_AF |
                                          PTE_NG | PTE_VALID |
                                          PTE_TYPE_PAGE);
    uint64_t preserved_high = existing & ~(PTE_UXN | PTE_PXN);
    uint64_t base = (preserved_low & preserved_high) & ~PTE_ADDR_MASK;
    return arm64_oa_to_phys(existing) | base | arm64_build_common_attrs(flags, is_page);
}

pte_t arch_pte_set_exec(pte_t pte, bool executable) {
    if (executable) {
        pte &= ~(PTE_UXN | PTE_PXN);
    } else {
        pte |= (PTE_UXN | PTE_PXN);
    }
    return pte;
}

pte_t arch_pte_child_leaf(pte_t parent, uint64_t child_phys, int child_level) {
    uint64_t non_addr = parent & ~PTE_ADDR_MASK;
    pte_t pte = arm64_phys_to_oa(child_phys) | non_addr | PTE_VALID | PTE_AF;

    if (child_level == 0) {
        pte |= PTE_TYPE_PAGE;
    }
    return pte;
}

pte_t arch_pte_with_phys(pte_t existing, uint64_t phys) {
    return (existing & ~PTE_ADDR_MASK) | arm64_phys_to_oa(phys);
}

bool arch_pte_present(pte_t pte) {
    return (pte & PTE_VALID) != 0;
}

bool arch_pte_is_leaf(pte_t pte, int level) {
    if (!(pte & PTE_VALID)) {
        return false;
    }
    if (level == 0) {
        return true;
    }
    if (level >= 3) {
        return false;
    }
    return (pte & PTE_TYPE_PAGE) == 0;
}

uint64_t arch_pte_phys(pte_t pte) {
    return arm64_oa_to_phys(pte);
}

bool arch_pte_user(pte_t pte) {
    return ((pte & PTE_AP_MASK) == PTE_AP_RW_ALL) ||
           ((pte & PTE_AP_MASK) == PTE_AP_RO_ALL);
}

bool arch_pte_is_device(pte_t pte) {
    uint64_t idx = (pte & PTE_ATTR_MASK) >> PTE_ATTR_SHIFT;
    return idx == ATTR_DEVICE_IDX || idx == ATTR_MMIO_IDX;
}

bool arch_pte_writable(pte_t pte) {
    uint64_t ap = pte & PTE_AP_MASK;
    return ap == PTE_AP_RW_EL1 || ap == PTE_AP_RW_ALL;
}

void arch_tlb_flush_page(uint64_t virt) {
    uint64_t page_arg = (virt >> 12) & TLBI_VA_MASK;
    __asm__ volatile(
        "dsb ishst\n"
        "tlbi vae1is, %0\n"
        "dsb ish\n"
        "isb\n"
        :
        : "r"(page_arg)
        : "memory"
    );
}

void arch_tlb_flush_range(uint64_t virt_start, uint64_t size) {
    if (size == 0) {
        return;
    }
    if (size > 0x40000) {
        __asm__ volatile(
            "dsb ishst\n"
            "tlbi vmalle1is\n"
            "dsb ish\n"
            "isb\n"
            ::: "memory"
        );
        return;
    }
    for (uint64_t addr = virt_start & ~0xFFFULL; addr < virt_start + size; addr += 0x1000) {
        arch_tlb_flush_page(addr);
    }
}
