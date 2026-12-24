#pragma once

#include <types.h>

typedef struct {
    uint8_t  vregs[32 * 16];
    uint32_t fpsr;
    uint32_t fpcr;
    uint8_t  padding[8];
} aarch64_fpu_state_t;
