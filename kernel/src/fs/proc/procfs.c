#include <fs/procfs.h>
#include <lib/screen.h>

#include "internal.h"

static pseudofs_t procfs;

pseudofs_t* procfs_instance(void) {
    return &procfs;
}

int procfs_register_writable_file(const char* path, pseudofs_show_fn show, pseudofs_store_fn store, void* ctx) {
    return pseudofs_add_file_at(&procfs, path, show, store, ctx);
}

int procfs_register_file(const char* path, pseudofs_show_fn show, void* ctx) {
    return pseudofs_add_file_at(&procfs, path, show, 0, ctx);
}

pseudofs_node_t* procfs_register_dir(const char* path) {
    return pseudofs_add_dir_at(&procfs, path);
}

int procfs_unregister(const char* path) {
    return pseudofs_remove_at(&procfs, path);
}

void procfs_init(const char* cmdline) {
    if (pseudofs_init(&procfs, "proc", 0) != 0) {
        printk(KMT_ERROR, "Filesystem", "Failed to allocate procfs root.");
        return;
    }

    vfs_register_driver(&procfs.driver);
    procfs_register_builtin_files(cmdline);
    procfs_register_system_files();
    procfs_register_pid_directories(procfs.root);
}
