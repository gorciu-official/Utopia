#pragma once

#include <fs/vnode.h>

int vfs_normalize_path(const char *path, char *out);
int vfs_resolve_path(const char *base, const char *path, char *out);
int vfs_split_path(const char *path, char *parent_out, char *filename_out);
