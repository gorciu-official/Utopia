#pragma once

#include <types.h>
#include <drivers/clock.h>
#include <arch/x86_64/registers.h>

extern clock_device_t pit_clock_device;
extern clock_device_t tsc_clock_device;
extern clock_device_t lapic_clock_device;

void pit_start_countdown_ms(uint32_t ms);
bool pit_countdown_finished(void);
void pit_busy_wait_ms(uint32_t ms);
void pit_increase_ticks();

registers_t* lapic_timer_handler(registers_t* regs);
void lapic_mark_cpu_online(void);
void lapic_send_ipi(uint32_t apic_id, uint32_t icr_low);
void lapic_broadcast_nmi(void);
