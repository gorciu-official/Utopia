#include <types.h>
#include <constants.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <lib/screen.h>
#include <lib/spinlock.h>
#include <lib/bug.h>
#include <arch/common.h>

#if BOOTLOADER == BOOTLOADER_CODE_LIMINE
#include <boot/limine.h>
#endif

extern uint8_t _end;

#if BOOTLOADER == BOOTLOADER_CODE_LIMINE
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};
#endif

typedef struct heap_block {
    size_t size;
    struct heap_block* next;
    bool free;
} heap_block_t;

static heap_block_t* head = NULL;
static memory_map_entry_t kernel_memory_map[64];
static uint32_t memory_map_count = 0;
static bool pmm_initialized = false;
static spinlock_t spin = {0};

#if BOOTLOADER == BOOTLOADER_CODE_GRUB
void memory_init_base(multiboot_info_t* mbd) {
    if (!(mbd->flags & MULTIBOOT_FLAG_MMAP)) {
        head = (heap_block_t*)(((uintptr_t)&_end + 4095) & ~4095);

        head->size =
            (128 * 1024 * 1024) - sizeof(heap_block_t);

        head->next = NULL;
        head->free = true;

        kernel_memory_map[0].addr = (uintptr_t)head;
        kernel_memory_map[0].len = head->size;
        kernel_memory_map[0].type = 1;

        memory_map_count = 1;
        return;
    }

    uintptr_t mmap_start = (uintptr_t)phys_to_virt(((uintptr_t)mbd->mmap_addr));
    uintptr_t mmap_end = mmap_start + mbd->mmap_length;

    memory_map_count = 0;

    for (multiboot_memory_map_t* entry = (multiboot_memory_map_t*)mmap_start; (uintptr_t)entry < mmap_end; entry = (multiboot_memory_map_t*) ((uintptr_t)entry +  entry->size +  sizeof(entry->size))) {
        if (memory_map_count >= 64)
            break;

        kernel_memory_map[memory_map_count].addr = entry->addr;
        kernel_memory_map[memory_map_count].len = entry->len;
        kernel_memory_map[memory_map_count].type = entry->type;

        memory_map_count++;
    }

#elif BOOTLOADER == BOOTLOADER_CODE_LIMINE

void memory_init_base(void) {
    vmm_init();

    struct limine_memmap_response* response =
        memmap_request.response;

    if (response == NULL) {
        head = (heap_block_t*)(((uintptr_t)&_end + 4095) & ~4095);

        head->size =
            (128 * 1024 * 1024) - sizeof(heap_block_t);

        head->next = NULL;
        head->free = true;

        kernel_memory_map[0].addr =
            (uintptr_t)head;

        kernel_memory_map[0].len =
            head->size;

        kernel_memory_map[0].type = 1;

        memory_map_count = 1;
        return;
    }

    memory_map_count = 0;

    for (uint64_t i = 0;
         i < response->entry_count;
         i++) {

        struct limine_memmap_entry* entry =
            response->entries[i];

        if (memory_map_count >= 64)
            break;

        kernel_memory_map[memory_map_count].addr = entry->base;
        kernel_memory_map[memory_map_count].len = entry->length;

        uint32_t type = 2;

        if (entry->type == LIMINE_MEMMAP_USABLE) {
            type = 1;
        } else if (entry->type == LIMINE_MEMMAP_RESERVED) {
            type = 2;
        } else if (entry->type == LIMINE_MEMMAP_ACPI_RECLAIMABLE) {
            type = 3;
        } else if (entry->type == LIMINE_MEMMAP_ACPI_NVS) {
            type = 4;
        } else if (entry->type == LIMINE_MEMMAP_BAD_MEMORY) {
            type = 5;
        }

        kernel_memory_map[memory_map_count].type = type;

        memory_map_count++;
    }

#endif

    /*
     * Keep your physical mapping logic.
     *
     * This operates on the E820/Limine map before reservations.
     */
    for (uint32_t i = 0;
         i < memory_map_count;
         i++) {

        if (kernel_memory_map[i].type != 1)
            continue;

        uint64_t region_start =
            kernel_memory_map[i].addr;

        uint64_t region_end =
            region_start +
            kernel_memory_map[i].len;

        if (region_end <= 0x100000000ULL)
            continue;

        if (region_start < 0x100000000ULL)
            region_start = 0x100000000ULL;

        uint64_t map_start =
            region_start & ~0x1FFFFFULL;

        uint64_t map_size =
            ((region_end + 0x1FFFFFULL) &
             ~0x1FFFFFULL) - map_start;

        if (map_physical_range(
                map_start,
                map_size,
                0) != 0) {

            printk(
                KMT_LOG,
                "Memory",
                "Warning: failure in mappping region above 4GB at %p",
                map_start
            );
        }
    }

    printk(KMT_LOG, "Memory", "Memory map initialized with %d E820 entries", memory_map_count);
}

void memory_init(void) {
    uint64_t largest_free_base = 0;
    uint64_t largest_free_size = 0;

    for (uint32_t i = 0;
         i < memory_map_count;
         i++) {

        if (kernel_memory_map[i].type != 1)
            continue;

        if (kernel_memory_map[i].len >
            largest_free_size) {

            largest_free_base =
                kernel_memory_map[i].addr;

            largest_free_size =
                kernel_memory_map[i].len;
        }
    }

    uintptr_t kernel_end =
        ((uintptr_t)&_end + 4095) & ~4095;

    uintptr_t kernel_end_phys =
        kernel_virt_to_phys((void*)kernel_end);

    if (largest_free_base < kernel_end_phys &&
        largest_free_base + largest_free_size >
            kernel_end_phys) {

        largest_free_size -=
            kernel_end_phys - largest_free_base;

        largest_free_base =
            kernel_end_phys;
    }

    head =
        (heap_block_t*)phys_to_virt(
            largest_free_base
        );

    head->size =
        largest_free_size -
        sizeof(heap_block_t);

    head->next = NULL;
    head->free = true;

    printk(
        KMT_LOG, "Memory", "Heap initialized at %p with %lu bytes",
        head, head->size
    );

    printk(
        KMT_LOG, "Memory", "Final memory map (%d entries):",
        memory_map_count
    );

    for (uint32_t i = 0;
         i < memory_map_count;
         i++) {

        const char* type_str = "Unknown";

        switch (kernel_memory_map[i].type) {
            case 1:
                type_str = "Available";
                break;

            case 2:
                type_str = "Reserved";
                break;

            case 3:
                type_str = "ACPI Reclaim";
                break;

            case 4:
                type_str = "NVS";
                break;

            case 5:
                type_str = "Bad";
                break;
        }

        printk(
            KMT_LOG, "Memory",
            "e820: [%p - %p] %s (%lu bytes)",
            kernel_memory_map[i].addr,
            kernel_memory_map[i].addr +
                kernel_memory_map[i].len,
            type_str,
            kernel_memory_map[i].len
        );
    }

    spinlock_init(&spin);
    pmm_initialized = true;
}

int memory_reserve_range(uint64_t reserve_start, uint64_t reserve_end) {
    if (reserve_start >= reserve_end)
        return 0;

    printk(KMT_LOG, "Memory", "Reserving region [%p-%p]", reserve_start, reserve_end);

    for (uint32_t i = 0; i < memory_map_count; i++) {
        if (kernel_memory_map[i].type != 1)
            continue;

        uint64_t region_start = kernel_memory_map[i].addr;
        uint64_t region_end =
            region_start + kernel_memory_map[i].len;

        if (reserve_end <= region_start ||
            reserve_start >= region_end)
            continue;

        if (reserve_start <= region_start &&
            reserve_end >= region_end) {

            kernel_memory_map[i].type = 2;
            continue;
        }

        if (reserve_start <= region_start &&
            reserve_end < region_end) {

            kernel_memory_map[i].addr = reserve_end;
            kernel_memory_map[i].len =
                region_end - reserve_end;

            continue;
        }

        if (reserve_start > region_start &&
            reserve_end >= region_end) {

            kernel_memory_map[i].len =
                reserve_start - region_start;

            continue;
        }

        if (reserve_start > region_start &&
            reserve_end < region_end) {

            if (memory_map_count >= 64) {
                printk(KMT_LOG, "Memory",
                       "ERROR: memory map full while reserving [%p - %p]",
                       reserve_start,
                       reserve_end);
                return -1;
            }

            kernel_memory_map[i].len = reserve_start - region_start;
            kernel_memory_map[memory_map_count].addr = reserve_end;
            kernel_memory_map[memory_map_count].len = region_end - reserve_end;
            kernel_memory_map[memory_map_count].type = 1;
            memory_map_count++;

            continue;
        }
    }

    return 0;
}

void* malloc(size_t size) {
    if (!pmm_initialized)
        BUG("Too early use of malloc()");

    if (size == 0) return NULL;

    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&spin);

    size = (size + 7) & ~7;

    void* result = NULL;
    heap_block_t* curr = head;
    while (curr) {
        if (curr->free && curr->size >= size) {
            if (curr->size >= size + sizeof(heap_block_t) + 16) {
                heap_block_t* next = (heap_block_t*)((uint8_t*)curr + sizeof(heap_block_t) + size);
                next->size = curr->size - size - sizeof(heap_block_t);
                next->next = curr->next;
                next->free = true;

                curr->size = size;
                curr->next = next;
            }
            curr->free = false;
            result = (void*)((uint8_t*)curr + sizeof(heap_block_t));
            break;
        }
        curr = curr->next;
    }

    spinlock_release(&spin);
    arch_restore_interrupts(flags);
    return result;
}

