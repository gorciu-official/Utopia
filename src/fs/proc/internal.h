#pragma once

#include <fs/procfs.h>

void procfs_register_builtin_files(const char* cmdline);
void procfs_register_pid_directories(pseudofs_node_t* root);
