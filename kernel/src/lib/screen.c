#include <lib/spinlock.h>
#include <lib/extensions.h>
#include <lib/screen.h>
#include <drivers/framebuffer.h>
#include <drivers/clock.h>
#include <lib/arguments.h>
#include <lib/numbers.h>
#include <arch/common.h>

static uint32_t current_fg = 0xFFFFFF;
static uint32_t current_bg = 0x000000;
static uint32_t ansi_colors[] = {
    0x000000, // Black
    0xAA0000, // Red
    0x00AA00, // Green
    0xAA5500, // Brown
    0x0000AA, // Blue
    0xAA00AA, // Magenta
    0x00AAAA, // Cyan
    0xAAAAAA, // White
    0x555555, // Bright Black (Gray)
    0xFF0000, // Bright Red
    0x55FF55, // Bright Green
    0xFFFF55, // Bright Yellow
    0x5555FF, // Bright Blue
    0xFF55FF, // Bright Magenta
    0x55FFFF, // Bright Cyan
    0xFFFFFF  // Bright White
};

static spinlock_t fb_spinlock = {0};
static bool spinlock_initialized = false;

#define ANSI_MAX_PARAMS 16

static bool ansi_has_more(const char* s, const char* end) {
    return end ? s < end : *s != '\0';
}

// standard xterm 256-color palette: 0-15 are the ANSI colors, 16-231 a 6x6x6
// color cube and 232-255 a grayscale ramp
static uint32_t ansi_256_color(int idx) {
    if (idx < 16) return ansi_colors[idx];

    if (idx < 232) {
        static const uint8_t levels[6] = { 0, 95, 135, 175, 215, 255 };
        int n = idx - 16;
        return ((uint32_t)levels[n / 36] << 16) | ((uint32_t)levels[(n / 6) % 6] << 8) | levels[n % 6];
    }

    uint32_t gray = 8 + (uint32_t)(idx - 232) * 10;
    return (gray << 16) | (gray << 8) | gray;
}

static void ansi_apply_sgr(const int* params, const bool* joined, int count) {
    for (int i = 0; i < count; i++) {
        int val = params[i];

        int group_end = i;
        while (group_end < count - 1 && joined[group_end]) group_end++;

        if (val == 38 || val == 48) {
            uint32_t* target = val == 38 ? &current_fg : &current_bg;

            if (group_end > i) {
                int mode = params[i + 1];

                if (mode == 5 && group_end >= i + 2) {
                    int idx = params[i + 2];
                    if (idx >= 0 && idx < 256) *target = ansi_256_color(idx);
                } else if (mode == 2 && group_end >= i + 4) {
                    int base = group_end >= i + 5 ? i + 3 : i + 2;
                    uint32_t r = (uint32_t)params[base] & 0xFF;
                    uint32_t g = (uint32_t)params[base + 1] & 0xFF;
                    uint32_t b = (uint32_t)params[base + 2] & 0xFF;
                    *target = (r << 16) | (g << 8) | b;
                }

                i = group_end;
            } else if (i + 2 < count && params[i + 1] == 5) {
                int idx = params[i + 2];
                if (idx >= 0 && idx < 256) *target = ansi_256_color(idx);
                i += 2;
            } else if (i + 4 < count && params[i + 1] == 2) {
                uint32_t r = (uint32_t)params[i + 2] & 0xFF;
                uint32_t g = (uint32_t)params[i + 3] & 0xFF;
                uint32_t b = (uint32_t)params[i + 4] & 0xFF;
                *target = (r << 16) | (g << 8) | b;
                i += 4;
            }
            continue;
        }

        if (group_end > i) {
            i = group_end;
            continue;
        }

        if (val == 0) {
            current_fg = 0xFFFFFF;
            current_bg = 0x000000;
        } else if (val >= 30 && val <= 37) {
            current_fg = ansi_colors[val - 30];
        } else if (val >= 40 && val <= 47) {
            current_bg = ansi_colors[val - 40];
        } else if (val >= 90 && val <= 97) {
            current_fg = ansi_colors[val - 90 + 8];
        } else if (val >= 100 && val <= 107) {
            current_bg = ansi_colors[val - 100 + 8];
        } else if (val == 39) {
            current_fg = 0xFFFFFF;
        } else if (val == 49) {
            current_bg = 0x000000;
        }
    }
}

static bool ansi_is_escape(const char* s, const char* end) {
    if (s[0] != '\x1b')
        return false;

    if (end && s + 1 >= end)
        return false;

    return s[1] == '[' || s[1] == '7' || s[1] == '8';
}

static int ansi_param(const int* params, int count, int index) {
    return index < count && params[index] > 0 ? params[index] : 1;
}

static int ansi_mode_param(const int* params, int count) {
    return count > 0 ? params[0] : 0;
}

static void ansi_move_to_line(int delta) {
    uint32_t column, row;
    framebuffer_cursor_get(&column, &row);

    int64_t target = (int64_t)row + delta;
    framebuffer_cursor_set(0, target < 0 ? 0 : (uint32_t)target);
}

