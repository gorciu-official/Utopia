#include <types.h>
#include <lib/string.h>
#include <lib/extensions.h>
#include <fs/filesystem.h>

// TODO: this is a shitty cgroupfs implementation, it may and probably is missing a lot
//   of features, the kind of shit we do when we want things done quickly and not necesairly
//   well or completely
//   also process membership, resource controllers and other shit is not tracked

typedef struct {
    const char* name;
    const char* content;
} control_file_t;

static const control_file_t g_control_files[] = {
    { "cgroup.procs",           "" },
    { "cgroup.threads",         "" },
    { "cgroup.controllers",     "" },
    { "cgroup.subtree_control", "" },
    { "cgroup.events",          "populated 0\nfrozen 0\n" },
    { "cgroup.type",            "domain\n" },
};

static vnode_ops_t g_dir_ops;
static vnode_ops_t g_file_ops;

static int control_write(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)node; (void)buffer; (void)offset;
    *bytes_written = size;
    return 0;
}

static int add_control_file(vnode_t* dir, const control_file_t* file) {
    vnode_t* node = 0;
    int err = ramfs_driver_ops()->create(dir, file->name, &node);
    if (err) return err;

    uint64_t length = strlen(file->content);
    uint64_t written = 0;
    if (length) {
        err = ramfs_driver_ops()->write(node, file->content, length, 0, &written);
        if (err) return err;
    }

    node->ops = &g_file_ops;
    return 0;
}

static int populate(vnode_t* dir) {
    dir->ops = &g_dir_ops;

    for (uint32_t i = 0; i < countof(g_control_files); i++) {
        int err = add_control_file(dir, &g_control_files[i]);
        if (err) return err;
    }

    return 0;
}

static int cgroupfs_mkdir(vnode_t* parent, const char* name, vnode_t** result) {
    int err = ramfs_driver_ops()->mkdir(parent, name, result);
    if (err) return err;

    return populate(*result);
}

static bool has_child_groups(vnode_t* dir) {
    vfs_dirent_t entry;

    for (uint64_t i = 2; ramfs_driver_ops()->readdir(dir, i, &entry) == 0; i++)
        if (entry.type == 4) return true;

    return false;
}

static int cgroupfs_unlink(vnode_t* parent, const char* name, bool dir) {
    if (!dir) return -VFS_EPERM;

    vnode_t* group = 0;
    if (ramfs_driver_ops()->lookup(parent, name, &group) != 0) return -VFS_ENOENT;
    if (group->type != VNODE_TYPE_DIR) return -VFS_ENOTDIR;
    if (has_child_groups(group)) return -VFS_EBUSY;

    for (uint32_t i = 0; i < countof(g_control_files); i++)
        ramfs_driver_ops()->unlink(group, g_control_files[i].name, false);

    return ramfs_driver_ops()->unlink(parent, name, true);
}

static void init_ops(void) {
    g_dir_ops = *ramfs_driver_ops();
    g_dir_ops.mkdir = cgroupfs_mkdir;
    g_dir_ops.create = 0;
    g_dir_ops.link = 0;
    g_dir_ops.unlink = cgroupfs_unlink;

    g_file_ops = *ramfs_driver_ops();
    g_file_ops.write = control_write;
}

static int cgroupfs_mount(filesystem_mount_t* mount, const char* source, const char* target) {
    int err = ramfs_driver.mount(mount, source, target);
    if (err) return err;

    init_ops();
    return populate(mount->root);
}

static int cgroupfs_unmount(filesystem_mount_t* mount) {
    return ramfs_driver.unmount(mount);
}

filesystem_driver_t cgroupfs_driver = {
    .name = "cgroup2",
    .mount = cgroupfs_mount,
    .unmount = cgroupfs_unmount
};
