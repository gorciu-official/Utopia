#pragma once

#include <arch/common.h>

#define ESR_EC_SHIFT            26
#define ESR_EC_MASK             0x3F

#define ESR_EC_UNKNOWN          0x00
#define ESR_EC_SVC64            0x15
#define ESR_EC_INSTRUCTION_LOW  0x20
#define ESR_EC_PC_ALIGNMENT     0x22
#define ESR_EC_DATA_LOW         0x24
#define ESR_EC_SP_ALIGNMENT     0x26
#define ESR_EC_FP_EXCEPTION     0x2C
#define ESR_EC_BREAKPOINT_LOW   0x30
#define ESR_EC_SOFT_STEP_LOW    0x32
#define ESR_EC_WATCHPOINT_LOW   0x34
#define ESR_EC_BRK64            0x3C

static inline uint32_t exception_class(const registers_t* regs) {
    return (regs->esr_el1 >> ESR_EC_SHIFT) & ESR_EC_MASK;
}

void handle_user_exception(registers_t* regs);
