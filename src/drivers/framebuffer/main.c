#include <boot/limine.h>
#include <drivers/framebuffer.h>
#include <lib/screen.h>
#include <mm/pmm.h>
#include <lib/string.h>
#include <arch/common.h>

#include "font.h"

#define PSF1_MAGIC0 0x36
#define PSF1_MAGIC1 0x04

#define PSF1_MODE512 0x01
#define PSF1_MODEHASTAB 0x02

#define FONT_WIDTH 8
#define CURSOR_COORD_LIMIT 0x7FFFFFFF

static psf1_header_t* current_font = (psf1_header_t*)framebuffer_builtin_font;

static uint32_t* fb_addr = NULL;
static uint32_t* backbuffer = NULL;
static uint32_t fb_width = 0;
static uint32_t fb_height = 0;
static uint32_t fb_pitch = 0;
static uint8_t fb_bpp = 0;

static bool serial_used = false;

static framebuffer_format_t fb_format = {
    .red_shift = 16, .red_size = 8,
    .green_shift = 8, .green_size = 8,
    .blue_shift = 0, .blue_size = 8,
};

static volatile bool     gfx_mode = false;
static volatile uint32_t gfx_owner_pid = 0;

static uint32_t cursor_x = 0;
static uint32_t cursor_y = 0;

static bool     cursor_enabled = true;
static bool     cursor_drawn = false;
static uint32_t cursor_drawn_x = 0;
static uint32_t cursor_drawn_y = 0;
static uint32_t cursor_saved_x = 0;
static uint32_t cursor_saved_y = 0;

static uint8_t* draw_target(void) {
    return backbuffer ? (uint8_t*)backbuffer : (uint8_t*)fb_addr;
}

static bool can_draw(void) {
    return fb_addr && (backbuffer || !gfx_mode);
}

static uint32_t pixel_color_mask(void) {
    return (((1u << fb_format.red_size) - 1) << fb_format.red_shift)
         | (((1u << fb_format.green_size) - 1) << fb_format.green_shift)
         | (((1u << fb_format.blue_size) - 1) << fb_format.blue_shift);
}

static void store_pixel(uint8_t* target, uint32_t x, uint32_t y, uint32_t color) {
    if (fb_bpp == 32) {
        *(uint32_t*)(target + y * fb_pitch + x * 4) = color;
        return;
    }

    uint8_t* pixel = target + y * fb_pitch + x * 3;

    pixel[0] = color & 0xFF;
    pixel[1] = (color >> 8) & 0xFF;
    pixel[2] = (color >> 16) & 0xFF;
}

static void invert_pixel(uint8_t* target, uint32_t x, uint32_t y, uint32_t mask) {
    if (fb_bpp == 32) {
        *(uint32_t*)(target + y * fb_pitch + x * 4) ^= mask;
        return;
    }

    uint8_t* pixel = target + y * fb_pitch + x * 3;

    pixel[0] ^= mask & 0xFF;
    pixel[1] ^= (mask >> 8) & 0xFF;
    pixel[2] ^= (mask >> 16) & 0xFF;
}

static void invert_cell(uint32_t x, uint32_t y) {
    uint8_t* target = draw_target();
    uint32_t mask = pixel_color_mask();
    uint32_t font_height = framebuffer_font_height();

    for (uint32_t row = 0; row < font_height; row++)
        for (uint32_t col = 0; col < FONT_WIDTH; col++)
            invert_pixel(target, x + col, y + row, mask);

    if (backbuffer)
        framebuffer_flush(x, y, FONT_WIDTH, font_height);
}

static bool cell_fits(uint32_t x, uint32_t y) {
    return x + FONT_WIDTH <= fb_width && y + framebuffer_font_height() <= fb_height;
}

static void cursor_hide(void) {
    if (!cursor_drawn)
        return;

    invert_cell(cursor_drawn_x, cursor_drawn_y);
    cursor_drawn = false;
}

static void cursor_show(void) {
    if (cursor_drawn || !cursor_enabled || !can_draw() || !cell_fits(cursor_x, cursor_y))
        return;

    invert_cell(cursor_x, cursor_y);

    cursor_drawn = true;
    cursor_drawn_x = cursor_x;
    cursor_drawn_y = cursor_y;
}

static void fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color) {
    if (!can_draw() || x >= fb_width || y >= fb_height)
        return;

    if (x + width > fb_width)
        width = fb_width - x;

    if (y + height > fb_height)
        height = fb_height - y;

    uint8_t* target = draw_target();

    for (uint32_t row = 0; row < height; row++)
        for (uint32_t col = 0; col < width; col++)
            store_pixel(target, x + col, y + row, color);

    if (backbuffer)
        framebuffer_flush(x, y, width, height);
}

