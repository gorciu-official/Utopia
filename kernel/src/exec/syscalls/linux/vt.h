#pragma once

#include <types.h>
#include <exec/process.h>

bool is_vt_ioctl(unsigned long cmd);
int ioctl_vt(process_t* process, unsigned long cmd, void* arg);
