#include <types.h>
#include <config.h>

#include <arch/common.h>
#include <exec/process.h>
#include <exec/unix/signal.h>
#include <exec/scheduler.h>
#include <fs/filesystem.h>
#include <fs/pipe.h>
#include <lib/spinlock.h>
#include <lib/string.h>
#include <mm/pmm.h>

#define PIPE_EAGAIN 11
#define PIPE_ENOMEM 12
#define PIPE_EPIPE  32
#define PIPE_ERESTART 512

#define PIPE_POLLIN  0x001
#define PIPE_POLLOUT 0x004
#define PIPE_POLLERR 0x008
#define PIPE_POLLHUP 0x010

typedef struct pipe {
    spinlock_t   lock;
    wait_queue_t wq;

    uint8_t*     buf;
    size_t       head;
    size_t       count;

    int          readers;
    int          writers;
} pipe_t;

typedef struct pipe_end {
    vnode_t  vnode;
    pipe_t*  pipe;
    bool     is_write;
    bool     nonblock;
    int      refs;
} pipe_end_t;

static const vnode_ops_t pipe_ops;

static inline pipe_end_t* end_of(vnode_t* node) {
    return (pipe_end_t*)node;
}

bool vnode_is_pipe(const vnode_t* node) {
    return node && node->type == VNODE_TYPE_FIFO;
}

bool pipe_get_nonblock(const vnode_t* node) {
    return vnode_is_pipe(node) && ((const pipe_end_t*)node)->nonblock;
}

void pipe_set_nonblock(vnode_t* node, bool nonblock) {
    if (vnode_is_pipe(node)) end_of(node)->nonblock = nonblock;
}

static void raise_sigpipe(void) {
    process_t* current = process_get_current();
    sig_info_t info = { .code = SI_KERNEL };

    if (current)
        unix_signal_send(current, SIGPIPE, &info);
}

static inline unsigned long pipe_lock(pipe_t* p) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&p->lock);
    return irq;
}

static inline void pipe_unlock(pipe_t* p, unsigned long irq) {
    spinlock_release(&p->lock);
    arch_restore_interrupts(irq);
}

int pipe_create(vnode_t** read_end, vnode_t** write_end, bool nonblock) {
    pipe_t* p = calloc(1, sizeof(*p));
    pipe_end_t* r = calloc(1, sizeof(*r));
    pipe_end_t* w = calloc(1, sizeof(*w));
    uint8_t* buf = malloc(PIPE_BUF_SIZE);

    if (!p || !r || !w || !buf) {
        free(p); free(r); free(w); free(buf);
        return -PIPE_ENOMEM;
    }

    spinlock_init(&p->lock);
    p->buf = buf;
    p->readers = 1;
    p->writers = 1;

    r->pipe = p;
    r->is_write = false;
    r->nonblock = nonblock;
    r->refs = 1;
    r->vnode.ops = &pipe_ops;
    r->vnode.type = VNODE_TYPE_FIFO;
    r->vnode.fs_private = p;

    w->pipe = p;
    w->is_write = true;
    w->nonblock = nonblock;
    w->refs = 1;
    w->vnode.ops = &pipe_ops;
    w->vnode.type = VNODE_TYPE_FIFO;
    w->vnode.fs_private = p;

    *read_end = &r->vnode;
    *write_end = &w->vnode;
    return 0;
}

