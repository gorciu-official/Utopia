#include <fs/pseudofs.h>
#include <arch/common.h>
#include <lib/extensions.h>
#include <lib/string.h>
#include <mm/pmm.h>

static const vnode_ops_t pseudofs_ops;

static pseudofs_node_t* to_node(vnode_t* vnode) {
    return (pseudofs_node_t*)vnode->fs_private;
}

static unsigned long fs_lock(pseudofs_t* fs) {
    unsigned long flags = arch_save_interrupts();
    spinlock_acquire(&fs->lock);
    return flags;
}

static void fs_unlock(pseudofs_t* fs, unsigned long flags) {
    spinlock_release(&fs->lock);
    arch_restore_interrupts(flags);
}

static pseudofs_node_t* node_new(pseudofs_t* fs, const char* name, vnode_type_t type) {
    pseudofs_node_t* node = malloc(sizeof(pseudofs_node_t));
    if (!node) return 0;

    memset(node, 0, sizeof(pseudofs_node_t));

    node->vnode.ops = &pseudofs_ops;
    node->vnode.type = type;
    node->vnode.fs_private = node;
    node->fs = fs;

    int i = 0;
    while (name[i] && i < PSEUDOFS_NAME_MAX - 1) {
        node->name[i] = name[i];
        i++;
    }
    node->name[i] = 0;

    return node;
}

static void free_list(pseudofs_node_t* head) {
    while (head) {
        pseudofs_node_t* next = head->next;
        free_list(head->children);
        free_list(head->cache);
        free(head);
        head = next;
    }
}

static void free_tree(pseudofs_node_t* node) {
    node->next = 0;
    free_list(node);
}

static pseudofs_node_t* find_child(pseudofs_node_t* dir, const char* name) {
    for (pseudofs_node_t* c = dir->children; c; c = c->next)
        if (strcmp(c->name, name) == 0) return c;

    return 0;
}

static pseudofs_node_t* find_cached(pseudofs_node_t* dir, const char* name) {
    for (pseudofs_node_t* c = dir->cache; c; c = c->next)
        if (strcmp(c->name, name) == 0) return c;

    return 0;
}

static pseudofs_node_t* attach(pseudofs_node_t* parent, pseudofs_node_t* child) {
    if (!child) return 0;

    unsigned long flags = fs_lock(parent->fs);

    if (find_child(parent, child->name)) {
        fs_unlock(parent->fs, flags);
        free(child);
        return 0;
    }

    pseudofs_node_t** link = &parent->children;
    while (*link) link = &(*link)->next;

    child->parent = parent;
    *link = child;

    fs_unlock(parent->fs, flags);
    return child;
}

static bool is_dir(pseudofs_node_t* node) {
    return node && node->vnode.type == VNODE_TYPE_DIR;
}

pseudofs_node_t* pseudofs_add_dir(pseudofs_node_t* parent, const char* name) {
    if (!is_dir(parent) || !name) return 0;

    return attach(parent, node_new(parent->fs, name, VNODE_TYPE_DIR));
}

pseudofs_node_t* pseudofs_add_file(pseudofs_node_t* parent, const char* name, pseudofs_show_fn show, pseudofs_store_fn store, void* ctx) {
    if (!is_dir(parent) || !name) return 0;

    pseudofs_node_t* node = node_new(parent->fs, name, VNODE_TYPE_FILE);
    if (!node) return 0;

    node->show = show;
    node->store = store;
    node->ctx = ctx;
    return attach(parent, node);
}

pseudofs_node_t* pseudofs_add_device(pseudofs_node_t* parent, const char* name, vnode_t* target) {
    if (!is_dir(parent) || !name || !target) return 0;

    pseudofs_node_t* node = node_new(parent->fs, name, target->type);
    if (!node) return 0;

    node->target = target;
    return attach(parent, node);
}

pseudofs_node_t* pseudofs_add_symlink(pseudofs_node_t* parent, const char* name, const char* static_target) {
    if (!is_dir(parent) || !name || !static_target) return 0;

    pseudofs_node_t* node = node_new(parent->fs, name, VNODE_TYPE_FILE);
    if (!node) return 0;

    node->link_target = static_target;
    node->dirent_type = VFS_DT_LNK;
    return attach(parent, node);
}

void pseudofs_set_dynamic(pseudofs_node_t* dir, const pseudofs_dynamic_t* dynamic) {
    if (is_dir(dir)) dir->dynamic = dynamic;
}

