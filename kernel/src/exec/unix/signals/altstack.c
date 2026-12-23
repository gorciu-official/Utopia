#include <exec/process.h>
#include <exec/unix/signal.h>

static bool altstack_disabled(const signal_state_t* s) {
    return (s->altstack_flags & SS_DISABLE) || s->altstack_size == 0;
}

static bool on_altstack(const signal_state_t* s, uint64_t sp) {
    return !altstack_disabled(s) && sp - s->altstack_sp < s->altstack_size;
}

static int current_flags(const signal_state_t* s, uint64_t cur_sp) {
    if (altstack_disabled(s)) return SS_DISABLE;
    return on_altstack(s, cur_sp) ? SS_ONSTACK : 0;
}

int unix_signal_altstack_get(process_t* proc, uint64_t cur_sp, sig_altstack_t* out) {
    signal_state_t* s = &proc->signals;

    out->sp = s->altstack_sp;
    out->size = s->altstack_size;
    out->flags = current_flags(s, cur_sp);
    return 0;
}

static void disable_altstack(signal_state_t* s) {
    s->altstack_sp = 0;
    s->altstack_size = 0;
    s->altstack_flags = SS_DISABLE;
}

int unix_signal_altstack_set(process_t* proc, uint64_t cur_sp, const sig_altstack_t* ss, sig_altstack_t* old) {
    signal_state_t* s = &proc->signals;

    if (old)
        unix_signal_altstack_get(proc, cur_sp, old);

    if (!ss)
        return 0;

    if (on_altstack(s, cur_sp))
        return SIGERR_PERM;

    if (ss->flags == SS_DISABLE) {
        disable_altstack(s);
        return 0;
    }

    if (ss->flags != 0 && ss->flags != SS_ONSTACK)
        return SIGERR_INVAL;

    if (ss->size < MINSIGSTKSZ)
        return SIGERR_NOMEM;

    s->altstack_sp = ss->sp;
    s->altstack_size = ss->size;
    s->altstack_flags = 0;
    return 0;
}

uint64_t unix_signal_select_stack(process_t* proc, const sig_action_t* action, uint64_t user_sp) {
    signal_state_t* s = &proc->signals;
    bool use_altstack = (action->flags & SA_ONSTACK) && !altstack_disabled(s) && !on_altstack(s, user_sp);

    return use_altstack ? s->altstack_sp + s->altstack_size : user_sp;
}
