#pragma once

#include <types.h>
#include <exec/process.h>

int vm_fault_in(process_t* proc, uint64_t addr, bool write, bool exec);
