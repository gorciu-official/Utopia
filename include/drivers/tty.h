#pragma once

#include <types.h>
#include <exec/process.h>

#define TTY_NCC 19

#define TTY_VINTR  0
#define TTY_VQUIT  1
#define TTY_VSUSP  10

#define TTY_ISIG    0000001
#define TTY_ICANON  0000002
#define TTY_ECHO    0000010
#define TTY_ECHOCTL 0001000
#define TTY_NOFLSH  0000200

typedef struct {
    uint32_t iflag;
    uint32_t oflag;
    uint32_t cflag;
    uint32_t lflag;
    uint8_t  line;
    uint8_t  cc[TTY_NCC];
} tty_termios_t;

void tty_termios_get(tty_termios_t* out);
void tty_termios_set(const tty_termios_t* in);

bool tty_canonical(void);
bool tty_echo_enabled(void);
bool tty_echoes_control_chars(void);
bool tty_flushes_on_signal(void);
int tty_signal_for_char(char c);

uint32_t tty_foreground_pgrp(process_t* asker);
int tty_set_foreground_pgrp(process_t* caller, int pgid);
void tty_adopt_foreground(process_t* reader);
void tty_signal_foreground(int sig);
