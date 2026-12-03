#include <types.h>
#include <fs/filesystem.h>
#include <mm/pmm.h>
#include <mm/vma.h>

static void vma_file_ref(vnode_t* file) {
    if (file && file->ops && file->ops->ref)
        file->ops->ref(file);
}

static void vma_file_release(vnode_t* file) {
    if (file && file->ops && file->ops->release)
        file->ops->release(file);
}

static void vma_destroy(vm_area_t* area) {
    vma_file_release(area->file);
    free(area);
}

static vm_area_t* vma_create(uint64_t start, uint64_t end, vm_flags_t flags,
                             vnode_t* file, uint64_t file_offset) {
    vm_area_t* area = malloc(sizeof(vm_area_t));
    if (!area) return NULL;

    area->start = start;
    area->end = end;
    area->flags = flags;
    area->file = file;
    area->file_offset = file_offset;
    area->next = NULL;
    vma_file_ref(file);
    return area;
}

vm_area_t* vma_find(const vm_area_list_t* list, uint64_t addr) {
    for (vm_area_t* area = list->head; area && area->start <= addr; area = area->next) {
        if (addr < area->end) return area;
    }
    return NULL;
}

bool vma_overlaps(const vm_area_list_t* list, uint64_t start, uint64_t end) {
    for (vm_area_t* area = list->head; area && area->start < end; area = area->next) {
        if (area->end > start) return true;
    }
    return false;
}

int vma_insert(vm_area_list_t* list, uint64_t start, uint64_t end, vm_flags_t flags,
               vnode_t* file, uint64_t file_offset) {
    vm_area_t* area = vma_create(start, end, flags, file, file_offset);
    if (!area) return -1;

    vm_area_t** link = &list->head;
    while (*link && (*link)->start < start)
        link = &(*link)->next;

    area->next = *link;
    *link = area;
    return 0;
}

static int vma_split_at(vm_area_list_t* list, uint64_t addr) {
    vm_area_t* area = vma_find(list, addr);
    if (!area || area->start == addr) return 0;

    uint64_t tail_offset = area->file_offset + (addr - area->start);
    vm_area_t* tail = vma_create(addr, area->end, area->flags, area->file, tail_offset);
    if (!tail) return -1;

    tail->next = area->next;
    area->next = tail;
    area->end = addr;
    return 0;
}

static int vma_split_range(vm_area_list_t* list, uint64_t start, uint64_t end) {
    if (vma_split_at(list, start) != 0) return -1;
    return vma_split_at(list, end);
}

int vma_remove_range(vm_area_list_t* list, uint64_t start, uint64_t end) {
    if (vma_split_range(list, start, end) != 0) return -1;

    vm_area_t** link = &list->head;
    while (*link && (*link)->start < end) {
        vm_area_t* area = *link;
        if (area->start < start) {
            link = &area->next;
            continue;
        }
        *link = area->next;
        vma_destroy(area);
    }
    return 0;
}

int vma_protect_range(vm_area_list_t* list, uint64_t start, uint64_t end, vm_flags_t flags) {
    if (vma_split_range(list, start, end) != 0) return -1;

    for (vm_area_t* area = list->head; area && area->start < end; area = area->next) {
        if (area->start >= start) area->flags = flags;
    }
    return 0;
}

void vma_free_all(vm_area_list_t* list) {
    vm_area_t* area = list->head;
    while (area) {
        vm_area_t* next = area->next;
        vma_destroy(area);
        area = next;
    }
    list->head = NULL;
}

int vma_clone(vm_area_list_t* dst, const vm_area_list_t* src) {
    vm_area_t** link = &dst->head;

    for (vm_area_t* area = src->head; area; area = area->next) {
        vm_area_t* copy = vma_create(area->start, area->end, area->flags, area->file, area->file_offset);
        if (!copy) {
            vma_free_all(dst);
            return -1;
        }
        *link = copy;
        link = &copy->next;
    }
    return 0;
}
