#pragma once

#include <arch/common.h>
#include <types.h>
#include <config.h>
#include <exec/process.h>
#include <lib/extensions.h>

typedef struct {
    uint64_t arg1, arg2, arg3, arg4, arg5, arg6, syscall_no;
    registers_t* frame;   // the live trap frame of the caller (set by syscall_handler)
} syscall_regs_t;

typedef enum {
    SYSCALL_RESULT_TYPE_CODE,
    SYSCALL_RESULT_TYPE_SCHED_NEW_THREAD,
    SYSCALL_RESULT_TYPE_FRAME_REPLACED
} syscall_result_type_t;

typedef struct {
    syscall_result_type_t type;
    uintptr_t code;
} syscall_result_t;

typedef syscall_result_t (*syscall_fn_t)(syscall_regs_t* regs, process_t* process, thread_t* thread);

typedef struct {
    // syscall table
    const syscall_fn_t (*table)[];
    uint64_t table_size;

    // misc
    int64_t not_found_error;

    // registers
    syscall_regs_t (*to_sregs)(registers_t* source);
    void (*set_ret_value)(int64_t val, registers_t* regs);
} syscall_abi_t;

#define USER_HEAP_MAX 0x0000800000000000ULL

#define SYSCALL_DEFINE(platform, syscall_name) \
    syscall_result_t syscall_##platform##_##syscall_name(syscall_regs_t* regs, process_t* process, thread_t* thread)

#ifdef CONFIG_SYSCALL_ABI_LINUX
#define SYSCALL_DEFINE_LINUX(syscall_name) \
    SYSCALL_DEFINE(linux, syscall_name)
#endif

#define SYSCALL_DEFINE_OWN(syscall_name) \
    SYSCALL_DEFINE(own, syscall_name)

#define SYSCALL_ABI_DECLARE(abi_name) \
    syscall_abi_t syscall_abi_##abi_name

#define SYSCALL_ABI_DEFINE(abi_name, syscall_table, to_sregs_fun, set_return_value, not_found_err) \
    SYSCALL_ABI_DECLARE(abi_name) = \
        { .table = &syscall_table, .table_size = countof(syscall_table), .to_sregs = to_sregs_fun, .not_found_error = (not_found_err), .set_ret_value = set_return_value };

#define SCRC(pcode) \
    ((syscall_result_t){ .type = SYSCALL_RESULT_TYPE_CODE, .code = pcode })

#define SCRC_FRAME_REPLACED() \
    ((syscall_result_t){ .type = SYSCALL_RESULT_TYPE_FRAME_REPLACED, .code = 0 })