static uint32_t cursor_column(void) {
    return cursor_x / FONT_WIDTH;
}

static uint32_t cursor_row(void) {
    return cursor_y / framebuffer_font_height();
}

static uint32_t screen_columns(void) {
    return fb_width / FONT_WIDTH;
}

static uint32_t screen_rows(void) {
    return fb_height / framebuffer_font_height();
}

static uint32_t clamp_u32(int64_t value, uint32_t max) {
    if (value < 0)
        return 0;

    return value > (int64_t)max ? max : (uint32_t)value;
}

void framebuffer_cursor_get(uint32_t* column, uint32_t* row) {
    *column = cursor_column();
    *row = cursor_row();
}

void framebuffer_cursor_set(uint32_t column, uint32_t row) {
    if (!screen_columns() || !screen_rows())
        return;

    cursor_hide();

    cursor_x = clamp_u32(column, screen_columns() - 1) * FONT_WIDTH;
    cursor_y = clamp_u32(row, screen_rows() - 1) * framebuffer_font_height();

    cursor_show();
}

void framebuffer_cursor_move(int32_t columns, int32_t rows) {
    framebuffer_cursor_set(
        clamp_u32((int64_t)cursor_column() + columns, CURSOR_COORD_LIMIT),
        clamp_u32((int64_t)cursor_row() + rows, CURSOR_COORD_LIMIT)
    );
}

void framebuffer_cursor_save(void) {
    cursor_saved_x = cursor_x;
    cursor_saved_y = cursor_y;
}

void framebuffer_cursor_restore(void) {
    framebuffer_cursor_set(
        cursor_saved_x / FONT_WIDTH,
        cursor_saved_y / framebuffer_font_height()
    );
}

void framebuffer_cursor_set_visible(bool visible) {
    if (!visible)
        cursor_hide();

    cursor_enabled = visible;

    cursor_show();
}

void framebuffer_erase_chars(uint32_t count, uint32_t bg) {
    cursor_hide();

    fill_rect(cursor_x, cursor_y, count * FONT_WIDTH, framebuffer_font_height(), bg);

    cursor_show();
}

void framebuffer_erase_line(framebuffer_erase_mode_t mode, uint32_t bg) {
    uint32_t font_height = framebuffer_font_height();
    uint32_t end = cursor_x + FONT_WIDTH;

    cursor_hide();

    if (mode == FRAMEBUFFER_ERASE_TO_END)
        fill_rect(cursor_x, cursor_y, fb_width - cursor_x, font_height, bg);
    else if (mode == FRAMEBUFFER_ERASE_TO_CURSOR)
        fill_rect(0, cursor_y, end, font_height, bg);
    else
        fill_rect(0, cursor_y, fb_width, font_height, bg);

    cursor_show();
}

void framebuffer_erase_display(framebuffer_erase_mode_t mode, uint32_t bg) {
    uint32_t font_height = framebuffer_font_height();

    cursor_hide();

    if (mode == FRAMEBUFFER_ERASE_TO_END)
        fill_rect(0, cursor_y + font_height, fb_width, fb_height, bg);
    else if (mode == FRAMEBUFFER_ERASE_TO_CURSOR)
        fill_rect(0, 0, fb_width, cursor_y, bg);
    else
        fill_rect(0, 0, fb_width, fb_height, bg);

    cursor_show();

    if (mode != FRAMEBUFFER_ERASE_ALL)
        framebuffer_erase_line(mode, bg);
}

uint32_t framebuffer_font_height(void) {
    return current_font->charsize;
}

uint32_t framebuffer_font_width(void) {
    return 8;
}

void framebuffer_switch_font(psf1_header_t* font, uintptr_t size) {
    if (size < sizeof(psf1_header_t))
        return;

    if (font->magic[0] != PSF1_MAGIC0 || font->magic[1] != PSF1_MAGIC1)
        return;

    if (font->charsize == 0)
        return;

    uint32_t glyph_count = (font->mode & PSF1_MODE512) ? 512 : 256;
    uintptr_t glyph_data_size = (uintptr_t)glyph_count * font->charsize;
    uintptr_t required_size = sizeof(psf1_header_t) + glyph_data_size;

    if (size < required_size)
        return;

    current_font = font;

    if (cursor_x >= fb_width)
        cursor_x = 0;

    if (cursor_y >= fb_height)
        cursor_y = 0;

    printk(KMT_LOG, "Framebuffer", "Applied PSF1 font.");
}

