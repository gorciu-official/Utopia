#pragma once

#include <types.h>
#include <arch/memory.h>

struct vnode;

typedef struct vm_area {
    uint64_t start;
    uint64_t end;
    vm_flags_t flags;
    struct vnode* file;
    uint64_t file_offset;
    struct vm_area* next;
} vm_area_t;

typedef struct {
    vm_area_t* head;
} vm_area_list_t;

vm_area_t* vma_find(const vm_area_list_t* list, uint64_t addr);
bool vma_overlaps(const vm_area_list_t* list, uint64_t start, uint64_t end);

int vma_insert(vm_area_list_t* list, uint64_t start, uint64_t end, vm_flags_t flags,
               struct vnode* file, uint64_t file_offset);
int vma_remove_range(vm_area_list_t* list, uint64_t start, uint64_t end);
int vma_protect_range(vm_area_list_t* list, uint64_t start, uint64_t end, vm_flags_t flags);

int vma_clone(vm_area_list_t* dst, const vm_area_list_t* src);
void vma_free_all(vm_area_list_t* list);
