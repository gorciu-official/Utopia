#pragma once

#include <types.h>
#include <fs/filesystem.h>

vnode_t* console_vnode(void);
bool vnode_is_console(const vnode_t* node);
