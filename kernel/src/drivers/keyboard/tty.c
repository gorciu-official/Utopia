#include <types.h>
#include <drivers/tty.h>
#include <exec/unix/pgroup.h>
#include <exec/unix/signal.h>
#include <arch/common.h>
#include <lib/spinlock.h>

#define DEFAULT_IFLAG 0002400
#define DEFAULT_OFLAG 0000005
#define DEFAULT_CFLAG 0002277
#define DEFAULT_LFLAG 0105073

static spinlock_t termios_lock = { 0 };
static uint32_t foreground_pgrp = 0;

static tty_termios_t termios = {
    .iflag = DEFAULT_IFLAG,
    .oflag = DEFAULT_OFLAG,
    .cflag = DEFAULT_CFLAG,
    .lflag = DEFAULT_LFLAG,
    .cc = { 3, 28, 127, 21, 4, 0, 1, 0, 17, 19, 26, 0, 18, 15, 23, 22, 0, 0, 0 },
};

static unsigned long termios_lock_irq(void) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&termios_lock);
    return irq;
}

static void termios_unlock_irq(unsigned long irq) {
    spinlock_release(&termios_lock);
    arch_restore_interrupts(irq);
}

void tty_termios_get(tty_termios_t* out) {
    unsigned long irq = termios_lock_irq();
    *out = termios;
    termios_unlock_irq(irq);
}

void tty_termios_set(const tty_termios_t* in) {
    unsigned long irq = termios_lock_irq();
    termios = *in;
    termios_unlock_irq(irq);
}

static bool lflags_all(uint32_t mask) {
    unsigned long irq = termios_lock_irq();
    bool set = (termios.lflag & mask) == mask;
    termios_unlock_irq(irq);
    return set;
}

bool tty_canonical(void) {
    return lflags_all(TTY_ICANON);
}

bool tty_echo_enabled(void) {
    return lflags_all(TTY_ECHO);
}

bool tty_echoes_control_chars(void) {
    return lflags_all(TTY_ECHO | TTY_ECHOCTL);
}

bool tty_flushes_on_signal(void) {
    return !lflags_all(TTY_NOFLSH);
}

static int signal_for_cc_index(uint8_t index) {
    switch (index) {
    case TTY_VINTR: return SIGINT;
    case TTY_VQUIT: return SIGQUIT;
    default:        return SIGTSTP;
    }
}

static int match_signal_char(const tty_termios_t* t, char c) {
    static const uint8_t signal_indexes[] = { TTY_VINTR, TTY_VQUIT, TTY_VSUSP };

    for (unsigned i = 0; i < sizeof(signal_indexes); i++) {
        uint8_t index = signal_indexes[i];
        if (t->cc[index] && t->cc[index] == (uint8_t)c)
            return signal_for_cc_index(index);
    }

    return 0;
}

int tty_signal_for_char(char c) {
    unsigned long irq = termios_lock_irq();
    int sig = (termios.lflag & TTY_ISIG) ? match_signal_char(&termios, c) : 0;
    termios_unlock_irq(irq);
    return sig;
}

void tty_adopt_foreground(process_t* reader) {
    if (!reader)
        return;

    uint32_t current = __atomic_load_n(&foreground_pgrp, __ATOMIC_ACQUIRE);
    if (current != reader->pgid && !unix_process_group_alive(current))
        __atomic_store_n(&foreground_pgrp, reader->pgid, __ATOMIC_RELEASE);
}

uint32_t tty_foreground_pgrp(process_t* asker) {
    tty_adopt_foreground(asker);
    return __atomic_load_n(&foreground_pgrp, __ATOMIC_ACQUIRE);
}

int tty_set_foreground_pgrp(process_t* caller, int pgid) {
    if (!caller || pgid <= 0)
        return SIGERR_INVAL;

    if (!unix_process_group_in_session((uint32_t)pgid, caller->sid))
        return SIGERR_PERM;

    __atomic_store_n(&foreground_pgrp, (uint32_t)pgid, __ATOMIC_RELEASE);
    return 0;
}

void tty_signal_foreground(int sig) {
    uint32_t pgrp = __atomic_load_n(&foreground_pgrp, __ATOMIC_ACQUIRE);
    sig_info_t info = { .code = SI_KERNEL };

    if (pgrp)
        unix_signal_send_pgrp(pgrp, sig, &info);
}