void framebuffer_init(
    uintptr_t addr,
    uint32_t width, uint32_t height,
    uint32_t pitch, uint8_t  bpp
) {
    if (!addr)
        return printk(KMT_LOG, "Framebuffer", "No framebuffer information provided by bootloader");

    fb_addr     = (uint32_t*)addr;
    fb_width    = width;
    fb_height   = height;
    fb_pitch    = pitch;
    fb_bpp      = bpp;
}

void framebuffer_set_format(
    uint8_t red_shift, uint8_t red_size,
    uint8_t green_shift, uint8_t green_size,
    uint8_t blue_shift, uint8_t blue_size
) {
    if (!red_size || !green_size || !blue_size)
        return;

    fb_format.red_shift   = red_shift;   fb_format.red_size   = red_size;
    fb_format.green_shift = green_shift; fb_format.green_size = green_size;
    fb_format.blue_shift  = blue_shift;  fb_format.blue_size  = blue_size;
}

void framebuffer_get_format(framebuffer_format_t* out) {
    *out = fb_format;
}

uint8_t framebuffer_get_bpp(void) {
    return fb_bpp;
}

uint64_t framebuffer_get_phys(void) {
    return fb_addr ? (uint64_t)hhdm_virt_to_phys(fb_addr) : 0;
}

bool framebuffer_is_graphics(void) {
    return gfx_mode;
}

void framebuffer_set_graphics(bool on, uint32_t owner_pid) {
    if (on) {
        gfx_owner_pid = owner_pid;
        gfx_mode = true;

        if (!backbuffer)
            cursor_drawn = false;

        return;
    }

    if (!gfx_mode)
        return;

    gfx_mode = false;
    gfx_owner_pid = 0;

    framebuffer_flush(0, 0, fb_width, fb_height);
}

void framebuffer_release_graphics(uint32_t pid) {
    if (gfx_mode && gfx_owner_pid == pid)
        framebuffer_set_graphics(false, 0);
}

void framebuffer_flush(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    if (!fb_addr || !backbuffer || gfx_mode)
        return;

    if (x >= fb_width || y >= fb_height)
        return;

    if (x + width > fb_width)
        width = fb_width - x;

    if (y + height > fb_height)
        height = fb_height - y;

    if (fb_bpp == 32) {
        for (uint32_t row = 0; row < height; row++) {
            uint32_t* src = (uint32_t*)((uint8_t*)backbuffer + (y + row) * fb_pitch + x * 4);
            uint32_t* dest = (uint32_t*)((uint8_t*)fb_addr + (y + row) * fb_pitch + x * 4);

            size_t words = width;
            size_t words64 = words / 2;

            uint64_t* s64 = (uint64_t*)src;
            uint64_t* d64 = (uint64_t*)dest;

            for (size_t i = 0; i < words64; i++)
                d64[i] = s64[i];

            if (words % 2 != 0)
                dest[words - 1] = src[words - 1];
        }
    } else if (fb_bpp == 24) {
        for (uint32_t row = 0; row < height; row++) {
            uint8_t* src = (uint8_t*)backbuffer + (y + row) * fb_pitch + x * 3;
            uint8_t* dest = (uint8_t*)fb_addr + (y + row) * fb_pitch + x * 3;

            size_t bytes = width * 3;
            size_t bytes64 = bytes / 8;

            uint64_t* s64 = (uint64_t*)src;
            uint64_t* d64 = (uint64_t*)dest;

            for (size_t i = 0; i < bytes64; i++)
                d64[i] = s64[i];

            for (size_t i = bytes64 * 8; i < bytes; i++)
                dest[i] = src[i];
        }
    }
}

void framebuffer_enable_backbuffer() {
    if (!fb_addr)
        return;

    size_t size = fb_height * fb_pitch;
    backbuffer = malloc(size);

    if (backbuffer) {
        memcpy(backbuffer, fb_addr, size);
    } else {
        printk(KMT_LOG, "Framebuffer", "Failed to allocate backbuffer, using direct access to VRAM.");
    }
}

