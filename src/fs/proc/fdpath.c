#include <fs/procfs.h>
#include <lib/string.h>

static bool parse_number(const char** p, int max_digits, uint64_t* value) {
    int digits = 0;
    *value = 0;

    while (**p >= '0' && **p <= '9') {
        if (++digits > max_digits) return false;
        *value = *value * 10 + (uint64_t)(**p - '0');
        (*p)++;
    }

    return digits > 0;
}

static const char* skip_fd_prefix(const char* path, uint32_t pid) {
    if (strncmp(path, "/proc/self/fd/", 14) == 0) return path + 14;
    if (strncmp(path, "/dev/fd/", 8) == 0) return path + 8;
    if (strncmp(path, "/proc/", 6) != 0) return 0;

    const char* p = path + 6;
    uint64_t number;

    if (!parse_number(&p, 10, &number) || number != pid) return 0;
    if (strncmp(p, "/fd/", 4) != 0) return 0;

    return p + 4;
}

int procfs_parse_fd_path(const char* path, uint32_t pid) {
    const char* p = skip_fd_prefix(path, pid);
    if (!p) return -1;

    uint64_t fd;
    if (!parse_number(&p, 6, &fd) || *p) return -1;

    return (int)fd;
}
