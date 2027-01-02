#include <fs/sysfs.h>
#include <fs/pseudofs.h>
#include <lib/screen.h>
#include <lib/string.h>

#define SYSFS_PATH_MAX 128

#define PLATFORM_BUS_LINK "../../../../bus/platform"

static pseudofs_t sysfs;

int sysfs_register_platform_class_device(const char* class_name, const char* device_name) {
    char path[SYSFS_PATH_MAX];
    const char* parts[] = { "class/", class_name, "/", device_name, "/device/subsystem" };

    path[0] = '\0';
    for (unsigned i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        if ((size_t)(strlen(path) + strlen(parts[i])) >= sizeof(path)) return -VFS_ENAMETOOLONG;
        strcpy(path + strlen(path), parts[i]);
    }

    return pseudofs_add_symlink_at(&sysfs, path, PLATFORM_BUS_LINK);
}

void sysfs_init(void) {
    if (pseudofs_init(&sysfs, "sysfs", PSEUDOFS_USER_DIRS) != 0) {
        printk(KMT_ERROR, "Filesystem", "Failed to allocate sysfs root.");
        return;
    }

    pseudofs_add_dir_at(&sysfs, "bus/platform");
    vfs_register_driver(&sysfs.driver);
}
