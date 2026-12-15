#include <types.h>
#include <lib/string.h>
#include <fs/filesystem.h>
#include <lib/screen.h>

#include "internal.h"

void vfs_init(void) {
    printk(KMT_LOG, "Filesystem", "VFS initialized successfully.");
}

static const char* next_token(const char* path, char* out) {
    while (*path == '/') path++;

    int i = 0;
    while (*path && *path != '/') {
        if (i < NAME_MAX) out[i++] = *path;
        path++;
    }

    out[i] = 0;
    return path;
}

int vfs_lookup(const char* path, vnode_t** result) {
    if (!path || !result) return -VFS_EINVAL;

    char norm[PATH_MAX];
    int err = vfs_normalize_path(path, norm);
    if (err) return err;

    const char* rest = 0;
    filesystem_mount_t* mount = vfs_find_mount(norm, &rest);
    if (!mount || !mount->root) return -VFS_ENOENT;

    vnode_t* current = mount->root;
    char token[NAME_MAX + 1];
    const char* p = rest;

    while (*p) {
        p = next_token(p, token);
        if (token[0] == 0) continue;

        if (!current->ops || !current->ops->lookup) return -VFS_ENOTDIR;

        vnode_t* next = 0;
        if (current->ops->lookup(current, token, &next) != 0 || !next)
            return -VFS_ENOENT;

        current = next;
    }

    *result = current;
    return 0;
}

static int create_in_parent(const char* path, vnode_t** result) {
    char parent_path[PATH_MAX];
    char filename[NAME_MAX + 1];

    if (vfs_split_path(path, parent_path, filename) != 0) return -VFS_ENOENT;

    vnode_t* parent = 0;
    if (vfs_lookup(parent_path, &parent) != 0) return -VFS_ENOENT;
    if (parent->type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;
    if (!parent->ops || !parent->ops->create) return -VFS_EROFS;

    int res = parent->ops->create(parent, filename, result);
    return res < -1 ? res : (res ? -VFS_EIO : 0);
}

int vfs_open(const char* path, int flags, vnode_t** result) {
    if (!path || !result) return -VFS_EINVAL;

    vnode_t* node = 0;

    if (vfs_lookup(path, &node) == 0) {
        if ((flags & O_CREAT) && (flags & O_EXCL)) return -VFS_EEXIST;
        if ((flags & O_DIRECTORY) && node->type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;

        *result = node;
        return 0;
    }

    if (!(flags & O_CREAT)) return -VFS_ENOENT;

    char norm[PATH_MAX];
    int err = vfs_normalize_path(path, norm);
    if (err) return err;

    return create_in_parent(norm, result);
}

static int lookup_parent(const char* norm, char* name, vnode_t** parent) {
    char parent_path[PATH_MAX];

    if (vfs_split_path(norm, parent_path, name) != 0 || name[0] == '\0')
        return -VFS_ENOENT;

    if (vfs_lookup(parent_path, parent) != 0 || !*parent) return -VFS_ENOENT;
    if ((*parent)->type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;

    return 0;
}

int vfs_unlink(const char* path, bool rmdir) {
    if (!path || !path[0]) return -VFS_ENOENT;

    char norm[PATH_MAX];
    if (vfs_normalize_path(path, norm) != 0) return -VFS_EINVAL;

    if (strcmp(norm, "/") == 0 || vfs_find_exact_mount(norm) >= 0) return -VFS_EBUSY;

    vnode_t* node = 0;
    if (vfs_lookup(norm, &node) != 0 || !node) return -VFS_ENOENT;

    char name[NAME_MAX + 1];
    vnode_t* parent = 0;
    int err = lookup_parent(norm, name, &parent);
    if (err) return err;

    if (!parent->ops || !parent->ops->unlink) return -VFS_EROFS;

    return parent->ops->unlink(parent, name, rmdir);
}

int vfs_mkdir(const char* path) {
    if (!path || !path[0]) return -VFS_ENOENT;

    char norm[PATH_MAX];
    int err = vfs_normalize_path(path, norm);
    if (err) return err;

    vnode_t* existing = 0;
    if (vfs_lookup(norm, &existing) == 0) return -VFS_EEXIST;

    char name[NAME_MAX + 1];
    vnode_t* parent = 0;
    err = lookup_parent(norm, name, &parent);
    if (err) return err;

    if (!parent->ops || !parent->ops->mkdir) return -VFS_EROFS;

    vnode_t* created = 0;
    int res = parent->ops->mkdir(parent, name, &created);
    return res < -1 ? res : (res ? -VFS_EIO : 0);
}

int vfs_link(const char* oldpath, const char* newpath) {
    if (!oldpath || !oldpath[0] || !newpath || !newpath[0]) return -VFS_ENOENT;

    char old_norm[PATH_MAX];
    char new_norm[PATH_MAX];
    if (vfs_normalize_path(oldpath, old_norm) != 0) return -VFS_EINVAL;
    if (vfs_normalize_path(newpath, new_norm) != 0) return -VFS_EINVAL;

    vnode_t* target = 0;
    if (vfs_lookup(old_norm, &target) != 0 || !target) return -VFS_ENOENT;
    if (target->type == VNODE_TYPE_DIR) return -VFS_EPERM;

    vnode_t* existing = 0;
    if (vfs_lookup(new_norm, &existing) == 0) return -VFS_EEXIST;

    char name[NAME_MAX + 1];
    vnode_t* parent = 0;
    int err = lookup_parent(new_norm, name, &parent);
    if (err) return err;

    const char* rest = 0;
    if (vfs_find_mount(old_norm, &rest) != vfs_find_mount(new_norm, &rest))
        return -VFS_EXDEV;

    if (!parent->ops || !parent->ops->link) return -VFS_EROFS;

    return parent->ops->link(parent, name, target);
}

int vfs_readlink(const char* path, char* buffer, uint64_t size, uint64_t* length) {
    if (!path || !path[0]) return -VFS_ENOENT;
    if (!buffer || !length) return -VFS_EINVAL;

    char norm[PATH_MAX];
    int err = vfs_normalize_path(path, norm);
    if (err) return err;

    if (strcmp(norm, "/") == 0) return -VFS_EINVAL;

    char name[NAME_MAX + 1];
    vnode_t* parent = 0;
    err = lookup_parent(norm, name, &parent);
    if (err) return err;

    if (!parent->ops || !parent->ops->readlink) return -VFS_EINVAL;

    return parent->ops->readlink(parent, name, buffer, size, length);
}
