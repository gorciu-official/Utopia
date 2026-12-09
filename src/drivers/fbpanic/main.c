#include <drivers/framebuffer.h>
#include <types.h>
#include <lib/string.h>
#include <lib/numbers.h>
#include <arch/common.h>

extern bool context_switch_lock;

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
extern void lapic_broadcast_nmi(void);
#endif

// TODO: get rid of messages and use error codes (and create docs about them)

void fb_panic(const char* message, uint64_t errorcode, registers_t *regs) {
    uint32_t bg_blue  = 0x000000AA;
    uint32_t fg_white = 0x00FFFFFF;

    uint32_t screen_cols = framebuffer_get_width() / framebuffer_font_width();
    uint32_t screen_rows = framebuffer_get_height() / framebuffer_font_height();

    if (message == NULL) message = "no message provided";
    if (strlen(message) > 63) message = "too long!";
    if (errorcode == 0) {
        errorcode = -1;
        message = "no error code provided";
    }
    char buffer[65];
    ultoa(errorcode, buffer, 10);

    static bool panicked = false;

    arch_cli();
    context_switch_lock = true;

    if (__atomic_exchange_n(&panicked, true, __ATOMIC_SEQ_CST)) {
        framebuffer_cursor_set_visible(false);
        framebuffer_erase_display(FRAMEBUFFER_ERASE_ALL, bg_blue);

        char* dbl_title = "DOUBLE KERNEL PANIC!";
        framebuffer_cursor_set(screen_cols / 2, screen_rows / 3);
        framebuffer_printstr(dbl_title, fg_white, bg_blue);

        framebuffer_cursor_set(2, screen_rows - 2);
        framebuffer_printstr("Error: ", fg_white, bg_blue);
        framebuffer_printstr((char*)message, fg_white, bg_blue);

        framebuffer_cursor_set(2, screen_rows - 4);
        framebuffer_printstr("Errorcode: ", fg_white, bg_blue);
        framebuffer_printstr((char*)buffer, fg_white, bg_blue);
        framebuffer_putchar('\n', fg_white, bg_blue);

        framebuffer_flush(0, 0, framebuffer_get_width(), framebuffer_get_height());

        while (true) {
            arch_cli();
            arch_wfi();
        }
    } else
        panicked = true;

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    lapic_broadcast_nmi();
#endif

    framebuffer_cursor_set_visible(false);
    framebuffer_erase_display(FRAMEBUFFER_ERASE_ALL, bg_blue);

    char* title = "KERNEL PANIC!";
    framebuffer_cursor_set(screen_cols / 2, screen_rows / 3);
    framebuffer_printstr(title, fg_white, bg_blue);
    framebuffer_putchar('\n', fg_white, bg_blue);

    framebuffer_cursor_set(2, screen_rows - 2);
    framebuffer_printstr("Error: ", fg_white, bg_blue);
    framebuffer_printstr((char*)message, fg_white, bg_blue);
    framebuffer_putchar('\n', fg_white, bg_blue);

    framebuffer_cursor_set(2, screen_rows - 4);
    framebuffer_printstr("Errorcode: ", fg_white, bg_blue);
    framebuffer_printstr((char*)buffer, fg_white, bg_blue);
    framebuffer_putchar('\n', fg_white, bg_blue);

    if (regs != NULL) {
        arch_fb_backtrace(regs);
    } else {
        framebuffer_cursor_set(2, screen_rows);
        framebuffer_printstr("Backtrace currently not available on non-interrupt panics.", fg_white, bg_blue);
        framebuffer_printstr((char*)buffer, fg_white, bg_blue);
        framebuffer_putchar('\n', fg_white, bg_blue);
    }

    framebuffer_flush(0, 0, framebuffer_get_width(), framebuffer_get_height());

    while (true) {
        arch_cli();
        arch_wfi();
    }

    __builtin_unreachable();
}
