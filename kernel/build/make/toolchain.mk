CC             := clang
LD             := ld.lld
RUSTC          := rustc

ifeq ($(shell command -v $(CC) 2>/dev/null),)
    $(error Utopia requires $(CC) as a C compiler, please install it)
endif

ifeq ($(shell command -v $(LD) 2>/dev/null),)
    $(error Utopia requires $(LD) as a linker, please install it)
endif

ifeq ($(ARCH),x86_64)
    AS := nasm
    KERNEL_RUST_TARGET := x86_64-unknown-none
else ifeq ($(ARCH),riscv64)
    AS := $(CC)
    KERNEL_RUST_TARGET := riscv64gc-unknown-none-elf
else ifeq ($(ARCH),aarch64)
    AS := $(CC)
    KERNEL_RUST_TARGET := aarch64-unknown-none-softfloat
endif

ifeq ($(ARCH),x86_64)
    ifeq (,$(findstring nasm,$(AS)))
        ifeq ($(shell command -v nasm 2>/dev/null),)
            $(error Compiling Utopia for x86_64 architecture requires NASM assembler. No command nasm exists and nasm is not the AS)
        else
            AS := nasm
        endif
    endif
endif

KERNEL_CFLAGS         ?=
KERNEL_CFLAGS         += -Wall -Wextra -Werror -Wno-address
KERNEL_CFLAGS         += -ffreestanding -nostdlib -nostdinc -fno-stack-protector
KERNEL_CFLAGS         += -I$(KERNEL_INCLUDE_DIR) -MMD -MP
KERNEL_CFLAGS         += -g -DUTOPIA_COMMIT=\"$(shell git rev-parse --short HEAD)\"

KERNEL_RUSTFLAGS      ?=
KERNEL_RUSTFLAGS      += $(shell cat $(KERNEL_SRC_DIR)/rust/flags.txt)

KERNEL_ASFLAGS        ?=
KERNEL_ASFLAGS        += -g

KERNEL_LDFLAGS        := -T $(KERNEL_DIR)/build/linker/$(ARCH)-limine.ld

LTO            ?= thin
CARGO_LTO      ?= thin

ifeq ($(LTO),thin)
    KERNEL_CFLAGS += -flto=thin
    KERNEL_RUSTFLAGS += -C embed-bitcode=yes
    CARGO_LTO := thin
else ifeq ($(LTO),full)
    KERNEL_CFLAGS += -flto=full
    KERNEL_RUSTFLAGS += -C embed-bitcode=yes
    CARGO_LTO := fat
else ifeq ($(LTO),none)
    CARGO_LTO := false
else ifneq ($(LTO),)
    $(error Unsupported LTO='$(LTO)'. Use thin, full, or none)
endif

OPTLVL         ?= 2
CARGO_OPT      ?= 2

ifneq ($(OPTLVL),)
    ifneq ($(filter $(OPTLVL),0 1 2 3 s z),$(OPTLVL))
        $(error Unsupported OPTLVL='$(OPTLVL)'. Use 0, 1, 2, 3, s, or z)
    endif
    KERNEL_CFLAGS += -O$(OPTLVL)
    CARGO_OPT := $(OPTLVL)
endif

ifeq ($(ARCH),x86_64)
    KERNEL_CFLAGS += -m64 -mcmodel=kernel -mno-mmx -mno-sse -mno-sse2 -mno-red-zone -DARCHITECTURE=1
    KERNEL_CFLAGS += -I$(KERNEL_DIR)/deps/uacpi/include -DUACPI_OVERRIDE_TYPES -DUACPI_END_OF_LOG_MSG='""'
    KERNEL_ASFLAGS += -f elf64
    KERNEL_LDFLAGS += -m elf_x86_64
endif
ifeq ($(ARCH),riscv64)
    KERNEL_CFLAGS += -march=rv64gc_zihintpause -mabi=lp64d -DARCHITECTURE=2
    KERNEL_ASFLAGS += -march=rv64gc_zihintpause -c
    KERNEL_LDFLAGS += -m elf64lriscv
    KERNEL_C_TARGET ?= riscv64-unknown-elf
endif
ifeq ($(ARCH),aarch64)
    KERNEL_CFLAGS += -march=armv8-a -DARCHITECTURE=3 -mgeneral-regs-only
    KERNEL_ASFLAGS += -march=armv8-a -c
    KERNEL_LDFLAGS += -m aarch64elf
    KERNEL_C_TARGET ?= aarch64-unknown-elf
endif

ifneq ($(KERNEL_C_TARGET),)
KERNEL_CFLAGS += --target=$(KERNEL_C_TARGET)
ifneq ($(ARCH),x86_64)
KERNEL_ASFLAGS += --target=$(KERNEL_C_TARGET)
endif
endif
