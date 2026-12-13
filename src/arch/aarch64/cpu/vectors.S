// fuck gas at this point

.equ TF_SP,    248
.equ TF_ELR,   256
.equ TF_SPSR,  264
.equ TF_ESR,   272
.equ TF_FAR,   280
.equ TF_SIZE,  288

.macro vector_entry index
    .balign 0x80
    sub     sp, sp, #TF_SIZE
    stp     x0, x1, [sp, #0]
    mov     x0, #\index
    b       exception_common
.endm

.section .text

.balign 0x800
.global arch_exception_vectors
.type   arch_exception_vectors, @function
arch_exception_vectors:
    vector_entry 0
    vector_entry 1
    vector_entry 2
    vector_entry 3
    vector_entry 4
    vector_entry 5
    vector_entry 6
    vector_entry 7
    vector_entry 8
    vector_entry 9
    vector_entry 10
    vector_entry 11
    vector_entry 12
    vector_entry 13
    vector_entry 14
    vector_entry 15

.balign 0x80
exception_common:
    stp     x2,  x3,  [sp, #16]
    stp     x4,  x5,  [sp, #32]
    stp     x6,  x7,  [sp, #48]
    stp     x8,  x9,  [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    str     x30,      [sp, #240]

    mrs     x3, spsr_el1
    mrs     x2, sp_el0
    tbz     x3, #0, 1f
    add     x2, sp, #TF_SIZE
1:
    mrs     x4, elr_el1
    mrs     x5, esr_el1
    mrs     x6, far_el1
    str     x2,       [sp, #TF_SP]
    stp     x4, x3,   [sp, #TF_ELR]
    stp     x5, x6,   [sp, #TF_ESR]

    mov     x1, x0
    mov     x0, sp
    bl      arch_interrupt_handler
    mov     sp, x0

    ldp     x4, x3,   [sp, #TF_ELR]
    msr     elr_el1, x4
    msr     spsr_el1, x3
    tbnz    x3, #0, 2f
    ldr     x2,       [sp, #TF_SP]
    msr     sp_el0, x2
2:
    ldp     x0,  x1,  [sp, #0]
    ldp     x2,  x3,  [sp, #16]
    ldp     x4,  x5,  [sp, #32]
    ldp     x6,  x7,  [sp, #48]
    ldp     x8,  x9,  [sp, #64]
    ldp     x10, x11, [sp, #80]
    ldp     x12, x13, [sp, #96]
    ldp     x14, x15, [sp, #112]
    ldp     x16, x17, [sp, #128]
    ldp     x18, x19, [sp, #144]
    ldp     x20, x21, [sp, #160]
    ldp     x22, x23, [sp, #176]
    ldp     x24, x25, [sp, #192]
    ldp     x26, x27, [sp, #208]
    ldp     x28, x29, [sp, #224]
    ldr     x30,      [sp, #240]
    add     sp, sp, #TF_SIZE
    eret
