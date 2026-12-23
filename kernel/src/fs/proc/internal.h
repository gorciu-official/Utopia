#pragma once

#include <fs/procfs.h>

void procfs_register_builtin_files(const char* cmdline);
void procfs_register_system_files(void);
void procfs_register_pid_directories(pseudofs_node_t* root);
void procfs_register_fd_directory(pseudofs_node_t* pid_dir, uint32_t pid);
void procfs_format_u64(char* out, uint64_t value);
