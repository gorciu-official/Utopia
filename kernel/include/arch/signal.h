#pragma once

#include <arch/common.h>
#include <exec/unix/signal.h>

#define SIGNAL_RETURN_TRAMPOLINE 0xFFFFFFFFFFFFF000ULL

bool arch_signal_setup_frame(registers_t* regs, struct process* proc, const sig_delivery_t* delivery);
bool arch_signal_return(registers_t* regs, struct process* proc);
void arch_syscall_restart(registers_t* regs, uint64_t syscall_no, uint64_t arg1);
void arch_syscall_advance(registers_t* regs);
bool arch_user_mode(const registers_t* regs);