static void ansi_set_column(int column) {
    uint32_t current_column, row;
    framebuffer_cursor_get(&current_column, &row);
    framebuffer_cursor_set(column - 1, row);
}

static void ansi_set_row(int row) {
    uint32_t column, current_row;
    framebuffer_cursor_get(&column, &current_row);
    framebuffer_cursor_set(column, row - 1);
}

static void ansi_erase_display(int mode) {
    if (mode >= 0 && mode <= 2)
        framebuffer_erase_display((framebuffer_erase_mode_t)mode, current_bg);
}

static void ansi_erase_line(int mode) {
    if (mode >= 0 && mode <= 2)
        framebuffer_erase_line((framebuffer_erase_mode_t)mode, current_bg);
}

static void ansi_apply_cursor(unsigned char final_byte, const int* params, int count) {
    int n = ansi_param(params, count, 0);

    switch (final_byte) {
    case 'A': framebuffer_cursor_move(0, -n); break;
    case 'B':
    case 'e': framebuffer_cursor_move(0, n); break;
    case 'C':
    case 'a': framebuffer_cursor_move(n, 0); break;
    case 'D': framebuffer_cursor_move(-n, 0); break;
    case 'E': ansi_move_to_line(n); break;
    case 'F': ansi_move_to_line(-n); break;
    case 'G':
    case '`': ansi_set_column(n); break;
    case 'd': ansi_set_row(n); break;
    case 'H':
    case 'f': framebuffer_cursor_set(ansi_param(params, count, 1) - 1, n - 1); break;
    case 'J': ansi_erase_display(ansi_mode_param(params, count)); break;
    case 'K': ansi_erase_line(ansi_mode_param(params, count)); break;
    case 'X': framebuffer_erase_chars(n, current_bg); break;
    case 's': framebuffer_cursor_save(); break;
    case 'u': framebuffer_cursor_restore(); break;
    }
}

static void ansi_apply_private_mode(unsigned char final_byte, const int* params, int count) {
    if (final_byte != 'h' && final_byte != 'l')
        return;

    for (int i = 0; i < count; i++)
        if (params[i] == 25)
            framebuffer_cursor_set_visible(final_byte == 'h');
}

static bool ansi_apply_short_escape(const char** str) {
    char kind = (*str)[1];

    if (kind != '7' && kind != '8')
        return false;

    if (kind == '7')
        framebuffer_cursor_save();
    else
        framebuffer_cursor_restore();

    *str += 2;
    return true;
}

static void parse_ansi(const char** str, const char* end) {
    if (ansi_apply_short_escape(str))
        return;

    const char* s = *str + 2;

    char prefix = 0;
    if (ansi_has_more(s, end) && (*s == '?' || *s == '<' || *s == '=' || *s == '>')) {
        prefix = *s;
        s++;
    }

    int params[ANSI_MAX_PARAMS];
    bool joined[ANSI_MAX_PARAMS];
    int count = 0;
    int current = 0;
    bool has_current = false;

    while (ansi_has_more(s, end)) {
        char c = *s;

        if (is_char_digit(c)) {
            current = current * 10 + (c - '0');
            if (current > 9999) current = 9999;
            has_current = true;
        } else if (c == ';' || c == ':') {
            if (count < ANSI_MAX_PARAMS) {
                params[count] = has_current ? current : 0;
                joined[count] = c == ':';
                count++;
            }
            current = 0;
            has_current = false;
        } else if (!((unsigned char)c >= 0x20 && (unsigned char)c <= 0x2F)) {
            break;
        }

        s++;
    }

    if (!ansi_has_more(s, end)) {
        *str = s;
        return;
    }

    unsigned char final_byte = (unsigned char)*s;

    if (final_byte < 0x40 || final_byte > 0x7E) {
        *str = s;
        return;
    }

    s++;

    if (count < ANSI_MAX_PARAMS) {
        params[count] = has_current ? current : 0;
        joined[count] = false;
        count++;
    }

    if (prefix == '?')
        ansi_apply_private_mode(final_byte, params, count);
    else if (!prefix && final_byte == 'm')
        ansi_apply_sgr(params, joined, count);
    else if (!prefix)
        ansi_apply_cursor(final_byte, params, count);

    *str = s;
}

static void print_string_internal(const char* str) {
    while (*str) {
        if (ansi_is_escape(str, NULL)) {
            parse_ansi(&str, NULL);
        } else {
            framebuffer_putchar(*str, current_fg, current_bg);
            str++;
        }
    }
}

static void print_string_internal_limit(const char* str, uint64_t size) {
    const char* end = str + size;

    while (str < end) {
        if (ansi_is_escape(str, end)) {
            parse_ansi(&str, end);
        } else {
            framebuffer_putchar(*str, current_fg, current_bg);
            str++;
        }
    }
}

