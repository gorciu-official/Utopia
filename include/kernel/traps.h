#pragma once

#include <types.h>
#include <arch/common.h>

typedef struct {
    bool write, fetch, user, lazy_resolution_possible;
    uint64_t addr;
} trap_page_fault_info_t;

extern registers_t* trap_try_handle_page_fault(trap_page_fault_info_t info, registers_t* regs);
