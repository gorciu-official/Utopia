#include <fs/procfs.h>
#include <exec/process.h>

#include "internal.h"

#define PID_LIST_MAX MAX_PROCESSES

static bool parse_pid(const char* name, uint32_t* pid) {
    uint64_t value = 0;
    int digits = 0;

    for (; *name; name++) {
        if (*name < '0' || *name > '9' || ++digits > 9) return false;
        value = value * 10 + (uint64_t)(*name - '0');
    }

    *pid = (uint32_t)value;
    return digits > 0;
}

void procfs_format_u64(char* out, uint64_t value) {
    char digits[21];
    int i = sizeof(digits) - 1;

    digits[i] = '\0';
    do {
        digits[--i] = '0' + value % 10;
        value /= 10;
    } while (value);

    while ((*out++ = digits[i++]));
}

static bool pid_exists(pseudofs_node_t* dir, const char* name) {
    (void)dir;

    uint32_t pid;
    process_info_t info;
    return parse_pid(name, &pid) && process_get_info(pid, &info);
}

static void sort_pids(uint32_t* pids, int count) {
    for (int i = 1; i < count; i++) {
        uint32_t value = pids[i];
        int j = i - 1;

        while (j >= 0 && pids[j] > value) {
            pids[j + 1] = pids[j];
            j--;
        }
        pids[j + 1] = value;
    }
}

static int list_pids(pseudofs_node_t* dir, uint64_t index, char* name, size_t capacity) {
    (void)dir;
    (void)capacity;

    uint32_t pids[PID_LIST_MAX];
    int count = process_list_pids(pids, PID_LIST_MAX);

    if (index >= (uint64_t)count) return -1;

    sort_pids(pids, count);
    procfs_format_u64(name, pids[index]);
    return 0;
}

static int show_comm(pseudofs_out_t* out, pseudofs_node_t* node) {
    process_info_t info;
    if (!process_get_info((uint32_t)(uintptr_t)node->ctx, &info)) return -VFS_ENOENT;

    pseudofs_puts(out, info.name);
    pseudofs_putc(out, '\n');
    return 0;
}

static void put_field(pseudofs_out_t* out, const char* key, uint64_t value) {
    pseudofs_puts(out, key);
    pseudofs_put_u64(out, value);
    pseudofs_putc(out, '\n');
}

static int show_status(pseudofs_out_t* out, pseudofs_node_t* node) {
    process_info_t info;
    if (!process_get_info((uint32_t)(uintptr_t)node->ctx, &info)) return -VFS_ENOENT;

    pseudofs_puts(out, "Name:\t");
    pseudofs_puts(out, info.name);
    pseudofs_puts(out, info.zombie ? "\nState:\tZ (zombie)\n" : "\nState:\tR (running)\n");
    put_field(out, "Pid:\t", info.pid);
    put_field(out, "PPid:\t", info.ppid);
    put_field(out, "FDSize:\t", info.open_fds);
    return 0;
}

static void populate_pid(pseudofs_node_t* node) {
    uint32_t pid;
    if (!parse_pid(node->name, &pid)) return;

    pseudofs_add_file(node, "comm", show_comm, 0, (void*)(uintptr_t)pid);
    pseudofs_add_file(node, "status", show_status, 0, (void*)(uintptr_t)pid);
    procfs_register_fd_directory(node, pid);
}

static const pseudofs_dynamic_t pid_directories = {
    .exists = pid_exists,
    .list = list_pids,
    .populate = populate_pid
};

void procfs_register_pid_directories(pseudofs_node_t* root) {
    pseudofs_set_dynamic(root, &pid_directories);
}
