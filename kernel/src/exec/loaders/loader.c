#include <types.h>
#include <mm/vmm.h>
#include <mm/pmm.h>
#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/loader.h>
#include <exec/loaders/elf.h>
#include <exec/loaders/script.h>

#define USER_MMAP_START 0x400000000000

static const exec_loader_t* const loaders[] = {
    &elf_loader,
    &script_loader,
};

static const exec_loader_t* find_loader(const exec_request_t* request) {
    for (size_t i = 0; i < sizeof(loaders) / sizeof(loaders[0]); i++) {
        if (loaders[i]->matches(request)) return loaders[i];
    }
    return NULL;
}

exec_status_t exec_prepare(const exec_request_t* request, exec_prepared_t* out) {
    memset(out, 0, sizeof(*out));
    out->syscall_conv = request->syscall_conv;

    if (request->depth > EXEC_MAX_INTERPRETER_DEPTH) return EXEC_ERR_TOO_DEEP;

    const exec_loader_t* loader = find_loader(request);
    if (!loader) return EXEC_ERR_UNRECOGNIZED;

    return loader->prepare(request, out);
}

void exec_prepared_destroy(exec_prepared_t* prepared) {
    if (!prepared) return;

    if (prepared->l4) free_page_table(prepared->l4);
    vm_page_list_free(&prepared->pages);

    if (prepared->stack) {
        if (prepared->stack->base) free(prepared->stack->base);
        free(prepared->stack);
    }

    memset(prepared, 0, sizeof(*prepared));
}

int exec_start(exec_request_t request) {
    exec_prepared_t prepared;
    if (exec_prepare(&request, &prepared) != EXEC_OK) return -1;

    process_t* process = process_create("jakis-elf", (void (*)(void*))prepared.entry,
                                        request.arg, 3, prepared.stack);
    if (!process) {
        exec_prepared_destroy(&prepared);
        return -1;
    }

    if (process->page_table) free_page_table(process->page_table);
    process->page_table = prepared.l4;
    process->owned_pages = prepared.pages;

    process->brk_start = prepared.brk_start;
    process->brk_current = process->brk_start;
    process->mmap_start = USER_MMAP_START;
    process->mmap_current = process->mmap_start;
    process->syscall_conv = prepared.syscall_conv;

    scheduler_enqueue(process->main_thread);
    return 0;
}
