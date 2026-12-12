#pragma once

#include <types.h>

typedef struct registers {
    uint64_t x[31];

    uint64_t sp;
    uint64_t elr_el1;
    uint64_t spsr_el1;
    uint64_t esr_el1;
    uint64_t far_el1;
} __attribute__((packed)) registers_t;
