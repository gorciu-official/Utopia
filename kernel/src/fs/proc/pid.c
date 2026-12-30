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

static void put_state(pseudofs_out_t* out, const process_info_t* info) {
    pseudofs_putc(out, info->zombie ? 'Z' : 'R');
}

static int show_status(pseudofs_out_t* out, pseudofs_node_t* node) {
    process_info_t info;
    if (!process_get_info((uint32_t)(uintptr_t)node->ctx, &info)) return -VFS_ENOENT;

    pseudofs_puts(out, "Name:\t");
    pseudofs_puts(out, info.name);
    pseudofs_puts(out, "\nState:\t");
    put_state(out, &info);
    pseudofs_puts(out, info.zombie ? " (zombie)\n" : " (running)\n");
    put_field(out, "Tgid:\t", info.pid);
    put_field(out, "Pid:\t", info.pid);
    put_field(out, "PPid:\t", info.ppid);
    pseudofs_puts(out, "TracerPid:\t0\n");
    pseudofs_puts(out, "Uid:\t0\t0\t0\t0\n");
    pseudofs_puts(out, "Gid:\t0\t0\t0\t0\n");
    put_field(out, "FDSize:\t", info.open_fds);
    put_field(out, "Threads:\t", info.threads);
    return 0;
}

static void put_column(pseudofs_out_t* out, uint64_t value) {
    pseudofs_putc(out, ' ');
    pseudofs_put_u64(out, value);
}

static void put_zero_columns(pseudofs_out_t* out, int count) {
    while (count--) pseudofs_puts(out, " 0");
}

static int show_stat(pseudofs_out_t* out, pseudofs_node_t* node) {
    process_info_t info;
    if (!process_get_info((uint32_t)(uintptr_t)node->ctx, &info)) return -VFS_ENOENT;

    pseudofs_put_u64(out, info.pid);
    pseudofs_puts(out, " (");
    pseudofs_puts(out, info.name);
    pseudofs_puts(out, ") ");
    put_state(out, &info);
    put_column(out, info.ppid);
    put_column(out, info.pgid);
    put_column(out, info.sid);

    put_zero_columns(out, 1);
    pseudofs_puts(out, " -1");
    put_zero_columns(out, 9);
    put_column(out, 20);
    put_zero_columns(out, 1);
    put_column(out, info.threads);
    put_zero_columns(out, 4);
    pseudofs_puts(out, " 18446744073709551615");
    put_zero_columns(out, 12);
    put_column(out, 17);
    put_zero_columns(out, 14);
    pseudofs_putc(out, '\n');
    return 0;
}

static int show_statm(pseudofs_out_t* out, pseudofs_node_t* node) {
    process_info_t info;
    if (!process_get_info((uint32_t)(uintptr_t)node->ctx, &info)) return -VFS_ENOENT;

    pseudofs_puts(out, "0 0 0 0 0 0 0\n");
    return 0;
}

static int show_cmdline(pseudofs_out_t* out, pseudofs_node_t* node) {
    process_info_t info;
    if (!process_get_info((uint32_t)(uintptr_t)node->ctx, &info)) return -VFS_ENOENT;

    if (info.zombie) return 0;

    pseudofs_puts(out, info.name);
    pseudofs_putc(out, '\0');
    return 0;
}

static int show_cgroup(pseudofs_out_t* out, pseudofs_node_t* node) {
    process_info_t info;
    if (!process_get_info((uint32_t)(uintptr_t)node->ctx, &info)) return -VFS_ENOENT;

    pseudofs_puts(out, "0::/\n");
    return 0;
}

static void populate_pid(pseudofs_node_t* node) {
    uint32_t pid;
    if (!parse_pid(node->name, &pid)) return;

    pseudofs_add_file(node, "comm", show_comm, 0, (void*)(uintptr_t)pid);
    pseudofs_add_file(node, "status", show_status, 0, (void*)(uintptr_t)pid);
    pseudofs_add_file(node, "stat", show_stat, 0, (void*)(uintptr_t)pid);
    pseudofs_add_file(node, "statm", show_statm, 0, (void*)(uintptr_t)pid);
    pseudofs_add_file(node, "cmdline", show_cmdline, 0, (void*)(uintptr_t)pid);
    pseudofs_add_file(node, "cgroup", show_cgroup, 0, (void*)(uintptr_t)pid);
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