void memory_get_stats(uint64_t* total_bytes, uint64_t* free_bytes) {
    uint64_t total = 0;
    uint64_t available = 0;

    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&spin);

    for (heap_block_t* block = head; block; block = block->next) {
        total += block->size + sizeof(heap_block_t);
        if (block->free) available += block->size;
    }

    spinlock_release(&spin);
    arch_restore_interrupts(flags);

    *total_bytes = total;
    *free_bytes = available;
}

void* calloc(size_t num, size_t size) {
    size_t total_size = num * size;
    void* ptr = malloc(total_size);

    if (ptr != NULL) {
        memset(ptr, 0, total_size);
    }

    return ptr;
}

void free(void* ptr) {
    if (!ptr) return;

    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&spin);

    heap_block_t* block = (heap_block_t*)((uint8_t*)ptr - sizeof(heap_block_t));
    block->free = true;

    heap_block_t* curr = head;
    while (curr) {
        if (curr->free && curr->next && curr->next->free) {
            curr->size += sizeof(heap_block_t) + curr->next->size;
            curr->next = curr->next->next;
        } else {
            curr = curr->next;
        }
    }

    spinlock_release(&spin);
    arch_restore_interrupts(flags);
}

void* page_alloc(uint64_t pages) {
    size_t alignment = 4096;
    size_t size = 4096 * pages;

    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&spin);

    heap_block_t* curr = head;
    void* result = NULL;

    while (curr) {
        if (curr->free) {
            uintptr_t raw_addr = (uintptr_t)curr + sizeof(heap_block_t);
            uintptr_t aligned_addr = (raw_addr + (alignment - 1)) & ~(alignment - 1);
            size_t padding = aligned_addr - raw_addr;

            if (padding != 0 && padding < sizeof(heap_block_t) + 16) {
                aligned_addr += alignment;
                padding += alignment;
            }

            if (curr->size >= size + padding) {
                heap_block_t* target_block = curr;

                if (padding >= sizeof(heap_block_t) + 16) {
                    heap_block_t* aligned_block = (heap_block_t*)(aligned_addr - sizeof(heap_block_t));

                    aligned_block->size = curr->size - padding;
                    aligned_block->next = curr->next;
                    aligned_block->free = false;

                    curr->size = padding - sizeof(heap_block_t);
                    curr->next = aligned_block;
                    curr->free = true;

                    target_block = aligned_block;
                } else {
                    target_block->free = false;
                }

                if (target_block->size >= size + sizeof(heap_block_t) + 16) {
                    heap_block_t* remainder = (heap_block_t*)((uint8_t*)target_block + sizeof(heap_block_t) + size);
                    remainder->size = target_block->size - size - sizeof(heap_block_t);
                    remainder->next = target_block->next;
                    remainder->free = true;

                    target_block->size = size;
                    target_block->next = remainder;
                }

                result = (void*)aligned_addr;
                break;
            }
        }
        curr = curr->next;
    }

    spinlock_release(&spin);
    arch_restore_interrupts(flags);
    return result;
}
