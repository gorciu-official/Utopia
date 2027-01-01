#pragma once

#include <types.h>

typedef struct {
    uint64_t addr;
    uint64_t len;
    uint32_t type;
} memory_map_entry_t;

void* malloc(size_t size);
void* calloc(size_t count, size_t size);
void free(void* ptr);

void* phys_to_virt(uint64_t phys);
uintptr_t hhdm_virt_to_phys(void* addr);
uintptr_t kernel_virt_to_phys(void* addr);

uintptr_t kernel_page_table_phys(void);

void* page_alloc(uint64_t pages);
void memory_get_stats(uint64_t* total_bytes, uint64_t* free_bytes);
uint64_t* pt_pool_alloc(void);

#if BOOTLOADER == BOOTLOADER_CODE_LIMINE
extern uint64_t* page_table_l4;
#else
extern uint64_t page_table_l4[];
#endif

extern void* memset(void* dest, int val, size_t n);
extern void* memcpy(void* dest, const void* src, size_t n);
extern int memcmp(const void* a, const void* b, size_t n);
extern void* memmove(void *dst, const void *src, size_t n);

bool pmm_is_initialized(void);
void memory_init_base();
void memory_init();
