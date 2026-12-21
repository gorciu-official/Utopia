#pragma once

#include <types.h>
#include <exec/process.h>

void itimer_real_set(process_t* proc, uint64_t value_ns, uint64_t interval_ns, uint64_t* old_value_ns, uint64_t* old_interval_ns);
void itimer_real_get(process_t* proc, uint64_t* value_ns, uint64_t* interval_ns);
void itimer_real_disarm_locked(process_t* proc);
void itimer_tick(void);
