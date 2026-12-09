#include <drivers/framebuffer.h>
#include <types.h>
#include <lib/string.h>
#include <lib/numbers.h>
#include <arch/common.h>

void fb_panic(const char* message, uint64_t errorcode) {
    // TODO: get rid of messages and use error codes (and create docs about them)
    if (message == NULL) {
        message = "no message provided";
    }

    if (strlen(message) > 63) {
        message = "too long!";
    }

    if (errorcode == 0) {
        errorcode = -1;
        message = "no error code provided";
    }

    uint32_t bg_blue  = 0x000000AA;
    uint32_t fg_white = 0x00FFFFFF;

    framebuffer_cursor_set_visible(false);
    framebuffer_erase_display(FRAMEBUFFER_ERASE_ALL, bg_blue);

    uint32_t screen_cols = framebuffer_get_width() / framebuffer_font_width();
    uint32_t screen_rows = framebuffer_get_height() / framebuffer_font_height();

    char* title = "KERNEL PANIC!";
    framebuffer_cursor_set(screen_cols / 2, screen_rows / 3);
    framebuffer_printstr(title, fg_white, bg_blue);
    framebuffer_putchar('\n', fg_white, bg_blue);

    char buffer[65];
    ultoa(errorcode, buffer, 10);

    framebuffer_cursor_set(2, screen_rows - 2);
    framebuffer_printstr("Error: ", fg_white, bg_blue);
    framebuffer_printstr((char*)message, fg_white, bg_blue);
    framebuffer_putchar('\n', fg_white, bg_blue);

    framebuffer_cursor_set(2, screen_rows - 4);
    framebuffer_printstr("Errorcode: ", fg_white, bg_blue);
    framebuffer_printstr((char*)buffer, fg_white, bg_blue);
    framebuffer_putchar('\n', fg_white, bg_blue);

    framebuffer_flush(0, 0, framebuffer_get_width(), framebuffer_get_height());

    while (true) {
        arch_cli();
        arch_wfi();
    }

    __builtin_unreachable();
}
