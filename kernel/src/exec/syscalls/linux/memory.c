#include <config.h>
#include <arch/common.h>

#include <fs/filesystem.h>

#include <lib/screen.h>

#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/user.h>
#include <mm/vma.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

static uint64_t page_align_up(uint64_t value) {
    return (value + 0xFFFULL) & ~0xFFFULL;
}

static int grow_process_brk(process_t* process, uint64_t new_break) {
    uint64_t old_end = page_align_up(process->brk_current);
    uint64_t new_end = page_align_up(new_break);

    for (uint64_t addr = old_end; addr < new_end; addr += 0x1000) {
        uint64_t* page = pt_pool_alloc();
        if (!page) return -1;
        uint64_t phys = hhdm_virt_to_phys(page);

        if (map_page_4k(process->page_table, addr, phys, VMF_USER | VMF_WRITE) != 0) {
            free(page);
            return -1;
        }
        // released when the process exits or execs
        if (vm_page_list_add(&process->owned_pages, page) != 0) return -1;
    }

    return 0;
}

static syscall_result_t do_brk(syscall_regs_t* regs, process_t* process, thread_t* thread) {
    (void)thread;

    uint64_t requested_break = regs->arg1;

    if (!process) {
        return SCRC(-ENOSYS);
    }

    if (requested_break == 0) {
        return SCRC(process->brk_current);
    }

    if (requested_break < process->brk_start || requested_break >= USER_HEAP_MAX) {
        return SCRC(process->brk_current);
    }

    if (requested_break > process->brk_current && grow_process_brk(process, requested_break) != 0) {
        return SCRC(process->brk_current);
    }

    process->brk_current = requested_break;
    return SCRC(process->brk_current);
}

#define MM_USER_LIMIT     (1ULL << USER_VA_BITS)
#define MM_MIN_ADDR       0x10000ULL
#define MM_MMAP_LIMIT     (USER_STACK_TOP - USER_STACK_SIZE)
#define MM_PAGE           0x1000ULL
#define MM_MAX_PLACEMENT_TRIES 64

static vm_flags_t mm_prot_to_flags(uint64_t prot) {
    vm_flags_t flags = VMF_USER;
    if (prot & PROT_WRITE) flags |= VMF_WRITE;
    if (prot & PROT_EXEC)  flags |= VMF_EXEC;
    return flags;
}

static bool mm_range_is_unmapped(process_t* process, uint64_t va, uint64_t pages) {
    if (vma_overlaps(&process->vmas, va, va + pages * MM_PAGE))
        return false;

    for (uint64_t i = 0; i < pages; i++) {
        if (vm_user_to_kernel(process->page_table, va + i * MM_PAGE))
            return false;
    }
    return true;
}

static void mm_release_range(process_t* process, uint64_t va, uint64_t pages) {
    for (uint64_t i = 0; i < pages; i++) {
        uint64_t addr = va + i * MM_PAGE;
        void* kpage = vm_user_to_kernel(process->page_table, addr);
        if (!kpage) continue;

        unmap_page_4k(process->page_table, addr);
        if (vm_page_list_remove(&process->owned_pages, kpage))
            free(kpage);
    }
}

static int mm_unmap_range(process_t* process, uint64_t va, uint64_t pages) {
    if (vma_remove_range(&process->vmas, va, va + pages * MM_PAGE) != 0)
        return -ENOMEM;

    mm_release_range(process, va, pages);
    return 0;
}

static int mm_populate_anonymous(process_t* process, uint64_t va, uint64_t pages, vm_flags_t pflags) {
    for (uint64_t i = 0; i < pages; i++) {
        uint64_t addr = va + i * MM_PAGE;

        uint64_t* page = pt_pool_alloc();
        if (!page) goto oom;

        if (vm_page_list_add(&process->owned_pages, page) != 0) {
            free(page);
            goto oom;
        }

        if (map_page_4k(process->page_table, addr, hhdm_virt_to_phys(page), pflags) != 0) {
            vm_page_list_remove(&process->owned_pages, page);
            free(page);
            goto oom;
        }
    }
    return 0;

oom:
    mm_release_range(process, va, pages);
    return -ENOMEM;
}

