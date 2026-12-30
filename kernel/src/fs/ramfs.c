#include <types.h>
#include <lib/string.h>
#include <fs/filesystem.h>
#include <mm/pmm.h>
#include <lib/screen.h>

#define RAMFS_NAME_MAX 63
#define RAMFS_LINK_MAX 65000

struct ramfs_node;

typedef struct ramfs_dirent {
    char name[RAMFS_NAME_MAX + 1];
    struct ramfs_node* node;
    struct ramfs_dirent* next;
} ramfs_dirent_t;

typedef struct ramfs_node {
    vnode_t vnode;

    struct ramfs_node* parent;
    ramfs_dirent_t* children;

    uint8_t* data;

    int  refs;
    bool unlinked;
} ramfs_node_t;

static vnode_ops_t ramfs_ops;

static ramfs_node_t* ramfs_create_node(vnode_type_t type) {
    ramfs_node_t* node = malloc(sizeof(ramfs_node_t));
    if (!node) return 0;

    memset(node, 0, sizeof(ramfs_node_t));

    node->vnode.ops = &ramfs_ops;
    node->vnode.type = type;
    node->vnode.size = 0;

    return node;
}

static vnode_t* ramfs_to_vnode(ramfs_node_t* node) {
    return (vnode_t*)node;
}

static ramfs_dirent_t* ramfs_create_dirent(const char* name, ramfs_node_t* node) {
    ramfs_dirent_t* entry = malloc(sizeof(ramfs_dirent_t));
    if (!entry) return 0;

    memset(entry, 0, sizeof(ramfs_dirent_t));

    int i = 0;
    while (name[i] && i < RAMFS_NAME_MAX) {
        entry->name[i] = name[i];
        i++;
    }
    entry->name[i] = 0;

    entry->node = node;
    return entry;
}

static ramfs_node_t* vnode_to_ramfs(vnode_t* v) {
    return (ramfs_node_t*)v;
}

static int ramfs_readdir(vnode_t* node, uint64_t index, vfs_dirent_t* entry) {
    if (!node || !entry)
        return -1;

    ramfs_node_t* dir = vnode_to_ramfs(node);

    if (dir->vnode.type != VNODE_TYPE_DIR)
        return -1;

    if (index == 0) {
        entry->ino = (uint64_t)(uintptr_t)dir;
        entry->off = 1;
        entry->type = 4;
        entry->name = ".";
        return 0;
    }

    if (index == 1) {
        ramfs_node_t* parent = dir->parent;

        entry->ino = parent
            ? (uint64_t)(uintptr_t)parent
            : (uint64_t)(uintptr_t)dir;

        entry->off = 2;
        entry->type = 4;
        entry->name = "..";
        return 0;
    }

    ramfs_dirent_t* child = dir->children;

    uint64_t child_index = index - 2;

    while (child && child_index > 0) {
        child = child->next;
        child_index--;
    }

    if (!child)
        return -1;

    entry->ino = (uint64_t)(uintptr_t)child->node;
    entry->off = index + 1;

    if (child->node->vnode.type == VNODE_TYPE_DIR)
        entry->type = 4;
    else
        entry->type = 8;

    entry->name = child->name;

    return 0;
}

static ramfs_dirent_t* ramfs_find_dirent(ramfs_node_t* parent, const char* name) {
    if (!parent || !name) return 0;
    ramfs_dirent_t* cur = parent->children;

    while (cur) {
        if (strcmp(cur->name, name) == 0)
            return cur;
        cur = cur->next;
    }

    return 0;
}

static int ramfs_attach(ramfs_node_t* parent, const char* name, ramfs_node_t* node) {
    ramfs_dirent_t* entry = ramfs_create_dirent(name, node);
    if (!entry) return -VFS_ENOMEM;

    entry->next = parent->children;
    parent->children = entry;

    if (node->vnode.type == VNODE_TYPE_DIR)
        node->parent = parent;

    __atomic_add_fetch(&node->vnode.nlink, 1, __ATOMIC_ACQ_REL);
    return 0;
}

static int ramfs_attach_new(ramfs_node_t* parent, const char* name, ramfs_node_t* node, vnode_t** result) {
    int err = ramfs_attach(parent, name, node);
    if (err) {
        free(node);
        return err;
    }

    *result = ramfs_to_vnode(node);
    return 0;
}

static int ramfs_lookup(vnode_t* parent, const char* name, vnode_t** result) {
    if (!parent || !name || !result) return -1;

    ramfs_node_t* p = vnode_to_ramfs(parent);
    if (p->vnode.type != VNODE_TYPE_DIR) return -1;

    ramfs_dirent_t* found = ramfs_find_dirent(p, name);
    if (!found) return -1;

    *result = ramfs_to_vnode(found->node);
    return 0;
}

static int ramfs_mkdir(vnode_t* parent, const char* name, vnode_t** result) {
    if (!parent || !name || !result) return -1;

    ramfs_node_t* p = vnode_to_ramfs(parent);
    if (p->vnode.type != VNODE_TYPE_DIR) return -1;

    if (ramfs_find_dirent(p, name))
        return -VFS_EEXIST;

    ramfs_node_t* dir = ramfs_create_node(VNODE_TYPE_DIR);
    if (!dir) return -1;

    return ramfs_attach_new(p, name, dir, result);
}

static int ramfs_create(vnode_t* parent, const char* name, vnode_t** result) {
    if (!parent || !name || !result) return -1;

    ramfs_node_t* p = vnode_to_ramfs(parent);
    if (p->vnode.type != VNODE_TYPE_DIR) return -1;

    if (ramfs_find_dirent(p, name))
        return -VFS_EEXIST;

    ramfs_node_t* file = ramfs_create_node(VNODE_TYPE_FILE);
    if (!file) return -1;

    return ramfs_attach_new(p, name, file, result);
}

