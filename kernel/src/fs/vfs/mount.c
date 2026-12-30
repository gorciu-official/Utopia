#include <types.h>
#include <lib/string.h>
#include <lib/screen.h>
#include <lib/extensions.h>
#include <fs/filesystem.h>
#include <mm/pmm.h>

#include "internal.h"

#define MAX_DRIVERS 16
#define MAX_MOUNTS 64

#define MOUNT_STORED_FLAGS (VFS_MS_RDONLY | VFS_MS_NOSUID | VFS_MS_NODEV | VFS_MS_NOEXEC)

static filesystem_driver_t* g_drivers[MAX_DRIVERS];
static uint32_t g_driver_count = 0;

static filesystem_mount_t* g_mounts[MAX_MOUNTS];
static uint32_t g_mount_count = 0;

#define RAMFS_MAGIC 0x858458f6ULL

static const struct {
    const char* type;
    uint64_t magic;
} g_fs_magics[] = {
    { "tmpfs",      0x01021994ULL },
    { "devtmpfs",   0x01021994ULL },
    { "devpts",     0x1cd1ULL },
    { "proc",       0x9fa0ULL },
    { "sysfs",      0x62656572ULL },
    { "cgroup",     0x27e0ebULL },
    { "cgroup2",    0x63677270ULL },
};

static uint64_t fs_magic(const char* type) {
    for (uint32_t i = 0; i < countof(g_fs_magics); i++)
        if (strcmp(g_fs_magics[i].type, type) == 0) return g_fs_magics[i].magic;

    return RAMFS_MAGIC;
}

uint64_t vfs_mount_magic(const char* path) {
    filesystem_mount_t* mount = vfs_find_mount(path, 0);
    return mount ? mount->magic : RAMFS_MAGIC;
}

static const struct {
    const char* type;
    const char* backing;
} g_fs_aliases[] = {
    { "tmpfs",      "ramfs" },
    { "devpts",     "ramfs" },
    { "cgroup",     "ramfs" },
};

int vfs_register_driver(filesystem_driver_t* driver) {
    if (!driver || !driver->name) return -VFS_EINVAL;
    if (g_driver_count >= MAX_DRIVERS) return -VFS_ENOMEM;

    g_drivers[g_driver_count++] = driver;
    printk(KMT_DEBUG, "Filesystem", "Registered filesystem driver: %s", driver->name);
    return 0;
}

void vfs_for_each_driver(vfs_driver_visitor_t visit, void* ctx) {
    for (uint32_t i = 0; i < g_driver_count; i++)
        visit(g_drivers[i], ctx);
}

void vfs_for_each_mount(vfs_mount_visitor_t visit, void* ctx) {
    for (uint32_t i = 0; i < g_mount_count; i++)
        visit(g_mounts[i], ctx);
}

static filesystem_driver_t* find_driver(const char* type) {
    for (uint32_t i = 0; i < g_driver_count; i++)
        if (strcmp(g_drivers[i]->name, type) == 0) return g_drivers[i];

    return 0;
}

static filesystem_driver_t* resolve_driver(const char* type) {
    filesystem_driver_t* driver = find_driver(type);
    if (driver) return driver;

    for (uint32_t i = 0; i < countof(g_fs_aliases); i++)
        if (strcmp(g_fs_aliases[i].type, type) == 0)
            return find_driver(g_fs_aliases[i].backing);

    return 0;
}

static bool path_has_prefix(const char* path, const char* prefix, int plen) {
    if (plen == 1) return true;

    return strncmp(path, prefix, plen) == 0 && (path[plen] == '\0' || path[plen] == '/');
}

filesystem_mount_t* vfs_find_mount(const char* norm, const char** rest) {
    filesystem_mount_t* best = 0;
    int best_len = 0;

    for (int i = (int)g_mount_count - 1; i >= 0; i--) {
        filesystem_mount_t* m = g_mounts[i];
        int tlen = strlen(m->target);

        if (best && tlen <= best_len) continue;
        if (!path_has_prefix(norm, m->target, tlen)) continue;

        best = m;
        best_len = tlen;
    }

    if (best && rest) *rest = norm + (best_len > 1 ? best_len : 0);
    return best;
}

int vfs_find_exact_mount(const char* norm) {
    for (int i = (int)g_mount_count - 1; i >= 0; i--)
        if (strcmp(g_mounts[i]->target, norm) == 0) return i;

    return -1;
}

static filesystem_mount_t* new_mount(const char* norm, unsigned long flags) {
    filesystem_mount_t* mount = malloc(sizeof(filesystem_mount_t));
    if (!mount) return 0;

    memset(mount, 0, sizeof(filesystem_mount_t));

    int len = strlen(norm);
    mount->target = malloc(len + 1);
    if (!mount->target) {
        free(mount);
        return 0;
    }

    memcpy(mount->target, norm, len + 1);
    mount->flags = flags;
    return mount;
}