void framebuffer_putpixel(uint32_t x, uint32_t y, uint32_t color) {
    if (!fb_addr || x >= fb_width || y >= fb_height)
        return;

    if (fb_bpp == 32) {
        if (backbuffer) {
            uint32_t* pixel_bb = (uint32_t*)((uint8_t*)backbuffer + y * fb_pitch + x * 4);
            *pixel_bb = color;
        }

        if (gfx_mode)
            return;

        uint32_t* pixel_fb = (uint32_t*)((uint8_t*)fb_addr + y * fb_pitch + x * 4);
        *pixel_fb = color;
    } else if (fb_bpp == 24) {
        if (backbuffer) {
            uint8_t* pixel_bb = (uint8_t*)backbuffer + y * fb_pitch + x * 3;

            pixel_bb[0] = color & 0xFF;
            pixel_bb[1] = (color >> 8) & 0xFF;
            pixel_bb[2] = (color >> 16) & 0xFF;
        }

        if (gfx_mode)
            return;

        uint8_t* pixel_fb = (uint8_t*)fb_addr + y * fb_pitch + x * 3;

        pixel_fb[0] = color & 0xFF;
        pixel_fb[1] = (color >> 8) & 0xFF;
        pixel_fb[2] = (color >> 16) & 0xFF;
    }
}

void framebuffer_scroll() {
    if (!fb_addr)
        return;

    uint32_t font_height = framebuffer_font_height();

    if (font_height > fb_height)
        font_height = fb_height;

    uint32_t bg = 0x000000;

    if (backbuffer) {
        uint8_t* dest = (uint8_t*)backbuffer;
        uint8_t* src = (uint8_t*)backbuffer + font_height * fb_pitch;
        size_t size = (fb_height - font_height) * fb_pitch;

        uint64_t* d64 = (uint64_t*)dest;
        uint64_t* s64 = (uint64_t*)src;
        size_t size64 = size / 8;

        for (size_t i = 0; i < size64; i++)
            d64[i] = s64[i];

        for (size_t i = size64 * 8; i < size; i++)
            dest[i] = src[i];

        if (fb_bpp == 32) {
            uint64_t bg64 = ((uint64_t)bg << 32) | bg;

            for (uint32_t y = fb_height - font_height; y < fb_height; y++) {
                uint32_t* row_ptr = (uint32_t*)((uint8_t*)backbuffer + y * fb_pitch);
                uint64_t* row_ptr64 = (uint64_t*)row_ptr;
                size_t width64 = fb_width / 2;

                for (size_t x = 0; x < width64; x++)
                    row_ptr64[x] = bg64;

                if (fb_width % 2 != 0)
                    row_ptr[fb_width - 1] = bg;
            }
        } else if (fb_bpp == 24) {
            for (uint32_t y = fb_height - font_height; y < fb_height; y++) {
                uint8_t* row_ptr = (uint8_t*)backbuffer + y * fb_pitch;

                for (uint32_t x = 0; x < fb_width; x++) {
                    row_ptr[x * 3] = bg & 0xFF;
                    row_ptr[x * 3 + 1] = (bg >> 8) & 0xFF;
                    row_ptr[x * 3 + 2] = (bg >> 16) & 0xFF;
                }
            }
        }

        framebuffer_flush(0, 0, fb_width, fb_height);
    } else if (!gfx_mode) {
        uint8_t* dest = (uint8_t*)fb_addr;
        uint8_t* src = (uint8_t*)fb_addr + font_height * fb_pitch;
        size_t size = (fb_height - font_height) * fb_pitch;

        uint64_t* d64 = (uint64_t*)dest;
        uint64_t* s64 = (uint64_t*)src;
        size_t size64 = size / 8;

        for (size_t i = 0; i < size64; i++)
            d64[i] = s64[i];

        for (size_t i = size64 * 8; i < size; i++)
            dest[i] = src[i];

        if (fb_bpp == 32) {
            uint64_t bg64 = ((uint64_t)bg << 32) | bg;

            for (uint32_t y = fb_height - font_height; y < fb_height; y++) {
                uint32_t* row_ptr = (uint32_t*)((uint8_t*)fb_addr + y * fb_pitch);
                uint64_t* row_ptr64 = (uint64_t*)row_ptr;
                size_t width64 = fb_width / 2;

                for (size_t x = 0; x < width64; x++)
                    row_ptr64[x] = bg64;

                if (fb_width % 2 != 0)
                    row_ptr[fb_width - 1] = bg;
            }
        } else if (fb_bpp == 24) {
            for (uint32_t y = fb_height - font_height; y < fb_height; y++) {
                uint8_t* row_ptr = (uint8_t*)fb_addr + y * fb_pitch;

                for (uint32_t x = 0; x < fb_width; x++) {
                    row_ptr[x * 3] = bg & 0xFF;
                    row_ptr[x * 3 + 1] = (bg >> 8) & 0xFF;
                    row_ptr[x * 3 + 2] = (bg >> 16) & 0xFF;
                }
            }
        }
    }

    if (cursor_y >= font_height)
        cursor_y -= font_height;
    else
        cursor_y = 0;
}