static int mm_pick_address(process_t* process, uint64_t hint, uint64_t flags,
                           uint64_t size, uint64_t* out, bool* bump) {
    uint64_t pages = size / MM_PAGE;
    *bump = false;

    if (flags & (MAP_FIXED | MAP_FIXED_NOREPLACE)) {
        if (hint & (MM_PAGE - 1)) return -EINVAL;
        if (hint < MM_MIN_ADDR || !user_range_ok(hint, size)) return -ENOMEM;
        if ((flags & MAP_FIXED_NOREPLACE) && !mm_range_is_unmapped(process, hint, pages))
            return -EEXIST;
        *out = hint;
        return 0;
    }

    if (hint) {
        uint64_t aligned = (hint + (MM_PAGE - 1)) & ~(MM_PAGE - 1);
        if (aligned >= hint && aligned >= MM_MIN_ADDR && aligned < MM_MMAP_LIMIT &&
            size <= MM_MMAP_LIMIT - aligned &&
            mm_range_is_unmapped(process, aligned, pages)) {
            *out = aligned;
            return 0;
        }
    }

    uint64_t cur = process->mmap_current;
    for (int attempt = 0; attempt < MM_MAX_PLACEMENT_TRIES; attempt++) {
        if (cur < MM_MIN_ADDR || size > MM_MMAP_LIMIT || cur > MM_MMAP_LIMIT - size)
            return -ENOMEM;
        if (mm_range_is_unmapped(process, cur, pages)) {
            *out = cur;
            *bump = true;
            return 0;
        }
        cur += size;
    }
    return -ENOMEM;
}

static int mm_map_lazy_file(process_t* process, uint64_t va, uint64_t pages,
                            vm_flags_t pflags, vnode_t* node, uint64_t offset) {
    if (vma_insert(&process->vmas, va, va + pages * MM_PAGE, pflags, node, offset) != 0)
        return -ENOMEM;
    return 0;
}

static int mm_map_phys_range(process_t* process, uint64_t va, uint64_t pages,
                             vm_flags_t pflags, uint64_t phys) {
    for (uint64_t i = 0; i < pages; i++) {
        if (map_page_4k(process->page_table, va + i * MM_PAGE,
                        phys + i * MM_PAGE, pflags | VMF_DEVICE) != 0) {
            mm_release_range(process, va, i);
            return -ENOMEM;
        }
    }
    return 0;
}

static syscall_result_t do_mmap(syscall_regs_t* regs, process_t* process, thread_t* thread) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    uint64_t addr   = regs->arg1;
    uint64_t length = regs->arg2;
    uint64_t prot   = regs->arg3;
    uint64_t flags  = regs->arg4;
    int      fd     = (int)regs->arg5;
    uint64_t offset = regs->arg6;

    if (length == 0) return SCRC(-EINVAL);
    if (prot & ~(uint64_t)(PROT_READ | PROT_WRITE | PROT_EXEC)) return SCRC(-EINVAL);

    uint64_t type = flags & MAP_TYPE_MASK;
    if (type != MAP_SHARED && type != MAP_PRIVATE && type != 3 /* SHARED_VALIDATE */)
        return SCRC(-EINVAL);

    if (length > MM_USER_LIMIT) return SCRC(-ENOMEM);
    uint64_t alloc_size = (length + (MM_PAGE - 1)) & ~(MM_PAGE - 1);
    uint64_t pages = alloc_size / MM_PAGE;

    vnode_t* node = NULL;
    bool device_map = false;
    uint64_t device_phys = 0;
    if (!(flags & MAP_ANONYMOUS)) {
        if (offset & (MM_PAGE - 1)) return SCRC(-EINVAL);
        if (offset > ~0ULL - alloc_size) return SCRC(-EINVAL);
        if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used || !process->fds[fd].vnode)
            return SCRC(-EBADF);

        node = process->fds[fd].vnode;
        if (node->type == VNODE_TYPE_DIR || node->type == VNODE_TYPE_FIFO || node->type == VNODE_TYPE_SOCKET || !node->ops || !node->ops->read)
            return SCRC(-ENODEV);

        if (node->ops->mmap) {
            if (prot & PROT_EXEC) return SCRC(-EACCES);

            int merr = node->ops->mmap(node, offset, alloc_size, &device_phys);
            if (merr) return SCRC(merr);
            device_map = true;
        }
    }

    uint64_t target;
    bool bump;
    int err = mm_pick_address(process, addr, flags, alloc_size, &target, &bump);
    if (err) return SCRC(err);

    dprintk("mmap", "addr=%p len=%p prot=%p flags=%p fd=%d offset=%p -> %p",
        addr, length, prot, flags, fd, offset, target);

    vm_flags_t pflags = mm_prot_to_flags(prot);

    if (flags & MAP_FIXED) {
        err = mm_unmap_range(process, target, pages);
        if (err) return SCRC(err);
    }

    if (device_map)
        err = mm_map_phys_range(process, target, pages, pflags, device_phys);
    else if (node)
        err = mm_map_lazy_file(process, target, pages, pflags, node, offset);
    else
        err = mm_populate_anonymous(process, target, pages, pflags);
    if (err) return SCRC(err);

    if (bump) process->mmap_current = target + alloc_size;
    return SCRC(target);
}

