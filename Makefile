ROOT_DIR                := .

ARCH                    ?= x86_64
SUPPORTED_ARCHITECTURES := x86_64 aarch64 riscv64

TARGET_DIR              := $(ROOT_DIR)/target/utopia.$(ARCH)

KERNEL_DIR              := $(ROOT_DIR)/kernel
KERNEL_SRC_DIR          := $(KERNEL_DIR)/src
KERNEL_INCLUDE_DIR      := $(KERNEL_DIR)/include
KERNEL_OBJ_DIR          := $(TARGET_DIR)/obj/kernel
KERNEL_BIN              := $(TARGET_DIR)/utopia.bin

ISO_DIR                 := $(TARGET_DIR)/iso
ISO_FILE                := $(TARGET_DIR)/utopia.iso

ifeq ($(filter $(ARCH),$(SUPPORTED_ARCHITECTURES)),)
    $(error Unsupported ARCH='$(ARCH)'. Supported values: $(SUPPORTED_ARCHITECTURES))
endif

.PHONY: all kernel

all: kernel iso
	@echo -e "\033[32mSuccess!\033[0m"

include kernel/build/make/main.mk
include tools/distribution.mk 
include tools/qemu.mk 
