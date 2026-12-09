#include <types.h>
#include <arch/common.h>
#include <lib/screen.h>
#include <lib/extensions.h>
#include <drivers/framebuffer.h>
#include <lib/numbers.h>

static const char* cpu_exception_name(uintptr_t int_no) {
    // copied from https://git.evalyngoemer.com/evalynOS/evalynOS/src/branch/main/kernel/src/arch/riscv64/cpu/interrupts.c
    static const char* exceptions[] = {
        "Instruction address misaligned",
        "Instruction access fault",
        "Illegal instruction",
        "Breakpoint",
        "Load address misaligned",
        "Load access fault",
        "Store/AMO address misaligned",
        "Store/AMO access fault",
        "Environment call from U-mode",
        "Environment call from S-mode",
        "Reserved",
        "Reserved",
        "Instruction page fault",
        "Load page fault",
        "Reserved",
        "Store/AMO page fault",
        "Reserved",
        "Reserved",
        "Software check",
        "Hardware error"
    };

    if (int_no < countof(exceptions)) {
        return exceptions[int_no];
    }

    return "Unknown";
}

void arch_print_backtrace(registers_t *regs) {
    printk(KMT_ERROR, "Core", "    - CPU exception: %s", cpu_exception_name(regs->scause));
    printk(KMT_ERROR, "Core", "    - Basic info:    cause=%p  cpu_id=%d  stval=%p", regs->scause, current_processor_id(), regs->stval);
    printk(KMT_ERROR, "Core", "    - Registers:     ra=%p  sp=%p  gp=%p  tp=%p", regs->x[1], regs->x[2], regs->x[3], regs->x[4]);
    printk(KMT_ERROR, "Core", "    - Registers:     a0=%p  a1=%p  a2=%p  a3=%p", regs->x[10], regs->x[11], regs->x[12], regs->x[13]);
    printk(KMT_ERROR, "Core", "    - Registers:     a4=%p  a5=%p  a6=%p  a7=%p", regs->x[14], regs->x[15], regs->x[16], regs->x[17]);
    printk(KMT_ERROR, "Core", "    - Registers:     sepc=%p  stval=%p", regs->sepc, regs->stval);
}

void arch_fb_backtrace(registers_t *regs) {
    uint32_t bg_blue  = 0x000000AA;
    uint32_t fg_white = 0x00FFFFFF;

    uint32_t start_row = (framebuffer_get_height() / framebuffer_font_height()) / 3 + 2;
    uint32_t row = start_row;
    char buf[21];

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("CPU exception: ", fg_white, bg_blue);
    framebuffer_printstr((char*)cpu_exception_name(regs->scause), fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Basic info:    cause=0x", fg_white, bg_blue);
    ultoa(regs->scause, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  cpu_id=", fg_white, bg_blue);
    ultoa(current_processor_id(), buf, 10);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  stval=0x", fg_white, bg_blue);
    ultoa(regs->stval, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Registers:     ra=0x", fg_white, bg_blue);
    ultoa(regs->x[1], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  sp=0x", fg_white, bg_blue);
    ultoa(regs->x[2], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  gp=0x", fg_white, bg_blue);
    ultoa(regs->x[3], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  tp=0x", fg_white, bg_blue);
    ultoa(regs->x[4], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Registers:     a0=0x", fg_white, bg_blue);
    ultoa(regs->x[10], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  a1=0x", fg_white, bg_blue);
    ultoa(regs->x[11], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  a2=0x", fg_white, bg_blue);
    ultoa(regs->x[12], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  a3=0x", fg_white, bg_blue);
    ultoa(regs->x[13], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Registers:     a4=0x", fg_white, bg_blue);
    ultoa(regs->x[14], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  a5=0x", fg_white, bg_blue);
    ultoa(regs->x[15], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  a6=0x", fg_white, bg_blue);
    ultoa(regs->x[16], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  a7=0x", fg_white, bg_blue);
    ultoa(regs->x[17], buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Registers:     sepc=0x", fg_white, bg_blue);
    ultoa(regs->sepc, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  stval=0x", fg_white, bg_blue);
    ultoa(regs->stval, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
}