static void vprintf(const char* fmt, va_list args) {
    char buffer[64];

    while (*fmt) {
        if (*fmt == '%') {
            fmt++;
            bool is_long = false;
            if (*fmt == 'l') {
                is_long = true;
                fmt++;
            }

            switch (*fmt) {
                case 's': {
                    char *s = va_arg(args, char*);
                    print_string_internal(s ? s : "(null)");
                    break;
                }
                case 'd': {
                    if (is_long) ltoa(va_arg(args, int64_t), buffer, 10);
                    else ltoa(va_arg(args, int32_t), buffer, 10);
                    print_string_internal(buffer);
                    break;
                }
                case 'u': {
                    if (is_long) ultoa(va_arg(args, uint64_t), buffer, 10);
                    else ultoa(va_arg(args, uint32_t), buffer, 10);
                    print_string_internal(buffer);
                    break;
                }
                case 'x': {
                    if (is_long) ultoa(va_arg(args, uint64_t), buffer, 16);
                    else ultoa(va_arg(args, uint32_t), buffer, 16);
                    print_string_internal(buffer);
                    break;
                }
                case 'p': {
                    print_string_internal("0x");
                    ultoa(va_arg(args, uint64_t), buffer, 16);
                    print_string_internal(buffer);
                    break;
                }
                case 'c': {
                    framebuffer_putchar((char)va_arg(args, int), current_fg, current_bg);
                    break;
                }
                case '%': framebuffer_putchar('%', current_fg, current_bg); break;
            }
        } else if (ansi_is_escape(fmt, NULL)) {
            parse_ansi(&fmt, NULL);
            continue;
        } else {
            framebuffer_putchar(*fmt, current_fg, current_bg);
        }
        fmt++;
    }
}

void printf(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
}

void locked_printf(const char* fmt, ...) {
    spinlock_acquire(&fb_spinlock);
    va_list args;
    va_start(args, fmt);
    framebuffer_begin_batch();
    vprintf(fmt, args);
    framebuffer_end_batch();
    va_end(args);
    spinlock_release(&fb_spinlock);
}

void user_print(char* fmt, uint64_t size) {
    spinlock_acquire(&fb_spinlock);
    framebuffer_begin_batch();
    print_string_internal_limit(fmt, size);
    framebuffer_end_batch();
    spinlock_release(&fb_spinlock);
}

static volatile char console_suspended = 0;

void printk(const kernel_message_type_t type, const char* module, const char *fmt, ...) {
    uint64_t flags = arch_save_interrupts();

    // that should be pretty safe because
    // the first log comes from bootstrap processor
    // and there is no need to use locks anyways
    if unlikely (!spinlock_initialized) {
        spinlock_init(&fb_spinlock);
        spinlock_initialized = true;
    }
    spinlock_acquire(&fb_spinlock);

    if likely (console_suspended) {
        spinlock_release(&fb_spinlock);
        arch_restore_interrupts(flags);
        return;
    }

    uint64_t ticks = clock_get_ns_time();
    uint64_t seconds = ticks / 1000000000;
    uint64_t milliseconds = (ticks % 1000000000) / 1000000;
    char time_str[32];

    ultoa(seconds, time_str, 10);
    int len = 0;
    while(time_str[len]) len++;

    if (seconds < 10) {
        for (int i = len; i >= 0; i--)
            time_str[i + 2] = time_str[i];

        time_str[0] = '0';
        time_str[1] = '0';
        len += 2;
    } else if (seconds < 100) {
        for (int i = len; i >= 0; i--)
            time_str[i + 1] = time_str[i];

        time_str[0] = '0';
        len++;
    }

    time_str[len++] = '.';

    char ms_str[16];
    ultoa(milliseconds, ms_str, 10);

    if (milliseconds < 10) {
        time_str[len++] = '0';
        time_str[len++] = '0';
    } else if (milliseconds < 100) {
        time_str[len++] = '0';
    }

    for (int i = 0; ms_str[i]; i++) {
        time_str[len++] = ms_str[i];
    }
    time_str[len] = '\0';

    const char *level =
        type == KMT_LOG         ? "\x1b[36m"     "log     " :
        type == KMT_ERROR       ? "\x1b[31m"     "error   " :
        type == KMT_WARNING     ? "\x1b[33m"     "warning " :
        type == KMT_DEBUG       ? "\x1b[90m"     "debug   " :
        type == KMT_EXTRA_DEBUG ? "\x1b[90m"     "xdbg    " :
                                  "\x1b[97m"     "unknown ";

    framebuffer_begin_batch();

    printf(
        // time part
        "\x1b[37m[%s]\x1b[90m "
        // log type part
        "%s\x1b[90m|\x1b[0m "
        // module part
        "\x1b[38;2;39;159;219m%s\x1b[0m: ",
        time_str,
        level,
        module
    );

    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);

    framebuffer_putchar('\n', current_fg, current_bg);
    framebuffer_end_batch();

    spinlock_release(&fb_spinlock);

    arch_restore_interrupts(flags);
}

void printk_suspend_console() {
    printk(KMT_LOG, "Framebuffer", "Suspending kernel console output");
    console_suspended = 1;
}

void printk_remove_console_suspension() {
    bool was_suspended = console_suspended;
    console_suspended = 0;
    if (was_suspended)
        printk(KMT_LOG, "Framebuffer", "Ensuring kernel console output is not suspended");
}
