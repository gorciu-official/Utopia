#pragma once

#include <types.h>
#include <fs/filesystem.h>

#define PIPE_BUF_SIZE   (64 * 1024)  
#define PIPE_ATOMIC_MAX 4096 

int pipe_create(vnode_t** read_end, vnode_t** write_end, bool nonblock);

bool vnode_is_pipe(const vnode_t* node);

bool pipe_get_nonblock(const vnode_t* node);
void pipe_set_nonblock(vnode_t* node, bool nonblock);
