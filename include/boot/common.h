#pragma once

#include <types.h>

typedef struct {
    struct {
        uintptr_t font_size;
        char*     font_addr;
        uintptr_t initramfs_size;
        char*     initramfs_addr;
    } modules;
    struct {
        uintptr_t addr;
        uint8_t   bpp;
        uint32_t  width;
        uint32_t  height;
        uint32_t  pitch;
        /* channel layout reported by the bootloader (all zero = unknown) */
        uint8_t   red_shift,   red_size;
        uint8_t   green_shift, green_size;
        uint8_t   blue_shift,  blue_size;
    } framebuffer;
    void* plain_mbd;
    char* cmdline;
} common_boot_structure_t;
