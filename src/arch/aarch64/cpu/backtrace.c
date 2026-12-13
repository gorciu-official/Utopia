#include <types.h>
#include <arch/common.h>
#include <lib/screen.h>
#include <lib/extensions.h>
#include <drivers/framebuffer.h>
#include <lib/numbers.h>

#define ESR_EC_SHIFT        26
#define ESR_EC_MASK         0x3F
#define STACK_DUMP_ENTRIES  16

static const char* cpu_exception_name(uint64_t esr) {
    switch ((esr >> ESR_EC_SHIFT) & ESR_EC_MASK) {
    case 0x00: return "Unknown reason";
    case 0x01: return "Trapped WFI/WFE";
    case 0x07: return "Trapped FP/SIMD access";
    case 0x0E: return "Illegal execution state";
    case 0x15: return "SVC instruction (AArch64)";
    case 0x18: return "Trapped MSR/MRS/system instruction";
    case 0x20: return "Instruction abort (lower EL)";
    case 0x21: return "Instruction abort (same EL)";
    case 0x22: return "PC alignment fault";
    case 0x24: return "Data abort (lower EL)";
    case 0x25: return "Data abort (same EL)";
    case 0x26: return "SP alignment fault";
    case 0x2C: return "Floating-point exception";
    case 0x2F: return "SError";
    case 0x30: case 0x31: return "Breakpoint";
    case 0x32: case 0x33: return "Software step";
    case 0x34: case 0x35: return "Watchpoint";
    case 0x3C: return "BRK instruction";
    default:   return "Unknown";
    }
}

static bool stack_is_readable(const registers_t* regs) {
    return regs->sp != 0 && (regs->sp & 7) == 0;
}

static void print_ommitted(int* ommitted) {
    if (*ommitted == 0) return;

    printk(KMT_ERROR, "Core", "      * Ommited %d NULL entries", *ommitted);
    *ommitted = 0;
}

void arch_print_backtrace(registers_t* regs) {
    printk(KMT_ERROR, "Core", "    - CPU exception: %s", cpu_exception_name(regs->esr_el1));
    printk(KMT_ERROR, "Core", "    - Basic info:    esr=%p  cpu_id=%d  far=%p", regs->esr_el1, current_processor_id(), regs->far_el1);
    printk(KMT_ERROR, "Core", "    - Registers:     x0=%p  x1=%p  x2=%p  x3=%p", regs->x[0], regs->x[1], regs->x[2], regs->x[3]);
    printk(KMT_ERROR, "Core", "    - Registers:     x4=%p  x5=%p  x6=%p  x7=%p", regs->x[4], regs->x[5], regs->x[6], regs->x[7]);
    printk(KMT_ERROR, "Core", "    - Registers:     x29=%p  x30=%p  sp=%p", regs->x[29], regs->x[30], regs->sp);
    printk(KMT_ERROR, "Core", "    - Registers:     elr=%p  spsr=%p", regs->elr_el1, regs->spsr_el1);

    if (!stack_is_readable(regs)) return;

    printk(KMT_ERROR, "Core", "    - Stack dump (truncated to %d entries):", STACK_DUMP_ENTRIES);

    uint64_t* stack = (uint64_t*)regs->sp;
    int truncated = 0;

    for (int i = 0; i < STACK_DUMP_ENTRIES; i++) {
        if (stack[i] == 0) {
            truncated++;
            continue;
        }

        print_ommitted(&truncated);
        printk(KMT_ERROR, "Core", "      * [%p] = %p", stack + i, stack[i]);
    }

    print_ommitted(&truncated);
}

#ifdef CONFIG_FB_PANIC
void arch_fb_backtrace(registers_t* regs) {
    uint32_t row = (framebuffer_get_height() / framebuffer_font_height()) / 3 + 2;

    framebuffer_cursor_set(2, row++);
    locked_printf("CPU exception: %s", cpu_exception_name(regs->esr_el1));

    framebuffer_cursor_set(2, row++);
    locked_printf("Basic info:    esr=%p  cpu_id=%d  far=%p",
                  regs->esr_el1, current_processor_id(), regs->far_el1);

    framebuffer_cursor_set(2, row++);
    locked_printf("Registers:     x0=%p  x1=%p  x2=%p  x3=%p",
                  regs->x[0], regs->x[1], regs->x[2], regs->x[3]);

    framebuffer_cursor_set(2, row++);
    locked_printf("Registers:     x4=%p  x5=%p  x6=%p  x7=%p",
                  regs->x[4], regs->x[5], regs->x[6], regs->x[7]);

    framebuffer_cursor_set(2, row++);
    locked_printf("Registers:     x29=%p  x30=%p  sp=%p",
                  regs->x[29], regs->x[30], regs->sp);

    framebuffer_cursor_set(2, row++);
    locked_printf("Registers:     elr=%p  spsr=%p",
                  regs->elr_el1, regs->spsr_el1);

    if (!stack_is_readable(regs)) return;

    framebuffer_cursor_set(2, row++);
    locked_printf("Stack dump (truncated to %d entries):", STACK_DUMP_ENTRIES);

    uint64_t* stack = (uint64_t*)regs->sp;
    int truncated = 0;

    for (int i = 0; i < STACK_DUMP_ENTRIES; i++) {
        if (stack[i] == 0) {
            truncated++;
            continue;
        }

        if (truncated > 0) {
            framebuffer_cursor_set(2, row++);
            locked_printf("  * Ommited %d NULL entries", truncated);
            truncated = 0;
        }

        framebuffer_cursor_set(2, row++);
        locked_printf("  * [%p] = %p", stack + i, stack[i]);
    }

    if (truncated > 0) {
        framebuffer_cursor_set(2, row++);
        locked_printf("  * Ommited %d NULL entries", truncated);
    }
}
#endif
