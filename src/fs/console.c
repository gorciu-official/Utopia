#include <types.h>

#include <drivers/keyboard.h>
#include <fs/console.h>
#include <fs/filesystem.h>
#include <lib/screen.h>

#define CONSOLE_POLLIN  0x001
#define CONSOLE_POLLOUT 0x004

static int console_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)node; (void)offset;

    int n = keyboard_read((char*)buffer, size);
    *bytes_read = n > 0 ? (uint64_t)n : 0;
    return n < 0 ? n : 0;
}

static int console_write(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)node; (void)offset;

    user_print((char*)buffer, size);
    *bytes_written = size;
    return 0;
}

static short console_poll(vnode_t* node, short events) {
    (void)node;
    return events & (CONSOLE_POLLIN | CONSOLE_POLLOUT);
}

static const vnode_ops_t console_ops = {
    .read = console_read,
    .write = console_write,
    .poll = console_poll,
};

static vnode_t console_node = { .ops = &console_ops, .type = VNODE_TYPE_FILE };

vnode_t* console_vnode(void) {
    return &console_node;
}

bool vnode_is_console(const vnode_t* node) {
    return node == &console_node;
}
