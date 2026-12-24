#pragma once

#include <arch/common.h>

#define AARCH64_SPSR_EL0T       0x0ULL
#define AARCH64_SPSR_EL1H       0x5ULL
#define AARCH64_SPSR_MODE_MASK  0xFULL
#define AARCH64_SPSR_NZCV       0xF0000000ULL
#define AARCH64_SVC_SIZE        4

registers_t* arch_place_resume_frame(const registers_t* saved);
