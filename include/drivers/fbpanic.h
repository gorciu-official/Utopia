#pragma once
#include <types.h>
#include <arch/common.h>

void fb_panic(const char* message, uint64_t errorcode, registers_t *regs);
