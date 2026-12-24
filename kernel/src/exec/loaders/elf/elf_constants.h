#pragma once

#include <constants.h>

#define ELF_MAG0        0x7f
#define ELF_MAG1        'E'
#define ELF_MAG2        'L'
#define ELF_MAG3        'F'
#define ELFCLASS64      2
#define ELFDATA2LSB     1
#define EM_X86_64       0x3e
#define EM_RISCV64      243
#define EM_AARCH64      0xB7

#define ET_EXEC         2
#define ET_DYN          3

#define PT_LOAD         1
#define PT_DYNAMIC      2
#define PT_INTERP       3
#define PT_PHDR         6

#define PF_X            0x1
#define PF_W            0x2

#define SHN_UNDEF       0

#define DT_NULL         0
#define DT_PLTRELSZ     2
#define DT_HASH         4
#define DT_STRTAB       5
#define DT_SYMTAB       6
#define DT_RELA         7
#define DT_RELASZ       8
#define DT_RELAENT      9
#define DT_STRSZ        10
#define DT_REL          17
#define DT_PLTREL       20
#define DT_RELR         36
#define DT_RELRSZ       35
#define DT_RELRENT      37
#define DT_JMPREL       23
#define DT_GNU_HASH     0x6ffffef5

#if ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
#define R_ARCH_NONE         0
#define R_ARCH_ABS64        257
#define R_ARCH_GLOB_DAT     1025
#define R_ARCH_JUMP_SLOT    1026
#define R_ARCH_RELATIVE     1027
#else
#define R_ARCH_NONE         0
#define R_ARCH_ABS64        1
#define R_ARCH_GLOB_DAT     6
#define R_ARCH_JUMP_SLOT    7
#define R_ARCH_RELATIVE     8
#endif

#define ELF64_R_SYM(i)  ((i) >> 32)
#define ELF64_R_TYPE(i) ((uint32_t)(i))

#define ELF_PIE_BASE        0x555555554000ULL
#define ELF_INTERP_BASE     0x7f0000000000ULL
#define ELF_INTERP_PATH_MAX 256

#define AT_NULL     0
#define AT_PHDR     3
#define AT_PHENT    4
#define AT_PHNUM    5
#define AT_PAGESZ   6
#define AT_BASE     7
#define AT_ENTRY    9
#define AT_UID      11
#define AT_EUID     12
#define AT_GID      13
#define AT_EGID     14
#define AT_CLKTCK   17
#define AT_SECURE   23
#define AT_RANDOM   25
#define AT_EXECFN   31
