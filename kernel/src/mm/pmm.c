#include <kernel/panic.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <lib/bug.h>
#include <lib/spinlock.h>
#include <boot/limine.h>

#define MEMORY_MAP_MAX_ENTRIES     256

typedef struct heap_block {
    size_t size;
    struct heap_block* next;
    bool free;
} heap_block_t;

typedef enum {
    MEMORY_MAP_USABLE,
    MEMORY_MAP_RESERVED,
    MEMORY_MAP_ACPI_RECLAIMABLE,
    MEMORY_MAP_ACPI_NVS,
    MEMORY_MAP_BAD_MEMORY
} memory_map_entry_type_t;

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};

static memory_map_entry_t memory_map[256];
static int memory_map_entries = 0;
static bool pmm_initialized = false;
static heap_block_t* head = NULL;
static spinlock_t spin = {0};

bool pmm_is_initialized() {
    return pmm_initialized;
}

void memory_init_base() {
    // i decided to init vmm before pretty much anything for some reason,
    // i'll keep this as it works lol
    vmm_init();

    struct limine_memmap_response* response =
        memmap_request.response;

    if (!response)
        panic("Refusing to run without bootloader-provided memory map", NULL);

    if (response->entry_count > MEMORY_MAP_MAX_ENTRIES)
        panic("Bootloader-provided memory map contains too many entries", NULL);

    for (uint64_t i = 0; i < response->entry_count; i++) {
        struct limine_memmap_entry* entry = response->entries[i];

        int type = MEMORY_MAP_RESERVED;

        switch (entry->type) {
            case LIMINE_MEMMAP_USABLE:               type = MEMORY_MAP_USABLE;             break;
            case LIMINE_MEMMAP_ACPI_NVS:             type = MEMORY_MAP_ACPI_NVS;           break;
            case LIMINE_MEMMAP_ACPI_RECLAIMABLE:     type = MEMORY_MAP_ACPI_RECLAIMABLE;   break;
            case LIMINE_MEMMAP_BAD_MEMORY:           type = MEMORY_MAP_BAD_MEMORY;         break;
            case LIMINE_MEMMAP_RESERVED: default:    type = MEMORY_MAP_RESERVED;           break;
        }

        memory_map[memory_map_entries] = (memory_map_entry_t){
            .addr = entry->base, .len = entry->length,
            .type = type
        };

        memory_map_entries++;
    }

    printk(KMT_DEBUG, "PMM", "Parsed %d entries of bootloader-provided memory map");
}

void memory_init() {
    // TODO: do utilization of every ram region, not just single largest
    uint64_t largest_usable_base = 0;
    uint64_t largest_usable_size = 0;

    for (int i = 0; i < memory_map_entries; i++) {
        memory_map_entry_t entry = memory_map[i];

        if (entry.type != MEMORY_MAP_USABLE) continue;
        if (entry.len > largest_usable_size) {
            largest_usable_base = entry.addr;
            largest_usable_size = entry.len;
        }
    }

    if (largest_usable_base == 0 || largest_usable_size == 0)
        panic("No available RAM regions for allocation", NULL);

    // i assume newer limine revisions do not give kernel & modules as usable ???

    head = (heap_block_t*)phys_to_virt(largest_usable_base);
    head->size = largest_usable_size - sizeof(heap_block_t);
    head->next = NULL;
    head->free = true;

    printk(KMT_DEBUG, "PMM", "Using heap at %p (%lu bytes)", head, head->size);

    printk(KMT_DEBUG, "PMM", "Current memory map (%d entries):", memory_map_entries);

    for (int i = 0; i < memory_map_entries; i++) {
        memory_map_entry_t entry = memory_map[i];

        printk(KMT_DEBUG, "PMM", " * [%p-%p] (%lu bytes)", entry.addr, entry.addr + entry.len, entry.len);
    }

    pmm_initialized = true;
}

void* malloc(size_t size) {
    if (!pmm_initialized)
        BUG("Too early malloc() use");

    // this shit is implementation specific damn
    // but still why would you want to do this? this is most certainly
    // a bug, so let's report it. hope it does not break the black box
    // rust runtime
    if (size == 0)
        BUG("Tried to allocate 0 bytes of memory");

    // we need defer from C29
    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&spin);

    size = (size + 7) & ~7; // alignment

    void* result = NULL;
    heap_block_t* curr = head;

    // block searching. some notes for me:
    //
    // this will never overflow into any reserved memory map region, as we made a big heap
    //  block in the largest available region and we are now using it as follows:
    //      - case 1: if size of that block is exactly what we want to allocate then we just
    //                mark it as used
    //      - case 2: if it is larger, then we split it
    //  so generally this is safe, nothing should happen
    while (curr) {
        if (curr->free && curr->size >= size) {
            // this shit checks whether we can make another heap block, because if yes we
            // ain't wasting memory and we split the block. minimum memory the next heap block
            // would have to hold is 16 bytes, 2 ints idk how it should be set, i left it
            // as it was
            if (curr->size >= size + sizeof(heap_block_t) + 16) {
                uint64_t space_of_current_block = sizeof(heap_block_t) + size;

                heap_block_t* next = (heap_block_t*)(
                    (char*)curr + space_of_current_block
                );

                next->size = curr->size - space_of_current_block;
                next->next = curr->next;
                next->free = true;

                curr->size = size;
                curr->next = next;
            }

            curr->free = false;

            result = (char*)curr + sizeof(heap_block_t);
            break;
        }

        // not found, continue searching
        curr = curr->next;
    }

    spinlock_release(&spin);
    arch_restore_interrupts(flags);

    return result;
}

void* calloc(size_t num, size_t size) {
    size_t total_size = num * size;
    void* ptr = malloc(total_size);

    if (ptr != NULL) {
        memset(ptr, 0, total_size);
    }

    return ptr;
}

// TODO: human rewrite from this point on ::::::::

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

void* malloc_aligned(uint64_t alignment, uint64_t size) {
    if (!pmm_initialized)
        BUG("Too early use of malloc_aligned()");

    if (size == 0) return NULL;
    if (alignment < 8) alignment = 8;

    size = (size + 7) & ~7;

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

void* page_alloc(uint64_t pages) {
    return malloc_aligned(4096, 4096 * pages);
}