static int split_leaf(const char* path, char* dir_out, char* leaf_out) {
    while (*path == '/') path++;

    int len = strlen(path);
    while (len > 0 && path[len - 1] == '/') len--;
    if (len == 0 || len >= VFS_PATH_MAX) return -VFS_EINVAL;

    int slash = len - 1;
    while (slash >= 0 && path[slash] != '/') slash--;

    int leaf_len = len - (slash + 1);
    if (leaf_len >= PSEUDOFS_NAME_MAX) return -VFS_ENAMETOOLONG;

    memcpy(dir_out, path, slash > 0 ? slash : 0);
    dir_out[slash > 0 ? slash : 0] = '\0';
    memcpy(leaf_out, path + slash + 1, leaf_len);
    leaf_out[leaf_len] = '\0';
    return 0;
}

pseudofs_node_t* pseudofs_add_dir_at(pseudofs_t* fs, const char* path) {
    pseudofs_node_t* current = fs->root;
    char component[PSEUDOFS_NAME_MAX];

    while (*path) {
        while (*path == '/') path++;
        if (!*path) break;

        int len = 0;
        while (path[len] && path[len] != '/') len++;
        if (len >= PSEUDOFS_NAME_MAX) return 0;

        memcpy(component, path, len);
        component[len] = '\0';
        path += len;

        unsigned long flags = fs_lock(fs);
        pseudofs_node_t* child = find_child(current, component);
        fs_unlock(fs, flags);

        if (!child) child = pseudofs_add_dir(current, component);
        if (!is_dir(child)) return 0;

        current = child;
    }

    return current;
}

static int resolve_parent(pseudofs_t* fs, const char* path, pseudofs_node_t** parent, char* leaf) {
    char dir_path[VFS_PATH_MAX];

    int err = split_leaf(path, dir_path, leaf);
    if (err) return err;

    *parent = pseudofs_add_dir_at(fs, dir_path);
    return *parent ? 0 : -VFS_ENOTDIR;
}

int pseudofs_add_file_at(pseudofs_t* fs, const char* path, pseudofs_show_fn show, pseudofs_store_fn store, void* ctx) {
    pseudofs_node_t* parent;
    char leaf[PSEUDOFS_NAME_MAX];

    int err = resolve_parent(fs, path, &parent, leaf);
    if (err) return err;

    return pseudofs_add_file(parent, leaf, show, store, ctx) ? 0 : -VFS_EEXIST;
}

int pseudofs_add_device_at(pseudofs_t* fs, const char* path, vnode_t* target) {
    pseudofs_node_t* parent;
    char leaf[PSEUDOFS_NAME_MAX];

    int err = resolve_parent(fs, path, &parent, leaf);
    if (err) return err;

    return pseudofs_add_device(parent, leaf, target) ? 0 : -VFS_EEXIST;
}

int pseudofs_add_symlink_at(pseudofs_t* fs, const char* path, const char* static_target) {
    pseudofs_node_t* parent;
    char leaf[PSEUDOFS_NAME_MAX];

    int err = resolve_parent(fs, path, &parent, leaf);
    if (err) return err;

    return pseudofs_add_symlink(parent, leaf, static_target) ? 0 : -VFS_EEXIST;
}

static pseudofs_node_t* detach_child(pseudofs_node_t* parent, const char* name) {
    unsigned long flags = fs_lock(parent->fs);

    pseudofs_node_t** link = &parent->children;
    while (*link && strcmp((*link)->name, name) != 0) link = &(*link)->next;

    pseudofs_node_t* child = *link;
    if (child) {
        *link = child->next;
        child->next = 0;
        child->parent = 0;
    }

    fs_unlock(parent->fs, flags);
    return child;
}

static void retire(pseudofs_node_t* node) {
    if (__atomic_load_n(&node->refs, __ATOMIC_ACQUIRE) <= 0) {
        free_tree(node);
        return;
    }

    node->detached = true;
}

int pseudofs_remove_at(pseudofs_t* fs, const char* path) {
    char dir_path[VFS_PATH_MAX];
    char leaf[PSEUDOFS_NAME_MAX];

    int err = split_leaf(path, dir_path, leaf);
    if (err) return err;

    pseudofs_node_t* parent = fs->root;
    char component[PSEUDOFS_NAME_MAX];
    const char* p = dir_path;

    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;

        int len = 0;
        while (p[len] && p[len] != '/') len++;
        if (len >= PSEUDOFS_NAME_MAX) return -VFS_ENAMETOOLONG;

        memcpy(component, p, len);
        component[len] = '\0';
        p += len;

        unsigned long flags = fs_lock(fs);
        parent = find_child(parent, component);
        fs_unlock(fs, flags);

        if (!is_dir(parent)) return -VFS_ENOENT;
    }

    pseudofs_node_t* child = detach_child(parent, leaf);
    if (!child) return -VFS_ENOENT;

    retire(child);
    return 0;
}

