#include <types.h>
#include <arch/x86_64/common.h>
#include <arch/x86_64/pmio.h>
#include <lib/screen.h>

#define PIC1_CMD 0x20
#define PIC1_DATA 0x21
#define PIC2_CMD 0xA0
#define PIC2_DATA 0xA1
#define PIC1_ELCR 0x4D0
#define PIC2_ELCR 0x4D1

static inline void io_wait(void) {
    // TODO: figure a better way to do it
    __asm__ volatile("outb %%al, $0x80" :: "a"(0));
}

void arch_x86_64_pic_remap(int offset1, int offset2) {
    printk(KMT_LOG, "PIC", "Remapping PIC interrupts");

    uint8_t a1 = 0;
    uint8_t a2 = 0;
    asm volatile("inb %1, %0" : "=a"(a1) : "Nd"(PIC1_DATA));
    asm volatile("inb %1, %0" : "=a"(a2) : "Nd"(PIC2_DATA));

    arch_outb(PIC1_CMD, 0x11);
    io_wait();
    arch_outb(PIC2_CMD, 0x11);
    io_wait();
    arch_outb(PIC1_DATA, offset1);
    io_wait();
    arch_outb(PIC2_DATA, offset2);
    io_wait();
    arch_outb(PIC1_DATA, 4);
    io_wait();
    arch_outb(PIC2_DATA, 2);
    io_wait();
    arch_outb(PIC1_DATA, 0x01);
    io_wait();
    arch_outb(PIC2_DATA, 0x01);
    io_wait();

    arch_outb(PIC1_DATA, a1);
    arch_outb(PIC2_DATA, a2);

    // Unmask: IRQs 0, 1, 4
    arch_outb(PIC1_DATA, arch_inb(PIC1_DATA) & ~(1 << 0));
    arch_outb(PIC1_DATA, arch_inb(PIC1_DATA) & ~(1 << 1));
    arch_outb(PIC1_DATA, arch_inb(PIC1_DATA) & ~(1 << 4));
}

void arch_x86_64_pic_set_level_triggered(uint32_t irq) {
    uint16_t port = irq < 8 ? PIC1_ELCR : PIC2_ELCR;

    arch_outb(port, arch_inb(port) | (1 << (irq % 8)));
}

void arch_x86_64_pic_unmask(uint32_t irq) {
    if (irq >= 8) {
        arch_outb(PIC2_DATA, arch_inb(PIC2_DATA) & ~(1 << (irq - 8)));
        irq = 2;
    }

    arch_outb(PIC1_DATA, arch_inb(PIC1_DATA) & ~(1 << irq));
}

void pic_send_eoi(uint32_t vector) {
    if (vector >= 40) {
        arch_outb(PIC2_CMD, 0x20);
    }
    arch_outb(PIC1_CMD, 0x20);
}
