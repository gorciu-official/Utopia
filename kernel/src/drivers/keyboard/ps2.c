#include <types.h>
#include <constants.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_IO_PS2_KEYBOARD_SUPPORT)

#include <drivers/arch-specific/ps2.h>
#include <drivers/keyboard.h>
#include <lib/screen.h>
#include <drivers/framebuffer.h>
#include <arch/x86_64/common.h>
#include <arch/x86_64/pmio.h>
#include <arch/common.h>
#include <exec/scheduler.h>
#include <lib/spinlock.h>

// keymaps copied from https://github.com/Interpuce/AurorOS/blob/main/src/drivers/keyboard/input.c
// some code was adapted from there as well

static char keymap[128] = {
    0,  27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0,
    'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z',
    'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ', 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '-', 0, 0, 0, '+', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static char shift_keymap[128] = {
    0,  27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0,
    'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|', 'Z',
    'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ', 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '-', 0, 0, 0, '+', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static uint8_t SHIFT_LEFT_PRESSED = 0;
static uint8_t SHIFT_RIGHT_PRESSED = 0;
static uint8_t CTRL_PRESSED = 0;

#define PS2_KEY_CTRL 0x1D

#define PS2_PREFIX_EXTENDED 0xE0
#define PS2_PREFIX_PAUSE    0xE1
#define PS2_PAUSE_TAIL_LEN  2
#define PS2_LAST_PLAIN_KEY  0x58

static const uint8_t extended_keycodes[128] = {
    [0x1C] = 96,  [0x1D] = 97,  [0x35] = 98,  [0x37] = 99,
    [0x38] = 100, [0x47] = 102, [0x48] = 103, [0x49] = 104,
    [0x4B] = 105, [0x4D] = 106, [0x4F] = 107, [0x50] = 108,
    [0x51] = 109, [0x52] = 110, [0x53] = 111
};

static bool extended_pending = false;
static uint8_t pause_bytes_left = 0;

static uint8_t read_scancode() {
    if (!(arch_inb(0x64) & 0x01)) {
        return 0;
    }
    return arch_inb(0x60);
}

static uint8_t translate_keycode(uint8_t key) {
    if (extended_pending)
        return extended_keycodes[key];
    return key <= PS2_LAST_PLAIN_KEY ? key : 0;
}

static void handle_raw_scancode(uint8_t scancode) {
    if (keyboard_get_mode() == KEYBOARD_MODE_RAW) {
        keyboard_push_raw(scancode);
        return;
    }

    if (pause_bytes_left) {
        pause_bytes_left--;
        return;
    }

    if (scancode == PS2_PREFIX_PAUSE) {
        pause_bytes_left = PS2_PAUSE_TAIL_LEN;
        return;
    }

    if (scancode == PS2_PREFIX_EXTENDED) {
        extended_pending = true;
        return;
    }

    uint8_t keycode = translate_keycode(scancode & 0x7F);
    extended_pending = false;
    if (keycode)
        keyboard_push_raw(keycode | (scancode & 0x80));
}

static char to_control_char(char c) {
    bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (letter || c == '\\')
        return c & 0x1f;

    return c;
}

void ps2_interrupt_handler() {
    uint8_t scancode = read_scancode();

    if (keyboard_is_raw()) {
        handle_raw_scancode(scancode);
        return;
    }

    uint8_t SHIFT_RELEASED = scancode & 0x80;
    uint8_t key = scancode & ~0x80;

    // failsafe
    if (key == 0) {
        return;
    }

    if (SHIFT_RELEASED) {
        switch (key) {
        case 0x2A:
            SHIFT_LEFT_PRESSED = 0;
            break;
        case 0x36:
            SHIFT_RIGHT_PRESSED = 0;
            break;
        case PS2_KEY_CTRL:
            CTRL_PRESSED = 0;
            break;
        }
        return;
    } else if (key == 0x2A) {
        SHIFT_LEFT_PRESSED = 1;
        return;
    } else if (key == 0x36) {
        SHIFT_RIGHT_PRESSED = 1;
        return;
    } else if (key == PS2_KEY_CTRL) {
        CTRL_PRESSED = 1;
        return;
    }

    char character = (SHIFT_LEFT_PRESSED || SHIFT_RIGHT_PRESSED) ? shift_keymap[key] : keymap[key];
    if (CTRL_PRESSED)
        character = to_control_char(character);
    keyboard_handle_keypress((keyboard_pressed_key_t){
        .kind = KEYBOARD_PRESSED_KEY_KIND_CHAR,
        .character = character
    });
}

#endif