static void reap_cache(pseudofs_node_t* dir) {
    pseudofs_node_t* dead = 0;

    unsigned long flags = fs_lock(dir->fs);

    pseudofs_node_t** link = &dir->cache;
    while (*link) {
        pseudofs_node_t* c = *link;

        if (__atomic_load_n(&c->refs, __ATOMIC_ACQUIRE) <= 0 && !dir->dynamic->exists(dir, c->name)) {
            *link = c->next;
            c->next = dead;
            dead = c;
        } else {
            link = &c->next;
        }
    }

    fs_unlock(dir->fs, flags);

    while (dead) {
        pseudofs_node_t* next = dead->next;
        free_tree(dead);
        dead = next;
    }
}

static pseudofs_node_t* dynamic_get(pseudofs_node_t* dir, const char* name) {
    if (!dir->dynamic) return 0;

    reap_cache(dir);

    unsigned long flags = fs_lock(dir->fs);
    pseudofs_node_t* cached = find_cached(dir, name);
    fs_unlock(dir->fs, flags);
    if (cached) return cached;

    if (!dir->dynamic->exists(dir, name)) return 0;

    pseudofs_node_t* node = node_new(dir->fs, name, VNODE_TYPE_DIR);
    if (!node) return 0;

    node->parent = dir;
    if (dir->dynamic->populate) dir->dynamic->populate(node);

    flags = fs_lock(dir->fs);
    cached = find_cached(dir, name);
    if (!cached) {
        node->next = dir->cache;
        dir->cache = node;
    }
    fs_unlock(dir->fs, flags);

    if (cached) {
        free_tree(node);
        return cached;
    }

    return node;
}

static int pseudofs_lookup(vnode_t* parent, const char* name, vnode_t** result) {
    pseudofs_node_t* dir = to_node(parent);
    if (!is_dir(dir)) return -VFS_ENOTDIR;

    unsigned long flags = fs_lock(dir->fs);
    pseudofs_node_t* child = find_child(dir, name);
    fs_unlock(dir->fs, flags);

    if (!child) child = dynamic_get(dir, name);
    if (!child) return -VFS_ENOENT;

    *result = child->target ? child->target : &child->vnode;
    return 0;
}

static uint8_t dirent_type(pseudofs_node_t* node) {
    if (node->dirent_type) return node->dirent_type;

    if (node->target) {
        if (node->target->type == VNODE_TYPE_DIR) return VFS_DT_DIR;
        if (node->target->type == VNODE_TYPE_FIFO) return VFS_DT_FIFO;
        return VFS_DT_CHR;
    }

    return node->vnode.type == VNODE_TYPE_DIR ? VFS_DT_DIR : VFS_DT_REG;
}

static void fill_dirent(vfs_dirent_t* entry, pseudofs_node_t* node, uint64_t index) {
    entry->ino = (uint64_t)(uintptr_t)node;
    entry->off = index + 1;
    entry->type = dirent_type(node);
    entry->name = node->name;
}

static int readdir_dynamic(pseudofs_node_t* dir, uint64_t index, vfs_dirent_t* entry) {
    char name[PSEUDOFS_NAME_MAX];

    if (!dir->dynamic || dir->dynamic->list(dir, index, name, sizeof(name)) != 0)
        return -VFS_ENOENT;

    pseudofs_node_t* node = dynamic_get(dir, name);
    if (!node) return -VFS_ENOENT;

    fill_dirent(entry, node, index);
    return 0;
}

static int pseudofs_readdir(vnode_t* vnode, uint64_t index, vfs_dirent_t* entry) {
    pseudofs_node_t* dir = to_node(vnode);
    if (!is_dir(dir) || !entry) return -VFS_ENOTDIR;

    if (index < 2) {
        pseudofs_node_t* self = index == 0 || !dir->parent ? dir : dir->parent;
        fill_dirent(entry, self, index);
        entry->type = VFS_DT_DIR;
        entry->name = index == 0 ? "." : "..";
        return 0;
    }

    uint64_t remaining = index - 2;

    unsigned long flags = fs_lock(dir->fs);
    pseudofs_node_t* child = dir->children;
    while (child && remaining > 0) {
        child = child->next;
        remaining--;
    }
    fs_unlock(dir->fs, flags);

    if (child) {
        fill_dirent(entry, child, index);
        return 0;
    }

    return readdir_dynamic(dir, remaining, entry);
}

static int pseudofs_read(vnode_t* vnode, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    pseudofs_node_t* node = to_node(vnode);
    if (!buffer || !bytes_read) return -VFS_EINVAL;
    if (is_dir(node)) return -VFS_EISDIR;
    if (!node->show) return -VFS_EINVAL;

    pseudofs_out_t out = {0};
    int res = node->show(&out, node);

    if (res < 0 || out.failed) {
        free(out.buffer);
        return res < 0 ? res : -VFS_ENOMEM;
    }

    uint64_t count = 0;
    if (offset < out.length) {
        count = out.length - offset;
        if (count > size) count = size;
        memcpy(buffer, out.buffer + offset, count);
    }

    free(out.buffer);
    *bytes_read = count;
    return 0;
}

