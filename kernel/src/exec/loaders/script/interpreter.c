#include <types.h>
#include <mm/pmm.h>
#include <fs/filesystem.h>

#include "script_internal.h"

static bool read_whole_file(vnode_t* node, uint8_t* buffer) {
    uint64_t total = 0;

    while (total < node->size) {
        uint64_t got = 0;
        if (node->ops->read(node, buffer + total, node->size - total, total, &got) != 0 || got == 0)
            return false;
        total += got;
    }

    return true;
}

static vnode_t* find_interpreter(const char* path) {
    if (path[0] != '/') return NULL;

    vnode_t* node = NULL;
    vfs_lookup(path, &node);
    if (!node || node->type == VNODE_TYPE_DIR) return NULL;

    return node;
}

exec_status_t script_read_interpreter(const char* path, script_interpreter_image_t* out) {
    vnode_t* node = find_interpreter(path);
    if (!node) return EXEC_ERR_NO_INTERPRETER;

    if (!node->ops || !node->ops->read || node->size < 4) return EXEC_ERR_UNRECOGNIZED;

    out->data = (uint8_t*)malloc(node->size);
    if (!out->data) return EXEC_ERR_NO_MEMORY;
    out->size = node->size;

    if (read_whole_file(node, out->data)) return EXEC_OK;

    free(out->data);
    out->data = NULL;
    return EXEC_ERR_UNRECOGNIZED;
}

char** script_build_argv(const exec_request_t* request, const shebang_t* shebang, int* out_argc) {
    int leading = shebang->has_argument ? 3 : 2;
    int forwarded = request->args.argc > 1 ? request->args.argc - 1 : 0;
    int argc = leading + forwarded;

    char** argv = (char**)calloc((size_t)argc + 1, sizeof(char*));
    if (!argv) return NULL;

    int next = 0;
    argv[next++] = (char*)shebang->interpreter;
    if (shebang->has_argument) argv[next++] = (char*)shebang->argument;
    argv[next++] = (char*)request->path;
    for (int i = 1; i < request->args.argc; i++) argv[next++] = request->args.argv[i];

    *out_argc = argc;
    return argv;
}
