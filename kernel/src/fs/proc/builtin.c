#include <fs/procfs.h>
#include <constants.h>
#include <lib/string.h>
#include <mm/pmm.h>

#include "internal.h"

#define CMDLINE_MAX 1024

static char cmdline_text[CMDLINE_MAX];

static int show_cmdline(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;
    pseudofs_puts(out, cmdline_text);
    pseudofs_putc(out, '\n');
    return 0;
}

static int show_version(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;
    pseudofs_puts(out, "Utopia version " UTOPIA_VERSION " ( built from " UTOPIA_COMMIT ")\n");
    return 0;
}

static void show_mount(const filesystem_mount_t* mount, void* ctx) {
    pseudofs_out_t* out = ctx;

    pseudofs_puts(out, "none ");
    pseudofs_puts(out, mount->target);
    pseudofs_putc(out, ' ');
    pseudofs_puts(out, mount->fs ? mount->fs->name : "none");
    pseudofs_puts(out, mount->flags & VFS_MS_RDONLY ? " ro 0 0\n" : " rw 0 0\n");
}

static int show_mounts(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;
    vfs_for_each_mount(show_mount, out);
    return 0;
}

static void show_driver(const filesystem_driver_t* driver, void* ctx) {
    pseudofs_out_t* out = ctx;

    pseudofs_puts(out, "nodev\t");
    pseudofs_puts(out, driver->name);
    pseudofs_putc(out, '\n');
}

static int show_filesystems(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;
    vfs_for_each_driver(show_driver, out);
    return 0;
}

void procfs_register_builtin_files(const char* cmdline) {
    int len = cmdline ? strlen(cmdline) : 0;
    if (len > CMDLINE_MAX - 1) len = CMDLINE_MAX - 1;

    memcpy(cmdline_text, cmdline, len);
    cmdline_text[len] = '\0';

    procfs_register_file("cmdline", show_cmdline, 0);
    procfs_register_file("version", show_version, 0);
    procfs_register_file("mounts", show_mounts, 0);
    procfs_register_file("filesystems", show_filesystems, 0);
}
