#pragma once

#include <types.h>
#include <constants.h>

extern void framebuffer_init(
    uintptr_t addr,
    uint32_t width, uint32_t height,
    uint32_t pitch, uint8_t  bpp
);

typedef struct {
    uint8_t magic[2];
    uint8_t mode;
    uint8_t charsize;
} __attribute__((packed)) psf1_header_t;

extern void      framebuffer_flush(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
extern void      framebuffer_putchar(char c, uint32_t fg, uint32_t bg);
extern void      framebuffer_delchar(void);
extern void      framebuffer_putpixel(uint32_t x, uint32_t y, uint32_t color);
extern void      framebuffer_printstr(char* str, uint32_t fg, uint32_t bg);
extern uint32_t* framebuffer_get_addr();
extern uint32_t  framebuffer_get_pitch();
extern uint32_t  framebuffer_get_width();
extern uint32_t  framebuffer_get_height();
extern void      framebuffer_enable_backbuffer();
extern void      framebuffer_switch_font(psf1_header_t* font, uintptr_t size);
extern uint32_t  framebuffer_font_height(void);

typedef struct {
    uint8_t red_shift,   red_size;
    uint8_t green_shift, green_size;
    uint8_t blue_shift,  blue_size;
} framebuffer_format_t;

extern void      framebuffer_set_format(uint8_t red_shift, uint8_t red_size,
                                        uint8_t green_shift, uint8_t green_size,
                                        uint8_t blue_shift, uint8_t blue_size);
extern void      framebuffer_get_format(framebuffer_format_t* out);
extern uint8_t   framebuffer_get_bpp(void);
extern uint64_t  framebuffer_get_phys(void);

extern void      framebuffer_set_graphics(bool on, uint32_t owner_pid);
extern void      framebuffer_release_graphics(uint32_t pid);
extern bool      framebuffer_is_graphics(void);

extern void      fbdev_register(void);
extern uint32_t  framebuffer_font_width(void);
