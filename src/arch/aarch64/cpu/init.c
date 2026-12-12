#include <types.h>
#include <lib/screen.h>
#include <arch/common.h>
#include <drivers/clock.h>
#include <lib/extensions.h>
#include <kernel/panic.h>

uint8_t ap_alive_table[1];

clock_device_t* arch_clock_devices_list[] = {};

size_t arch_clock_devices_count = countof(arch_clock_devices_list);

void arch_early_init() {
}

void arch_general_init() {
    panic("siema", NULL);
}

void arch_late_init() {

}

void arch_boot_aps() {

}

void arch_print_backtrace(registers_t* regs) {
    (void) regs;
}

void arch_set_kernel_stack(uint32_t cpu_id, uintptr_t stack_top) {
    (void)cpu_id; (void)stack_top;
}

void arch_ap_init() {
    clock_init_cpu();
}

int arch_init_serial() {
    return 0;
}

void arch_serial_putchar(char c) {
    (void)c;
}
