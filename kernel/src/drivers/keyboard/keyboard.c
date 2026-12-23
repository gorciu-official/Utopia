#include <types.h>

#include <lib/extensions.h>
#include <lib/bug.h>
#include <lib/spinlock.h>

#include <exec/scheduler.h>
#include <exec/unix/signal.h>

#include <drivers/keyboard.h>
#include <drivers/tty.h>
#include <drivers/framebuffer.h>
#include <drivers/arch-specific/ps2.h>

#define KBD_BUF_SIZE 256

static char            kbd_buf[KBD_BUF_SIZE];
static uint32_t        kbd_head = 0, kbd_tail = 0;
static spinlock_t      kbd_lock = { 0 };
static wait_queue_t    kbd_wq   = WAIT_QUEUE_INIT;
static int             kbd_mode = KEYBOARD_MODE_UNICODE;
static uint32_t        kbd_mode_owner = 0;

static void kbd_push(char c) {
    unsigned long flags = arch_save_interrupts();
    spinlock_acquire(&kbd_lock);
    uint32_t next = (kbd_head + 1) % KBD_BUF_SIZE;
    if (next != kbd_tail) { // full -> drop
        kbd_buf[kbd_head] = c;
        kbd_head = next;
    }
    spinlock_release(&kbd_lock);
    arch_restore_interrupts(flags);

    scheduler_wake_all(&kbd_wq);
}

static bool kbd_pop(char* c) {
    unsigned long flags = arch_save_interrupts();
    spinlock_acquire(&kbd_lock);
    bool ok = kbd_head != kbd_tail;
    if (ok) {
        *c = kbd_buf[kbd_tail];
        kbd_tail = (kbd_tail + 1) % KBD_BUF_SIZE;
    }
    spinlock_release(&kbd_lock);
    arch_restore_interrupts(flags);
    return ok;
}

static void kbd_flush(void) {
    unsigned long flags = arch_save_interrupts();
    spinlock_acquire(&kbd_lock);
    kbd_head = kbd_tail = 0;
    spinlock_release(&kbd_lock);
    arch_restore_interrupts(flags);
}

bool keyboard_available(void) {
    return kbd_head != kbd_tail;
}

bool keyboard_readable(void) {
    if (keyboard_is_raw() || !tty_canonical())
        return keyboard_available();

    unsigned long flags = arch_save_interrupts();
    spinlock_acquire(&kbd_lock);

    bool line = false;
    for (uint32_t i = kbd_tail; i != kbd_head; i = (i + 1) % KBD_BUF_SIZE) {
        if (kbd_buf[i] == '\n') {
            line = true;
            break;
        }
    }

    spinlock_release(&kbd_lock);
    arch_restore_interrupts(flags);
    return line;
}

int keyboard_get_mode(void) {
    return kbd_mode;
}

bool keyboard_is_raw(void) {
    return kbd_mode == KEYBOARD_MODE_RAW || kbd_mode == KEYBOARD_MODE_MEDIUMRAW;
}

bool keyboard_set_mode(int mode, uint32_t owner_pid) {
    if (mode < KEYBOARD_MODE_RAW || mode > KEYBOARD_MODE_UNICODE)
        return false;

    kbd_mode = mode;
    kbd_mode_owner = owner_pid;
    kbd_flush();
    return true;
}

void keyboard_release_mode(uint32_t pid) {
    if (keyboard_is_raw() && kbd_mode_owner == pid)
        keyboard_set_mode(KEYBOARD_MODE_UNICODE, 0);
}

void keyboard_push_raw(uint8_t code) {
    kbd_push((char)code);
}

static void echo_signal_char(char c) {
    if (!tty_echoes_control_chars())
        return;

    framebuffer_putchar('^', 0xFFFFFF, 0x000000);
    framebuffer_putchar((char)(c + 0x40), 0xFFFFFF, 0x000000);
}

static void raise_tty_signal(int sig, char c) {
    echo_signal_char(c);

    if (tty_flushes_on_signal())
        kbd_flush();

    tty_signal_foreground(sig);
}

void keyboard_handle_keypress(keyboard_pressed_key_t key) {
    if unlikely (key.kind != KEYBOARD_PRESSED_KEY_KIND_CHAR)
        BUG("Unknown keypress type, expected %d, got %d", KEYBOARD_PRESSED_KEY_KIND_CHAR, key.kind);

    if unlikely (key.character == 0)
        return;

    if unlikely (key.character == '\r')
        key.character = '\n';

    int sig = tty_signal_for_char(key.character);
    if (sig) {
        raise_tty_signal(sig, key.character);
        return;
    }

    if (tty_echo_enabled()) {
        if (key.character == '\b')
            framebuffer_delchar();
        else
            framebuffer_putchar(key.character, 0xFFFFFF, 0x000000);
    }

    kbd_push(key.character);
}

int keyboard_read(char* buffer, uint64_t size) {
    uint64_t n = 0;
    if (size == 0) return 0;

    tty_adopt_foreground(process_get_current());

    for (;;) {
        uint64_t seq = wait_queue_snapshot(&kbd_wq);
        bool line_mode = !keyboard_is_raw() && tty_canonical();

        char c;
        while (n < size && kbd_pop(&c)) {
            buffer[n++] = c;
            if (line_mode && c == '\n') return n;
        }
        if (n == size || (!line_mode && n > 0)) return n;

        if (!scheduler_wait_interruptible(&kbd_wq, seq))
            return n > 0 ? (int)n : SIGERR_RESTART;
    }
}
