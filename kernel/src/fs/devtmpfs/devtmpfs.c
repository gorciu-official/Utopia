#include <fs/devtmpfs.h>
#include <fs/pseudofs.h>
#include <lib/screen.h>

#include "devices.h"

static pseudofs_t devtmpfs;

int devtmpfs_register(const char* path, vnode_t* node) {
    return pseudofs_add_device_at(&devtmpfs, path, node);
}

int devtmpfs_unregister(const char* path) {
    return pseudofs_remove_at(&devtmpfs, path);
}

void devtmpfs_init(void) {
    if (pseudofs_init(&devtmpfs, "devtmpfs", PSEUDOFS_USER_DIRS) != 0) {
        printk(KMT_ERROR, "Filesystem", "Failed to allocate devtmpfs root.");
        return;
    }

    vfs_register_driver(&devtmpfs.driver);
    devtmpfs_register_builtin_devices();
}
