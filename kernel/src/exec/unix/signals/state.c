#include <exec/signal.h>
#include <mm/pmm.h>

void signal_state_init(signal_state_t* s) {
    memset(s, 0, sizeof(*s));
    s->altstack_flags = SS_DISABLE;
}

void signal_state_fork(signal_state_t* child, const signal_state_t* parent) {
    signal_state_init(child);

    memcpy(child->actions, parent->actions, sizeof(child->actions));
    child->blocked = __atomic_load_n(&parent->blocked, __ATOMIC_RELAXED);
    child->altstack_sp = parent->altstack_sp;
    child->altstack_size = parent->altstack_size;
    child->altstack_flags = parent->altstack_flags;
}

static void reset_action(sig_action_t* action) {
    uint64_t handler = action->handler == SIG_IGN ? SIG_IGN : SIG_DFL;
    *action = (sig_action_t){ .handler = handler };
}

void signal_state_exec(signal_state_t* s) {
    for (int sig = 1; sig <= SIG_MAX; sig++)
        reset_action(&s->actions[sig - 1]);

    s->altstack_sp = 0;
    s->altstack_size = 0;
    s->altstack_flags = SS_DISABLE;
    s->restore_mask_valid = false;
}
