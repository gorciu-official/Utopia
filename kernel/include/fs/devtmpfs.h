#pragma once

#include <fs/filesystem.h>

void devtmpfs_init(void);

int devtmpfs_register(const char* path, vnode_t* node);
int devtmpfs_unregister(const char* path);
