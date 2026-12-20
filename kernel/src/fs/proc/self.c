#include <fs/procfs.h>
#include <lib/string.h>
#include <mm/pmm.h>

#include "internal.h"

#define SELF_PREFIX "/proc/self"
#define SELF_PREFIX_LEN 10
#define PID_DIGITS_MAX 10

static const char* match_self(const char* path) {
    if (strncmp(path, SELF_PREFIX, SELF_PREFIX_LEN) != 0) return 0;
    if (path[SELF_PREFIX_LEN] != '\0' && path[SELF_PREFIX_LEN] != '/') return 0;

    return path + SELF_PREFIX_LEN;
}

int procfs_expand_self(const char* path, uint32_t pid, char* out) {
    const char* rest = match_self(path);

    if (!rest) {
        memcpy(out, path, strlen(path) + 1);
        return 0;
    }

    char number[PID_DIGITS_MAX + 1];
    procfs_format_u64(number, pid);

    int rest_len = strlen(rest);
    int number_len = strlen(number);
    if (6 + number_len + rest_len >= VFS_PATH_MAX) return -VFS_ENAMETOOLONG;

    memcpy(out, "/proc/", 6);
    memcpy(out + 6, number, number_len);
    memcpy(out + 6 + number_len, rest, rest_len + 1);
    return 0;
}
