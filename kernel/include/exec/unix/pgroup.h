#pragma once

#include <types.h>
#include <exec/process.h>

int unix_process_group_set(process_t* caller, int pid, int pgid);
int unix_process_group_get(process_t* caller, int pid);
int unix_process_session_get(process_t* caller, int pid);
int unix_process_session_create(process_t* caller);
bool unix_process_group_alive(uint32_t pgid);
bool unix_process_group_in_session(uint32_t pgid, uint32_t sid);
