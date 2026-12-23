#include <fs/procfs.h>
#include <exec/process.h>
#include <drivers/clock.h>
#include <mm/pmm.h>

#include "internal.h"

#define NS_PER_SEC 1000000000ULL

static void put_kb(pseudofs_out_t* out, const char* key, uint64_t kb) {
    pseudofs_puts(out, key);
    pseudofs_put_u64(out, kb);
    pseudofs_puts(out, " kB\n");
}

static void put_centis(pseudofs_out_t* out, uint64_t ns) {
    uint64_t centis = (ns / (NS_PER_SEC / 100)) % 100;

    pseudofs_put_u64(out, ns / NS_PER_SEC);
    pseudofs_putc(out, '.');
    if (centis < 10) pseudofs_putc(out, '0');
    pseudofs_put_u64(out, centis);
}

static int show_uptime(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;

    uint64_t now = clock_get_ns_time();
    put_centis(out, now);
    pseudofs_puts(out, " 0.00\n");
    return 0;
}

static int show_meminfo(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;

    uint64_t total, free_bytes;
    memory_get_stats(&total, &free_bytes);

    put_kb(out, "MemTotal:       ", total / 1024);
    put_kb(out, "MemFree:        ", free_bytes / 1024);
    put_kb(out, "MemAvailable:   ", free_bytes / 1024);
    put_kb(out, "Buffers:        ", 0);
    put_kb(out, "Cached:         ", 0);
    put_kb(out, "SwapCached:     ", 0);
    put_kb(out, "SwapTotal:      ", 0);
    put_kb(out, "SwapFree:       ", 0);
    put_kb(out, "Shmem:          ", 0);
    put_kb(out, "Slab:           ", 0);
    return 0;
}

static int show_loadavg(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;

    uint32_t pids[MAX_PROCESSES];
    int count = process_list_pids(pids, MAX_PROCESSES);

    pseudofs_puts(out, "0.00 0.00 0.00 1/");
    pseudofs_put_u64(out, count > 0 ? (uint64_t)count : 1);
    pseudofs_putc(out, ' ');
    pseudofs_put_u64(out, process_last_pid());
    pseudofs_putc(out, '\n');
    return 0;
}

static int show_stat(pseudofs_out_t* out, pseudofs_node_t* node) {
    (void)node;

    pseudofs_puts(out, "cpu  0 0 0 0 0 0 0 0 0 0\n");
    pseudofs_puts(out, "cpu0 0 0 0 0 0 0 0 0 0 0\n");
    pseudofs_puts(out, "intr 0\nctxt 0\nbtime 0\n");
    pseudofs_puts(out, "processes ");
    pseudofs_put_u64(out, process_last_pid());
    pseudofs_puts(out, "\nprocs_running 1\nprocs_blocked 0\n");
    return 0;
}

void procfs_register_system_files(void) {
    procfs_register_file("uptime", show_uptime, 0);
    procfs_register_file("meminfo", show_meminfo, 0);
    procfs_register_file("loadavg", show_loadavg, 0);
    procfs_register_file("stat", show_stat, 0);
}
