#include <fs/procfs.h>
#include <exec/process.h>
#include <lib/string.h>

#include "internal.h"

static uint32_t owner_pid(pseudofs_node_t* dir) {
    return (uint32_t)(uintptr_t)dir->ctx;
}

static bool fd_exists(pseudofs_node_t* dir, const char* name) {
    int fds[MAX_FILES_PER_PROCESS];
    int count = process_list_fds(owner_pid(dir), fds, MAX_FILES_PER_PROCESS);

    char number[21];
    for (int i = 0; i < count; i++) {
        procfs_format_u64(number, (uint64_t)fds[i]);
        if (strcmp(number, name) == 0) return true;
    }

    return false;
}

static int list_fds(pseudofs_node_t* dir, uint64_t index, char* name, size_t capacity) {
    (void)capacity;

    int fds[MAX_FILES_PER_PROCESS];
    int count = process_list_fds(owner_pid(dir), fds, MAX_FILES_PER_PROCESS);

    if (index >= (uint64_t)count) return -1;

    procfs_format_u64(name, (uint64_t)fds[index]);
    return 0;
}

static void populate_fd(pseudofs_node_t* node) {
    node->vnode.type = VNODE_TYPE_FILE;
    node->dirent_type = VFS_DT_LNK;
}

static const pseudofs_dynamic_t fd_entries = {
    .exists = fd_exists,
    .list = list_fds,
    .populate = populate_fd
};

void procfs_register_fd_directory(pseudofs_node_t* pid_dir, uint32_t pid) {
    pseudofs_node_t* dir = pseudofs_add_dir(pid_dir, "fd");
    if (!dir) return;

    dir->ctx = (void*)(uintptr_t)pid;
    pseudofs_set_dynamic(dir, &fd_entries);
}
