#include <types.h>
#include <arch/common.h>
#include <fs/filesystem.h>
#include <exec/process.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/vma.h>
#include <mm/fault.h>

#define FAULT_PAGE_SIZE 0x1000ULL

static bool area_allows(const vm_area_t* area, bool write, bool exec) {
    if (write && !(area->flags & VMF_WRITE)) return false;
    if (exec && !(area->flags & VMF_EXEC)) return false;
    return true;
}

static int fill_from_file(const vm_area_t* area, uint64_t page_va, void* page) {
    vnode_t* file = area->file;
    if (!file) return 0;

    uint64_t file_off = area->file_offset + (page_va - area->start);
    if (file_off >= file->size) return 0;

    uint64_t want = file->size - file_off;
    if (want > FAULT_PAGE_SIZE) want = FAULT_PAGE_SIZE;

    uint64_t got = 0;
    return file->ops->read(file, page, want, file_off, &got);
}

static int map_owned_page(process_t* proc, uint64_t page_va, vm_flags_t flags, void* page) {
    if (vm_page_list_add(&proc->owned_pages, page) != 0) return -1;
    if (map_page_4k(proc->page_table, page_va, hhdm_virt_to_phys(page), flags) == 0) return 0;

    vm_page_list_remove(&proc->owned_pages, page);
    return -1;
}

static int populate_page(process_t* proc, const vm_area_t* area, uint64_t page_va) {
    uint64_t* page = pt_pool_alloc();
    if (!page) return -1;

    if (fill_from_file(area, page_va, page) == 0 &&
        map_owned_page(proc, page_va, area->flags, page) == 0)
        return 0;

    free(page);
    return -1;
}

static int fault_in_locked(process_t* proc, uint64_t addr, bool write, bool exec) {
    if (!proc || !proc->page_table) return -1;

    vm_area_t* area = vma_find(&proc->vmas, addr);
    if (!area || !area_allows(area, write, exec)) return -1;

    uint64_t page_va = addr & ~(FAULT_PAGE_SIZE - 1);
    // a sibling thread may have populated it first
    if (vm_user_to_kernel(proc->page_table, page_va)) return proc->live_threads > 1 ? 0 : -1;

    return populate_page(proc, area, page_va);
}

int vm_fault_in(process_t* proc, uint64_t addr, bool write, bool exec) {
    if (!proc) return -1;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&proc->mm_lock);
    int result = fault_in_locked(proc, addr, write, exec);
    spinlock_release(&proc->mm_lock);
    arch_restore_interrupts(irq);
    return result;
}