static int pseudofs_write(vnode_t* vnode, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)offset;

    pseudofs_node_t* node = to_node(vnode);
    if (!buffer || !bytes_written) return -VFS_EINVAL;
    if (is_dir(node)) return -VFS_EISDIR;
    if (!node->store) return -VFS_EACCES;

    int res = node->store(node, buffer, size);
    if (res < 0) return res;

    *bytes_written = size;
    return 0;
}

static int pseudofs_mkdir(vnode_t* parent, const char* name, vnode_t** result) {
    pseudofs_node_t* dir = to_node(parent);
    if (!is_dir(dir)) return -VFS_ENOTDIR;
    if (!(dir->fs->flags & PSEUDOFS_USER_DIRS)) return -VFS_EROFS;

    pseudofs_node_t* node = node_new(dir->fs, name, VNODE_TYPE_DIR);
    if (!node) return -VFS_ENOMEM;

    node->user_created = true;
    node = attach(dir, node);
    if (!node) return -VFS_EEXIST;

    *result = &node->vnode;
    return 0;
}

static int pseudofs_unlink(vnode_t* parent, const char* name, bool want_dir) {
    pseudofs_node_t* dir = to_node(parent);
    if (!is_dir(dir)) return -VFS_ENOTDIR;
    if (!(dir->fs->flags & PSEUDOFS_USER_DIRS)) return -VFS_EROFS;

    unsigned long flags = fs_lock(dir->fs);
    pseudofs_node_t* child = find_child(dir, name);
    int err = 0;

    if (!child) err = -VFS_ENOENT;
    else if (!child->user_created) err = -VFS_EACCES;
    else if (!want_dir) err = -VFS_EISDIR;
    else if (child->children) err = -VFS_ENOTEMPTY;

    fs_unlock(dir->fs, flags);
    if (err) return err;

    child = detach_child(dir, name);
    if (child) retire(child);
    return 0;
}

static int pseudofs_readlink(vnode_t* parent, const char* name, char* buffer, uint64_t size, uint64_t* length) {
    pseudofs_node_t* dir = to_node(parent);
    if (!is_dir(dir)) return -VFS_ENOTDIR;

    unsigned long flags = fs_lock(dir->fs);
    pseudofs_node_t* child = find_child(dir, name);
    const char* target = child ? child->link_target : 0;
    fs_unlock(dir->fs, flags);

    if (!child) return -VFS_ENOENT;
    if (!target) return -VFS_EINVAL;

    uint64_t target_length = strlen(target);
    uint64_t copied = target_length < size ? target_length : size;
    memcpy(buffer, target, copied);
    *length = copied;
    return 0;
}

static void pseudofs_ref(vnode_t* vnode) {
    __atomic_add_fetch(&to_node(vnode)->refs, 1, __ATOMIC_ACQ_REL);
}

static void pseudofs_release(vnode_t* vnode) {
    pseudofs_node_t* node = to_node(vnode);

    if (__atomic_load_n(&node->refs, __ATOMIC_ACQUIRE) <= 0) return;

    if (__atomic_sub_fetch(&node->refs, 1, __ATOMIC_ACQ_REL) == 0 && node->detached)
        free_tree(node);
}

static const vnode_ops_t pseudofs_ops = {
    .lookup  = pseudofs_lookup,
    .mkdir   = pseudofs_mkdir,
    .read    = pseudofs_read,
    .write   = pseudofs_write,
    .readdir = pseudofs_readdir,
    .unlink  = pseudofs_unlink,
    .readlink = pseudofs_readlink,
    .ref     = pseudofs_ref,
    .release = pseudofs_release
};

static int pseudofs_mount(filesystem_mount_t* mount, const char* source, const char* target) {
    (void)source; (void)target;

    pseudofs_t* fs = container_of(mount->fs, pseudofs_t, driver);

    fs->root->vnode.mount = mount;
    mount->root = &fs->root->vnode;
    mount->fs_private = fs;
    return 0;
}

static int pseudofs_unmount(filesystem_mount_t* mount) {
    pseudofs_t* fs = container_of(mount->fs, pseudofs_t, driver);

    if (fs->root->vnode.mount == mount) fs->root->vnode.mount = 0;
    return 0;
}

int pseudofs_init(pseudofs_t* fs, const char* name, unsigned flags) {
    memset(fs, 0, sizeof(pseudofs_t));

    spinlock_init(&fs->lock);
    fs->flags = flags;
    fs->driver.name = name;
    fs->driver.mount = pseudofs_mount;
    fs->driver.unmount = pseudofs_unmount;

    fs->root = node_new(fs, "/", VNODE_TYPE_DIR);
    return fs->root ? 0 : -VFS_ENOMEM;
}
