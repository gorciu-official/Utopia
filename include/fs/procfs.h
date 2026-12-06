#pragma once

#include <fs/pseudofs.h>

void procfs_init(const char* cmdline);

int procfs_register_file(const char* path, pseudofs_show_fn show, void* ctx);
int procfs_register_writable_file(const char* path, pseudofs_show_fn show, pseudofs_store_fn store, void* ctx);
pseudofs_node_t* procfs_register_dir(const char* path);
int procfs_unregister(const char* path);

pseudofs_t* procfs_instance(void);

int procfs_parse_fd_path(const char* path, uint32_t pid);
int procfs_expand_self(const char* path, uint32_t pid, char* out);