static void free_mount(filesystem_mount_t* mount) {
    free(mount->target);
    free(mount);
}

static int check_mountpoint(const char* norm) {
    if (g_mount_count == 0)
        return strcmp(norm, "/") == 0 ? 0 : -VFS_ENOENT;

    vnode_t* node = 0;
    if (vfs_lookup(norm, &node) != 0 || !node) return -VFS_ENOENT;
    if (node->type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;

    return 0;
}

static int mount_driver(const char* type, const char* source, const char* norm, unsigned long flags) {
    filesystem_driver_t* driver = resolve_driver(type);

    if (!driver || !driver->mount) {
        printk(KMT_LOG, "Filesystem", "Unknown filesystem: %s", type);
        return -VFS_ENODEV;
    }

    if (g_mount_count >= MAX_MOUNTS) return -VFS_ENOMEM;

    filesystem_mount_t* mount = new_mount(norm, flags & MOUNT_STORED_FLAGS);
    if (!mount) return -VFS_ENOMEM;

    mount->fs = driver;
    mount->magic = fs_magic(type);

    int res = driver->mount(mount, source, norm);
    if (res != 0 || !mount->root) {
        printk(KMT_LOG, "Filesystem", "Mount failed for %s", type);
        free_mount(mount);
        return res < -1 ? res : -VFS_EIO;
    }

    g_mounts[g_mount_count++] = mount;
    printk(KMT_LOG, "Filesystem", "Mounted filesystem %s at %s", type, norm);
    return 0;
}

int vfs_mount(const char* type, const char* source, const char* target, unsigned long flags) {
    if (!type || !target) return -VFS_EINVAL;

    char norm[PATH_MAX];
    int err = vfs_normalize_path(target, norm);
    if (err) return err;

    err = check_mountpoint(norm);
    if (err) return err;

    return mount_driver(type, source, norm, flags);
}

int vfs_remount(const char* target, unsigned long flags) {
    char norm[PATH_MAX];
    int err = vfs_normalize_path(target, norm);
    if (err) return err;

    int idx = vfs_find_exact_mount(norm);
    if (idx < 0) return -VFS_EINVAL;

    g_mounts[idx]->flags = (g_mounts[idx]->flags & ~MOUNT_STORED_FLAGS) | (flags & MOUNT_STORED_FLAGS);
    return 0;
}

int vfs_bind_mount(const char* source, const char* target) {
    char snorm[PATH_MAX];
    char tnorm[PATH_MAX];

    int err = vfs_normalize_path(source, snorm);
    if (err) return err;
    err = vfs_normalize_path(target, tnorm);
    if (err) return err;

    vnode_t* src = 0;
    if (vfs_lookup(snorm, &src) != 0 || !src) return -VFS_ENOENT;
    if (src->type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;

    if (g_mount_count >= MAX_MOUNTS) return -VFS_ENOMEM;

    err = check_mountpoint(tnorm);
    if (err) return err;

    filesystem_mount_t* src_mount = vfs_find_mount(snorm, 0);
    if (!src_mount) return -VFS_EINVAL;

    filesystem_mount_t* mount = new_mount(tnorm, src_mount->flags | VFS_MS_BIND);
    if (!mount) return -VFS_ENOMEM;

    mount->fs = src_mount->fs;
    mount->fs_private = src_mount->fs_private;
    mount->root = src;
    mount->magic = src_mount->magic;

    g_mounts[g_mount_count++] = mount;

    printk(KMT_LOG, "Filesystem", "Bound %s at %s", snorm, tnorm);
    return 0;
}

static void drop_mount(int idx) {
    filesystem_mount_t* mount = g_mounts[idx];

    if (!(mount->flags & VFS_MS_BIND) && mount->fs && mount->fs->unmount)
        mount->fs->unmount(mount);

    for (int i = idx; i + 1 < (int)g_mount_count; i++)
        g_mounts[i] = g_mounts[i + 1];
    g_mounts[--g_mount_count] = 0;

    printk(KMT_LOG, "Filesystem", "Unmounted %s", mount->target);
    free_mount(mount);
}

int vfs_umount(const char* target, int flags) {
    char norm[PATH_MAX];
    int err = vfs_normalize_path(target, norm);
    if (err) return err;

    if (strcmp(norm, "/") == 0) return -VFS_EBUSY;

    int idx = vfs_find_exact_mount(norm);
    if (idx < 0) return -VFS_EINVAL;

    int tlen = strlen(norm);

    for (int i = (int)g_mount_count - 1; i >= 0; i--) {
        filesystem_mount_t* m = g_mounts[i];

        if (strlen(m->target) <= tlen || !path_has_prefix(m->target, norm, tlen)) continue;
        if (!(flags & VFS_MNT_DETACH)) return -VFS_EBUSY;

        drop_mount(i);
    }

    idx = vfs_find_exact_mount(norm);
    if (idx >= 0) drop_mount(idx);

    return 0;
}