static int ramfs_link(vnode_t* parent, const char* name, vnode_t* target) {
    if (!parent || !name || !target) return -VFS_EINVAL;

    ramfs_node_t* p = vnode_to_ramfs(parent);
    if (p->vnode.type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;

    if (target->ops != &ramfs_ops) return -VFS_EXDEV;
    if (target->type == VNODE_TYPE_DIR) return -VFS_EPERM;
    if (ramfs_find_dirent(p, name)) return -VFS_EEXIST;
    if (target->nlink >= RAMFS_LINK_MAX) return -VFS_EMLINK;

    return ramfs_attach(p, name, vnode_to_ramfs(target));
}

static int ramfs_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    if (!node || !buffer || !bytes_read) return -1;

    ramfs_node_t* n = vnode_to_ramfs(node);
    if (n->vnode.type != VNODE_TYPE_FILE)
        return -1;

    if (!n->data || offset >= n->vnode.size) {
        *bytes_read = 0;
        return 0;
    }

    uint64_t to_read = size;
    if (offset + to_read > n->vnode.size)
        to_read = n->vnode.size - offset;

    memcpy(buffer, n->data + offset, to_read);

    *bytes_read = to_read;
    return 0;
}

static int ramfs_write(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    if (!node || !buffer || !bytes_written) return -1;

    ramfs_node_t* n = vnode_to_ramfs(node);
    if (n->vnode.type != VNODE_TYPE_FILE)
        return -1;

    uint64_t needed = offset + size;

    if (needed > n->vnode.size) {
        uint8_t* new_data = malloc(needed);
        if (!new_data) return -1;

        memset(new_data, 0, needed);

        if (n->data) {
            memcpy(new_data, n->data, n->vnode.size);
            free(n->data);
        }

        n->data = new_data;
        n->vnode.size = needed;
    }

    memcpy(n->data + offset, buffer, size);

    *bytes_written = size;

    return 0;
}

static void ramfs_free_node(ramfs_node_t* n) {
    free(n->data);
    free(n);
}

static void ramfs_ref(vnode_t* node) {
    __atomic_add_fetch(&vnode_to_ramfs(node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void ramfs_release(vnode_t* node) {
    ramfs_node_t* n = vnode_to_ramfs(node);

    if (__atomic_load_n(&n->refs, __ATOMIC_ACQUIRE) <= 0) return;

    if (__atomic_sub_fetch(&n->refs, 1, __ATOMIC_ACQ_REL) == 0 && n->unlinked)
        ramfs_free_node(n);
}

static void ramfs_drop_link(ramfs_node_t* node) {
    if (__atomic_sub_fetch(&node->vnode.nlink, 1, __ATOMIC_ACQ_REL) != 0) return;

    node->unlinked = true;
    node->parent = NULL;

    if (__atomic_load_n(&node->refs, __ATOMIC_ACQUIRE) <= 0)
        ramfs_free_node(node);
}

static int ramfs_unlink(vnode_t* parent, const char* name, bool dir) {
    if (!parent || !name) return -VFS_EINVAL;

    ramfs_node_t* p = vnode_to_ramfs(parent);
    if (p->vnode.type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;

    ramfs_dirent_t** link = &p->children;
    while (*link && strcmp((*link)->name, name) != 0)
        link = &(*link)->next;

    ramfs_dirent_t* entry = *link;
    if (!entry) return -VFS_ENOENT;

    ramfs_node_t* child = entry->node;

    if (dir) {
        if (child->vnode.type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;
        if (child->children) return -VFS_ENOTEMPTY;
    } else if (child->vnode.type == VNODE_TYPE_DIR) {
        return -VFS_EISDIR;
    }

    *link = entry->next;
    free(entry);

    ramfs_drop_link(child);
    return 0;
}

static vnode_ops_t ramfs_ops = {
    .lookup  = ramfs_lookup,
    .create  = ramfs_create,
    .mkdir   = ramfs_mkdir,
    .read    = ramfs_read,
    .write   = ramfs_write,
    .readdir = ramfs_readdir,
    .unlink  = ramfs_unlink,
    .link    = ramfs_link,
    .ref     = ramfs_ref,
    .release = ramfs_release
};

const vnode_ops_t* ramfs_driver_ops(void) {
    return &ramfs_ops;
}

static vnode_t* ramfs_root_to_vnode(ramfs_node_t* root) {
    root->vnode.ops = &ramfs_ops;
    root->vnode.type = VNODE_TYPE_DIR;
    return (vnode_t*)root;
}

static int ramfs_mount(filesystem_mount_t* mount, const char* source, const char* target) {
    (void)source;
    (void)target;

    if (!mount) return -1;

    ramfs_node_t* root = malloc(sizeof(ramfs_node_t));
    if (!root) return -1;

    memset(root, 0, sizeof(ramfs_node_t));

    root->vnode.ops = &ramfs_ops;
    root->vnode.type = VNODE_TYPE_DIR;
    root->vnode.size = 0;
    root->vnode.nlink = 1;
    root->vnode.mount = mount;
    root->vnode.fs_private = root;

    mount->fs_private = root;
    mount->root = ramfs_root_to_vnode(root);

    return 0;
}

static int ramfs_unmount(filesystem_mount_t* mount) {
    // i am lazy
    (void)mount;
    return 0;
}

filesystem_driver_t ramfs_driver = {
    .name = "ramfs",
    .mount = ramfs_mount,
    .unmount = ramfs_unmount
};
