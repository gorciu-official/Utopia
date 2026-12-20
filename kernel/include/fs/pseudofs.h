#pragma once

#include <fs/filesystem.h>
#include <lib/spinlock.h>

#define PSEUDOFS_NAME_MAX 64

#define PSEUDOFS_USER_DIRS 0x1

struct pseudofs;
struct pseudofs_node;

typedef struct pseudofs_out {
    char* buffer;
    size_t length;
    size_t capacity;
    bool failed;
} pseudofs_out_t;

void pseudofs_puts(pseudofs_out_t* out, const char* text);
void pseudofs_putc(pseudofs_out_t* out, char c);
void pseudofs_put_u64(pseudofs_out_t* out, uint64_t value);

typedef int (*pseudofs_show_fn)(pseudofs_out_t* out, struct pseudofs_node* node);
typedef int (*pseudofs_store_fn)(struct pseudofs_node* node, const void* data, uint64_t size);

typedef struct pseudofs_dynamic {
    bool (*exists)(struct pseudofs_node* dir, const char* name);
    int (*list)(struct pseudofs_node* dir, uint64_t index, char* name, size_t capacity);
    void (*populate)(struct pseudofs_node* node);
} pseudofs_dynamic_t;

typedef struct pseudofs_node {
    vnode_t vnode;
    char name[PSEUDOFS_NAME_MAX];

    struct pseudofs* fs;
    struct pseudofs_node* parent;
    struct pseudofs_node* children;
    struct pseudofs_node* next;

    vnode_t* target;
    const char* link_target;
    pseudofs_show_fn show;
    pseudofs_store_fn store;
    void* ctx;

    const pseudofs_dynamic_t* dynamic;
    struct pseudofs_node* cache;
    uint8_t dirent_type;

    int refs;
    bool detached;
    bool user_created;
} pseudofs_node_t;

typedef struct pseudofs {
    unsigned flags;
    pseudofs_node_t* root;
    spinlock_t lock;
    filesystem_driver_t driver;
} pseudofs_t;

int pseudofs_init(pseudofs_t* fs, const char* name, unsigned flags);

pseudofs_node_t* pseudofs_add_dir(pseudofs_node_t* parent, const char* name);
pseudofs_node_t* pseudofs_add_file(pseudofs_node_t* parent, const char* name, pseudofs_show_fn show, pseudofs_store_fn store, void* ctx);
pseudofs_node_t* pseudofs_add_device(pseudofs_node_t* parent, const char* name, vnode_t* target);
void pseudofs_set_dynamic(pseudofs_node_t* dir, const pseudofs_dynamic_t* dynamic);

int pseudofs_add_file_at(pseudofs_t* fs, const char* path, pseudofs_show_fn show, pseudofs_store_fn store, void* ctx);
int pseudofs_add_device_at(pseudofs_t* fs, const char* path, vnode_t* target);
int pseudofs_add_symlink_at(pseudofs_t* fs, const char* path, const char* static_target);
pseudofs_node_t* pseudofs_add_dir_at(pseudofs_t* fs, const char* path);
int pseudofs_remove_at(pseudofs_t* fs, const char* path);
