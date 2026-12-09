#include <arch/common.h>
#include <arch/x86_64/registers.h>
#include <lib/screen.h>
#include <lib/extensions.h>
#include <drivers/framebuffer.h>
#include <lib/numbers.h>

static const char* cpu_exception_name(uintptr_t int_no) {
    static const char* exceptions[] = {
        "Divide Error",
        "Debug",
        "Non Maskable Interrupt",
        "Breakpoint",
        "Overflow",
        "BOUND Range Exceeded",
        "Invalid Opcode",
        "Device Not Available",
        "Double Fault",
        "Coprocessor Segment Overrun (reserved)",
        "Invalid TSS",
        "Segment Not Present",
        "Stack-Segment Fault",
        "General Protection Fault",
        "Page Fault",
        "Reserved",
        "x87 Floating-Point Exception",
        "Alignment Check",
        "Machine Check",
        "SIMD Floating-Point Exception",
        "Virtualization Exception",
        "Control Protection Exception",
        "Reserved",
        "Reserved",
        "Reserved",
        "Reserved",
        "Reserved",
        "Reserved",
        "Hypervisor Injection Exception",
        "VMM Communication Exception",
        "Security Exception",
        "Reserved"
    };

    if (int_no < countof(exceptions)) {
        return exceptions[int_no];
    }

    return "Unknown";
}

static void print_ommitted(int* ommitted) {
    if (*ommitted == 0) return;

    printk(KMT_ERROR, "Core", "      * Ommited %d NULL entries", *ommitted);
    *ommitted = 0;
}

void arch_print_backtrace(registers_t* regs) {
    printk(KMT_ERROR, "Core", "    - CPU exception: %s", cpu_exception_name(regs->int_no));
    printk(KMT_ERROR, "Core", "    - Basic info:    interrupt_number=%d   apic_cpu_id=%d  err_code=%p", regs->int_no, current_processor_id(), regs->err_code);
    printk(KMT_ERROR, "Core", "    - Registers:     rax=%p  rbx=%p  rcx=%p  rdx=%p", regs->rax, regs->rbx, regs->rcx, regs->rdx);
    printk(KMT_ERROR, "Core", "    - Registers:     rsi=%p  rdi=%p  rbp=%p  rsp=%p", regs->rsi, regs->rdi, regs->rbp, regs->rsp);
    printk(KMT_ERROR, "Core", "    - Registers:     cr2=%p  rip=%p", read_pf_addr(), regs->rip);

    if (regs->int_no == 14) {
        printk(
            KMT_ERROR, "Core", "    - Page fault:    %s mode, %s %p", (regs->err_code & (1 << 2)) ? "user" : "kernel",
            (regs->err_code & (1 << 1)) ? "writing to" : "reading", read_pf_addr()
        );
    }

    printk(KMT_ERROR, "Core", "    - Stack dump (truncated to 16 entries):");

    uint64_t* stack = (uint64_t*)regs->rsp;

    int truncated = 0;

    for (int i = 0; i < 16; i++) {
        uint64_t value = stack[i];

        if (value == 0) {
            truncated++;
            continue;
        }

        print_ommitted(&truncated);

        printk(
            KMT_ERROR, "Core", "      * [%p] = %p",
            stack + i, stack[i]
        );
    }

    print_ommitted(&truncated);
}

void arch_fb_backtrace(registers_t* regs) {
    uint32_t bg_blue  = 0x000000AA;
    uint32_t fg_white = 0x00FFFFFF;

    uint32_t start_row = (framebuffer_get_height() / framebuffer_font_height()) / 3 + 2;
    uint32_t row = start_row;
    char buf[21];

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("CPU exception: ", fg_white, bg_blue);
    framebuffer_printstr((char*)cpu_exception_name(regs->int_no), fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Basic info:    interrupt_number=", fg_white, bg_blue);
    ultoa(regs->int_no, buf, 10);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  apic_cpu_id=", fg_white, bg_blue);
    ultoa(current_processor_id(), buf, 10);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  err_code=0x", fg_white, bg_blue);
    ultoa(regs->err_code, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Registers:     rax=0x", fg_white, bg_blue);
    ultoa(regs->rax, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  rbx=0x", fg_white, bg_blue);
    ultoa(regs->rbx, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  rcx=0x", fg_white, bg_blue);
    ultoa(regs->rcx, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  rdx=0x", fg_white, bg_blue);
    ultoa(regs->rdx, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Registers:     rsi=0x", fg_white, bg_blue);
    ultoa(regs->rsi, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  rdi=0x", fg_white, bg_blue);
    ultoa(regs->rdi, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  rbp=0x", fg_white, bg_blue);
    ultoa(regs->rbp, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  rsp=0x", fg_white, bg_blue);
    ultoa(regs->rsp, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Registers:     cr2=0x", fg_white, bg_blue);
    ultoa(read_pf_addr(), buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);
    framebuffer_printstr("  rip=0x", fg_white, bg_blue);
    ultoa(regs->rip, buf, 16);
    framebuffer_printstr(buf, fg_white, bg_blue);

    if (regs->int_no == 14) {
        framebuffer_cursor_set(2, row++);
        framebuffer_printstr("Page fault:    ", fg_white, bg_blue);
        framebuffer_printstr((regs->err_code & (1 << 2)) ? "user" : "kernel", fg_white, bg_blue);
        framebuffer_printstr(" mode, ", fg_white, bg_blue);
        framebuffer_printstr((regs->err_code & (1 << 1)) ? "writing to 0x" : "reading 0x", fg_white, bg_blue);
        ultoa(read_pf_addr(), buf, 16);
        framebuffer_printstr(buf, fg_white, bg_blue);
    }

    framebuffer_cursor_set(2, row++);
    framebuffer_printstr("Stack dump (truncated to 16 entries):", fg_white, bg_blue);

    uint64_t* stack = (uint64_t*)regs->rsp;
    int truncated = 0;

    for (int i = 0; i < 16; i++) {
        uint64_t value = stack[i];

        if (value == 0) {
            truncated++;
            continue;
        }

        if (truncated > 0) {
            framebuffer_cursor_set(2, row++);
            framebuffer_printstr("  * Ommited ", fg_white, bg_blue);
            ultoa(truncated, buf, 10);
            framebuffer_printstr(buf, fg_white, bg_blue);
            framebuffer_printstr(" NULL entries", fg_white, bg_blue);
            truncated = 0;
        }

        framebuffer_cursor_set(2, row++);
        framebuffer_printstr("  * [0x", fg_white, bg_blue);
        ultoa((uint64_t)(stack + i), buf, 16);
        framebuffer_printstr(buf, fg_white, bg_blue);
        framebuffer_printstr("] = 0x", fg_white, bg_blue);
        ultoa(value, buf, 16);
        framebuffer_printstr(buf, fg_white, bg_blue);
    }

    if (truncated > 0) {
        framebuffer_cursor_set(2, row++);
        framebuffer_printstr("  * Ommited ", fg_white, bg_blue);
        ultoa(truncated, buf, 10);
        framebuffer_printstr(buf, fg_white, bg_blue);
        framebuffer_printstr(" NULL entries", fg_white, bg_blue);
    }
}