static bool mm_range_is_mapped(process_t* process, uint64_t va, uint64_t pages) {
    for (uint64_t i = 0; i < pages; i++) {
        uint64_t addr = va + i * MM_PAGE;
        if (!vm_user_to_kernel(process->page_table, addr) && !vma_find(&process->vmas, addr))
            return false;
    }
    return true;
}

static int mm_protect_present_pages(process_t* process, uint64_t va, uint64_t pages, vm_flags_t pflags) {
    for (uint64_t i = 0; i < pages; i++) {
        uint64_t addr = va + i * MM_PAGE;
        if (!vm_user_to_kernel(process->page_table, addr)) continue;

        if (protect_page_4k(process->page_table, addr, pflags) != 0)
            return -ENOMEM;
    }
    return 0;
}

static syscall_result_t do_mprotect(syscall_regs_t* regs, process_t* process, thread_t* thread) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    uint64_t addr   = regs->arg1;
    uint64_t length = regs->arg2;
    uint64_t prot   = regs->arg3;

    dprintk("Syscall", "mprotect called with addr=%p length=%p prot=%p", addr, length, prot);

    if (addr & (MM_PAGE - 1)) return SCRC(-EINVAL);
    if (prot & ~(uint64_t)(PROT_READ | PROT_WRITE | PROT_EXEC)) return SCRC(-EINVAL);
    if (length == 0) return SCRC(0);
    if (length > MM_USER_LIMIT) return SCRC(-ENOMEM);

    uint64_t aligned_len = (length + (MM_PAGE - 1)) & ~(MM_PAGE - 1);
    if (!user_range_ok(addr, aligned_len)) return SCRC(-ENOMEM);
    uint64_t pages = aligned_len / MM_PAGE;

    if (!mm_range_is_mapped(process, addr, pages))
        return SCRC(-ENOMEM);

    vm_flags_t pflags = mm_prot_to_flags(prot);

    if (vma_protect_range(&process->vmas, addr, addr + aligned_len, pflags) != 0)
        return SCRC(-ENOMEM);

    if (mm_protect_present_pages(process, addr, pages, pflags) != 0)
        return SCRC(-ENOMEM);

    return SCRC(0);
}

static syscall_result_t do_munmap(syscall_regs_t* regs, process_t* process, thread_t* thread) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    uint64_t addr   = regs->arg1;
    uint64_t length = regs->arg2;

    dprintk("Syscall", "munmap called with addr=%p length=%p", addr, length);

    if (addr & (MM_PAGE - 1)) return SCRC(-EINVAL);
    if (length == 0 || length > MM_USER_LIMIT) return SCRC(-EINVAL);

    uint64_t aligned_len = (length + (MM_PAGE - 1)) & ~(MM_PAGE - 1);
    if (!user_range_ok(addr, aligned_len)) return SCRC(-EINVAL);

    return SCRC(mm_unmap_range(process, addr, aligned_len / MM_PAGE));
}

static unsigned long mm_lock(process_t* process) {
    unsigned long irq = arch_save_interrupts();
    if (process) spinlock_acquire(&process->mm_lock);
    return irq;
}

static void mm_unlock(process_t* process, unsigned long irq) {
    if (process) spinlock_release(&process->mm_lock);
    arch_restore_interrupts(irq);
}

#define DEFINE_MM_SYSCALL(name)                                     \
    SYSCALL_DEFINE_LINUX(name) {                                    \
        unsigned long irq = mm_lock(process);                       \
        syscall_result_t res = do_##name(regs, process, thread);    \
        mm_unlock(process, irq);                                    \
        return res;                                                 \
    }

DEFINE_MM_SYSCALL(brk)
DEFINE_MM_SYSCALL(mmap)
DEFINE_MM_SYSCALL(mprotect)
DEFINE_MM_SYSCALL(munmap)

#endif
