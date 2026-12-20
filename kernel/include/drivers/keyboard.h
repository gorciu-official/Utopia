#pragma once

#include <types.h>

typedef enum {
    // a keyboard key that can be represent using an ASCII character (like letters, numbers,
    // but also \b, \t and this kind of shit)
    KEYBOARD_PRESSED_KEY_KIND_CHAR
} keyboard_pressed_key_kind_t;

typedef struct {
    keyboard_pressed_key_kind_t kind;
    char character;
} keyboard_pressed_key_t;

#define KEYBOARD_MODE_RAW       0
#define KEYBOARD_MODE_XLATE     1
#define KEYBOARD_MODE_MEDIUMRAW 2
#define KEYBOARD_MODE_UNICODE   3

extern void keyboard_handle_keypress(keyboard_pressed_key_t key);
extern void keyboard_push_raw(uint8_t code);
extern int keyboard_read(char* buffer, uint64_t size);
extern bool keyboard_available(void);
extern bool keyboard_readable(void);
extern int keyboard_get_mode(void);
extern bool keyboard_is_raw(void);
extern bool keyboard_set_mode(int mode, uint32_t owner_pid);
extern void keyboard_release_mode(uint32_t pid);
