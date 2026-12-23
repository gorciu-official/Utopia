#pragma once

#include <types.h>

struct process;

#define FUTEX_BITSET_ANY 0xffffffffU

void unix_futex_tick(void);
int unix_futex_wait(struct process* proc, uint64_t addr, uint32_t expected, uint32_t bitset, uint64_t deadline_ns);
int unix_futex_wake(struct process* proc, uint64_t addr, int count, uint32_t bitset);
int unix_futex_requeue(struct process* proc, uint64_t from, uint64_t to, int wake, int move, const uint32_t* expected);
