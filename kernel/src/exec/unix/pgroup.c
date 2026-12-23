#include <exec/unix/pgroup.h>
#include <exec/unix/signal.h>
#include <arch/common.h>
#include <lib/spinlock.h>

static bool group_has_member_locked(uint32_t pgid, uint32_t sid) {
    for (process_t* p = process_first_locked(); p; p = p->next)
        if (p->pgid == pgid && !p->zombie && (!sid || p->sid == sid))
            return true;

    return false;
}

static bool may_configure(const process_t* caller, const process_t* target) {
    return target == caller || target->ppid == caller->pid;
}

static int set_group_locked(process_t* caller, int pid, int pgid) {
    process_t* target = pid ? process_get_locked(pid) : caller;
    if (!target || target->zombie || !may_configure(caller, target))
        return SIGERR_SRCH;

    uint32_t new_pgid = pgid ? (uint32_t)pgid : target->pid;

    if (new_pgid == target->pgid)
        return 0;

    if (target->sid == target->pid || target->sid != caller->sid)
        return SIGERR_PERM;

    if (new_pgid != target->pid && !group_has_member_locked(new_pgid, target->sid))
        return SIGERR_PERM;

    target->pgid = new_pgid;
    return 0;
}

int unix_process_group_set(process_t* caller, int pid, int pgid) {
    if (!caller || pid < 0 || pgid < 0)
        return SIGERR_INVAL;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    int rc = set_group_locked(caller, pid, pgid);
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return rc;
}

static int query_locked(process_t* caller, int pid, bool want_session) {
    process_t* target = pid ? process_get_locked(pid) : caller;
    if (!target)
        return SIGERR_SRCH;

    return want_session ? (int)target->sid : (int)target->pgid;
}

static int query(process_t* caller, int pid, bool want_session) {
    if (!caller || pid < 0)
        return SIGERR_INVAL;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    int rc = query_locked(caller, pid, want_session);
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return rc;
}

int unix_process_group_get(process_t* caller, int pid) {
    return query(caller, pid, false);
}

int unix_process_session_get(process_t* caller, int pid) {
    return query(caller, pid, true);
}

int unix_process_session_create(process_t* caller) {
    if (!caller)
        return SIGERR_INVAL;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    int rc = SIGERR_PERM;
    if (!group_has_member_locked(caller->pid, 0)) {
        caller->sid = caller->pid;
        caller->pgid = caller->pid;
        rc = (int)caller->pid;
    }

    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return rc;
}

bool unix_process_group_alive(uint32_t pgid) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    bool alive = group_has_member_locked(pgid, 0);
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return alive;
}

bool unix_process_group_in_session(uint32_t pgid, uint32_t sid) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    bool found = group_has_member_locked(pgid, sid);
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return found;
}