void framebuffer_draw_char(uint32_t x, uint32_t y, char c, uint32_t fg, uint32_t bg) {
    if (!fb_addr)
        return;

    uint8_t ch = (uint8_t)c;
    if (ch >= 128)
        ch = '?';

    uint32_t font_height = framebuffer_font_height();

    if (x + FONT_WIDTH > fb_width || y + font_height > fb_height)
        return;

    if (gfx_mode && !backbuffer)
        return;

    uint32_t* target = backbuffer ? backbuffer : fb_addr;

    uint8_t* glyph;
    bool lsb_first;

    uint32_t glyph_count =
        (current_font->mode & PSF1_MODE512) ? 512 : 256;

    if (ch >= glyph_count)
        ch = '?';

    uint8_t* glyph_data =
        (uint8_t*)current_font + sizeof(psf1_header_t);

    glyph = glyph_data + (uintptr_t)ch * current_font->charsize;

    lsb_first = false;

    for (uint32_t row = 0; row < font_height; row++) {
        uint8_t bits = glyph[row];

        for (uint32_t col = 0; col < FONT_WIDTH; col++) {
            uint8_t bit = lsb_first
                ? (bits >> col) & 1
                : (bits >> (7 - col)) & 1;

            uint32_t color = bit ? fg : bg;

            if (fb_bpp == 32) {
                uint32_t* pixel =
                    (uint32_t*)((uint8_t*)target +
                    (y + row) * fb_pitch +
                    (x + col) * 4);

                *pixel = color;
            } else if (fb_bpp == 24) {
                uint8_t* pixel =
                    (uint8_t*)target +
                    (y + row) * fb_pitch +
                    (x + col) * 3;

                pixel[0] = color & 0xFF;
                pixel[1] = (color >> 8) & 0xFF;
                pixel[2] = (color >> 16) & 0xFF;
            }
        }
    }

    if (backbuffer)
        framebuffer_flush(x, y, FONT_WIDTH, font_height);
}

void framebuffer_delchar(void) {
    uint32_t font_height = framebuffer_font_height();

    cursor_hide();

    if (cursor_x >= FONT_WIDTH) {
        cursor_x -= FONT_WIDTH;
    } else if (cursor_y >= font_height) {
        cursor_y -= font_height;
        cursor_x = ((fb_width / FONT_WIDTH) - 1) * FONT_WIDTH;
    } else {
        cursor_show();
        return;
    }

    framebuffer_draw_char(cursor_x, cursor_y, ' ', 0xFFFFFF, 0x000000);

    cursor_show();
}

void framebuffer_putchar(char c, uint32_t fg, uint32_t bg) {
    if (c == '\t') {
        for (int i = 0; i < 5; i++)
            framebuffer_putchar(' ', fg, bg);

        return;
    }

    if (!serial_used)
        serial_used = !(bool)arch_init_serial();

#ifdef CONFIG_IO_SCREEN_SERIAL_MIRRRORING
    if (serial_used)
        arch_serial_putchar(c);
#endif

    uint32_t font_height = framebuffer_font_height();

    cursor_hide();

    if (c == '\n') {
        cursor_x = 0;
        cursor_y += font_height;
    } else if (c == '\r') {
        cursor_x = 0;
    } else if (c == '\b') {
        cursor_x -= cursor_x >= FONT_WIDTH ? FONT_WIDTH : 0;
    } else {
        framebuffer_draw_char(cursor_x, cursor_y, c, fg, bg);

        cursor_x += FONT_WIDTH;

        if (cursor_x + FONT_WIDTH > fb_width) {
            cursor_x = 0;
            cursor_y += font_height;
        }
    }

    if (cursor_y + font_height > fb_height)
        framebuffer_scroll();

    cursor_show();
}

void framebuffer_printstr(char* str, uint32_t fg, uint32_t bg) {
    for (int i = 0; i < strlen(str); i++)
        framebuffer_putchar(str[i], fg, bg);
}

uint32_t* framebuffer_get_addr() {
    return fb_addr;
}

uint32_t framebuffer_get_pitch() {
    return fb_pitch;
}

uint32_t framebuffer_get_width() {
    return fb_width;
}

uint32_t framebuffer_get_height() {
    return fb_height;
}