static void pipe_ref(vnode_t* node) {
    __atomic_add_fetch(&end_of(node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void pipe_release(vnode_t* node) {
    pipe_end_t* e = end_of(node);
    if (__atomic_sub_fetch(&e->refs, 1, __ATOMIC_ACQ_REL) != 0)
        return;

    pipe_t* p = e->pipe;
    bool was_write = e->is_write;

    unsigned long irq = pipe_lock(p);
    if (was_write) p->writers--; else p->readers--;
    bool dead = (p->readers == 0 && p->writers == 0);
    pipe_unlock(p, irq);

    scheduler_wake_all(&p->wq);

    free(e);
    if (dead) {
        free(p->buf);
        free(p);
    }
}

static int pipe_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)offset;

    pipe_end_t* e = end_of(node);
    pipe_t* p = e->pipe;
    *bytes_read = 0;

    if (e->is_write) return -9;
    if (size == 0) return 0;

    for (;;) {
        uint64_t seq = wait_queue_snapshot(&p->wq);

        unsigned long irq = pipe_lock(p);
        if (p->count > 0) {
            size_t n = size < p->count ? (size_t)size : p->count;
            size_t first = PIPE_BUF_SIZE - p->head;
            if (first > n) first = n;

            memcpy(buffer, p->buf + p->head, first);
            if (n > first) memcpy((uint8_t*)buffer + first, p->buf, n - first);

            p->head = (p->head + n) % PIPE_BUF_SIZE;
            p->count -= n;
            pipe_unlock(p, irq);

            scheduler_wake_all(&p->wq);
            *bytes_read = n;
            return 0;
        }

        bool eof = (p->writers == 0);
        pipe_unlock(p, irq);

        if (eof) return 0;
        if (e->nonblock) return -PIPE_EAGAIN;

        if (!scheduler_wait_interruptible(&p->wq, seq))
            return -PIPE_ERESTART;
    }
}

static int pipe_write(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)offset;

    pipe_end_t* e = end_of(node);
    pipe_t* p = e->pipe;
    const uint8_t* src = buffer;
    uint64_t done = 0;
    *bytes_written = 0;

    if (!e->is_write) return -9;
    if (size == 0) return 0;

    size_t need = size <= PIPE_ATOMIC_MAX ? (size_t)size : 1;

    while (done < size) {
        uint64_t seq = wait_queue_snapshot(&p->wq);

        unsigned long irq = pipe_lock(p);

        if (p->readers == 0) {
            pipe_unlock(p, irq);
            raise_sigpipe();
            return done ? 0 : -PIPE_EPIPE;
        }

        size_t space = PIPE_BUF_SIZE - p->count;
        if (space >= need) {
            size_t n = (size - done) < space ? (size_t)(size - done) : space;
            size_t tail = (p->head + p->count) % PIPE_BUF_SIZE;
            size_t first = PIPE_BUF_SIZE - tail;
            if (first > n) first = n;

            memcpy(p->buf + tail, src + done, first);
            if (n > first) memcpy(p->buf, src + done + first, n - first);

            p->count += n;
            pipe_unlock(p, irq);

            done += n;
            *bytes_written = done;
            scheduler_wake_all(&p->wq);
            continue;
        }
        pipe_unlock(p, irq);

        if (e->nonblock) return done ? 0 : -PIPE_EAGAIN;

        if (!scheduler_wait_interruptible(&p->wq, seq))
            return done ? 0 : -PIPE_ERESTART;
    }

    return 0;
}

static short pipe_poll(vnode_t* node, short events) {
    pipe_end_t* e = end_of(node);
    pipe_t* p = e->pipe;
    short rev = 0;

    unsigned long irq = pipe_lock(p);
    if (!e->is_write) {
        if (p->count > 0) rev |= PIPE_POLLIN;
        if (p->writers == 0) rev |= PIPE_POLLHUP;
    } else {
        if (p->readers == 0) rev |= PIPE_POLLERR;
        else if (PIPE_BUF_SIZE - p->count >= PIPE_ATOMIC_MAX) rev |= PIPE_POLLOUT;
    }
    pipe_unlock(p, irq);

    return rev & (events | PIPE_POLLERR | PIPE_POLLHUP);
}

static const vnode_ops_t pipe_ops = {
    .read = pipe_read,
    .write = pipe_write,
    .ref = pipe_ref,
    .release = pipe_release,
    .poll = pipe_poll,
};
