#include <types.h>
#include <mm/pmm.h>
#include <mm/vmm.h>

#define PLIC_PHYS          0x0c000000ULL
#define PLIC_ENABLE_BASE   0x2000ULL
#define PLIC_CONTEXT_BASE  0x200000ULL
#define UART_IRQ           10

extern uint64_t boot_bsp_hartid;

static uintptr_t plic_base;
static uint32_t  plic_context;
static bool      plic_ready;

#define PLIC_PRIORITY   (plic_base + UART_IRQ * 4)
#define PLIC_ENABLE     (plic_base + PLIC_ENABLE_BASE + plic_context * 0x80)
#define PLIC_THRESHOLD  (plic_base + PLIC_CONTEXT_BASE + plic_context * 0x1000)
#define PLIC_CLAIM      (PLIC_THRESHOLD + 4)

void plic_init(void) {
    if (!plic_ready) {
        plic_context = (uint32_t)(2 * boot_bsp_hartid + 1);

        uint64_t size = PLIC_CONTEXT_BASE + ((uint64_t)plic_context + 1) * 0x1000;
        plic_base = (uintptr_t)map_device_range(PLIC_PHYS, size);
        if (!plic_base) return;

        volatile uint32_t* priority = (volatile uint32_t*)PLIC_PRIORITY;
        volatile uint32_t* enable = (volatile uint32_t*)PLIC_ENABLE;
        volatile uint32_t* threshold = (volatile uint32_t*)PLIC_THRESHOLD;

        *priority = 1;
        *enable |= (1u << UART_IRQ);
        *threshold = 0;

        __atomic_store_n(&plic_ready, true, __ATOMIC_RELEASE);
    }

    asm volatile("csrs sie, %0" :: "r"(1UL << 9) : "memory");
}

uint32_t plic_claim(void) {
    return *(volatile uint32_t*)PLIC_CLAIM;
}

void plic_complete(uint32_t irq) {
    *(volatile uint32_t*)PLIC_CLAIM = irq;
}
