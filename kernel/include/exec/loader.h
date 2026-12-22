#pragma once

#include <types.h>
#include <mm/vmm.h>
#include <exec/scheduler.h>

#define EXEC_MAX_INTERPRETER_DEPTH 4

typedef struct {
    const char* path;

    struct {
        const uint8_t* data;
        uintptr_t size;
    } image;

    struct {
        char** argv;
        int argc;
        char** envp;
    } args;

    int syscall_conv;
    int arg;
    int depth;
} exec_request_t;

typedef struct exec_prepared {
    uint64_t*        l4;
    uint64_t         entry;
    uint64_t         sp;
    uint64_t         brk_start;
    int              syscall_conv;
    thread_stack_t*  stack;
    vm_page_list_t   pages;
} exec_prepared_t;

typedef enum {
    EXEC_OK = 0,
    EXEC_ERR_UNRECOGNIZED,
    EXEC_ERR_BAD_IMAGE,
    EXEC_ERR_NO_INTERPRETER,
    EXEC_ERR_TOO_DEEP,
    EXEC_ERR_NO_MEMORY
} exec_status_t;

typedef struct {
    const char* name;
    bool (*matches)(const exec_request_t* request);
    exec_status_t (*prepare)(const exec_request_t* request, exec_prepared_t* out);
} exec_loader_t;

exec_status_t exec_prepare(const exec_request_t* request, exec_prepared_t* out);
void exec_prepared_destroy(exec_prepared_t* prepared);

int exec_start(exec_request_t request);
