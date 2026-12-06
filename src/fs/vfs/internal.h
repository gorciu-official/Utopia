#pragma once

#include <fs/filesystem.h>

#define PATH_MAX VFS_PATH_MAX
#define NAME_MAX 127

int vfs_find_exact_mount(const char* norm);
filesystem_mount_t* vfs_find_mount(const char* norm, const char** rest);
