#include <fs/devtmpfs.h>
#include <fs/console.h>
#include <lib/screen.h>
#include <lib/string.h>
#include <mm/pmm.h>

#include "devices.h"

static int read_eof(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)node; (void)buffer; (void)size; (void)offset;
    *bytes_read = 0;
    return 0;
}

static int read_zeroes(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)node; (void)offset;
    memset(buffer, 0, size);
    *bytes_read = size;
    return 0;
}

static int write_discard(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)node; (void)buffer; (void)offset;
    *bytes_written = size;
    return 0;
}

static int write_screen(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)node; (void)offset;
    user_print((char*)buffer, size);
    *bytes_written = size;
    return 0;
}

static const vnode_ops_t kmsg_ops = { .read = read_eof,     .write = write_screen };
static const vnode_ops_t null_ops = { .read = read_eof,     .write = write_discard };
static const vnode_ops_t zero_ops = { .read = read_zeroes,  .write = write_discard };

static vnode_t kmsg_node = { .ops = &kmsg_ops, .type = VNODE_TYPE_FILE };
static vnode_t null_node = { .ops = &null_ops, .type = VNODE_TYPE_FILE };
static vnode_t zero_node = { .ops = &zero_ops, .type = VNODE_TYPE_FILE };

void devtmpfs_register_builtin_devices(void) {
    devtmpfs_register("console", console_vnode());
    devtmpfs_register("kmsg", &kmsg_node);
    devtmpfs_register("null", &null_node);
    devtmpfs_register("zero", &zero_node);
}
