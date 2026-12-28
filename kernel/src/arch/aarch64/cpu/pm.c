#include <types.h>
#include <kernel/panic.h>

#define PSCI_SYSTEM_OFF   0x84000008U
#define PSCI_SYSTEM_RESET 0x84000009U

static void psci_call(uint32_t function) {
    register uint64_t x0 asm("x0") = function;

    asm volatile("hvc #0" : "+r"(x0) :: "x1", "x2", "x3", "memory");
}

void arch_pm_do_reboot(void) {
    psci_call(PSCI_SYSTEM_RESET);

    panic("Unsuccessful system reboot attempt", NULL);
}

int arch_pm_do_shutdown(void) {
    psci_call(PSCI_SYSTEM_OFF);

    panic("Unsuccessful system shutdown attempt", NULL);
    return -1;
}
