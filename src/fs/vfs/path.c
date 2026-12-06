#include <types.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <fs/path.h>

#include "internal.h"

static int append_components(const char* path, char* out, int len) {
    const char* p = path;

    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;

        const char* start = p;
        while (*p && *p != '/') p++;
        int clen = (int)(p - start);

        if (clen == 1 && start[0] == '.') continue;

        if (clen == 2 && start[0] == '.' && start[1] == '.') {
            while (len > 1 && out[len - 1] != '/') len--;
            if (len > 1) len--;
            out[len] = '\0';
            continue;
        }

        if (clen > NAME_MAX) return -VFS_ENAMETOOLONG;
        if (len + (len > 1 ? 1 : 0) + clen >= PATH_MAX) return -VFS_ENAMETOOLONG;

        if (len > 1) out[len++] = '/';
        memcpy(out + len, start, clen);
        len += clen;
        out[len] = '\0';
    }

    return 0;
}

int vfs_normalize_path(const char* path, char* out) {
    if (!path || !path[0]) return -VFS_ENOENT;

    out[0] = '/';
    out[1] = '\0';
    return append_components(path, out, 1);
}

int vfs_resolve_path(const char* base, const char* path, char* out) {
    if (!path || !path[0]) return -VFS_ENOENT;

    if (path[0] == '/' || !base || base[0] != '/')
        return vfs_normalize_path(path, out);

    int blen = strlen(base);
    if (blen >= PATH_MAX) return -VFS_ENAMETOOLONG;

    memcpy(out, base, blen + 1);
    return append_components(path, out, blen);
}

int vfs_split_path(const char* path, char* parent_out, char* filename_out) {
    int len = strlen(path);
    if (len == 0 || path[0] != '/') return -VFS_EINVAL;

    int last_slash = len - 1;
    while (last_slash > 0 && path[last_slash] != '/') last_slash--;

    if (last_slash == 0) {
        strcpy(parent_out, "/");
    } else {
        memcpy(parent_out, path, last_slash);
        parent_out[last_slash] = '\0';
    }

    strcpy(filename_out, path + last_slash + 1);
    return 0;
}
