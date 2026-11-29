# makefile adapted from https://github.com/Interpuce/AurorOS/blob/main/Makefile

# mock target to satisfy make bc gnu make treats the first target found
# as the default one.
default_target: all

.PHONY:  uconfig

ROOT_DIR  := .

ARCH                    ?= x86_64
SUPPORTED_ARCHITECTURES := x86_64 riscv64

ifeq ($(filter $(ARCH),$(SUPPORTED_ARCHITECTURES)),)
    $(error Unsupported ARCH='$(ARCH)'. Supported values: $(SUPPORTED_ARCHITECTURES))
endif

SRC_DIR        := $(ROOT_DIR)/src

# random tools
include tools/make/uconfig.mk

# bootloader configuration
include tools/make/bootloaders.mk

# binary dirs

TARGET_DIR     := $(ROOT_DIR)/target/kernel.$(ARCH).$(BOOTLOADER)

OBJ_DIR        := $(TARGET_DIR)/obj
ISO_DIR        := $(TARGET_DIR)/iso
BOOT_DIR       := $(ISO_DIR)/boot
GRUB_DIR       := $(BOOT_DIR)/grub

# final outputs
KERNEL_BIN     := $(TARGET_DIR)/Utopia.bin
ISO_FILE       := $(TARGET_DIR)/Utopia.iso

# linker script
LINKER_SCRIPT  := $(SRC_DIR)/build/linker-$(ARCH)-$(BOOTLOADER).ld

# toolchain
include tools/make/toolchain.mk

# sources and object files
include tools/make/src-obj.mk

# common build rules

all: hooks kernel iso
	@echo -e "\033[32mSuccess!\033[0m"

kernel: $(OBJECTS)
	@echo -e "\033[1;33m[*]\033[0m Linking objects -> kernel binary"
	@$(LD) $(LDFLAGS) -o $(KERNEL_BIN) $(OBJECTS)

bootmodules:
	@chmod +x tools/mk_bootloader_cfg.sh && ./tools/mk_bootloader_cfg.sh -e
	@if [ -d initramfs-$(ARCH) ]; then \
		tar --format=ustar -cf $(ISO_DIR)/initramfs.tar -C $(ROOT_DIR)/initramfs-$(ARCH) . && \
		zstd -3 -f $(ISO_DIR)/initramfs.tar -o $(ISO_DIR)/initramfs.tar.zst ; \
	fi
#   @if [ -d initramfs-$(ARCH) ]; then tar --format=ustar -cf $(ISO_DIR)/initramfs.tar -C $(ROOT_DIR)/initramfs-$(ARCH) . ; fi

# extension-specific

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c include/config.h
	@mkdir -p $(dir $@)
	@echo -e "\033[1;36m[*]\033[0m $< -> $@"
	@$(CC) $(CFLAGS) -DBOOTLOADER=$(BOOTLOADER_VAL) -c $< -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.asm include/config.h
	@mkdir -p $(dir $@)
	@echo -e "\033[1;36m[*]\033[0m $< -> $@"
	@$(AS) $(ASFLAGS) $< -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.S include/config.h
	@mkdir -p $(dir $@)
	@echo -e "\033[1;36m[*]\033[0m $< -> $@"
	@$(AS) $(ASFLAGS) $< -o $@

$(RUST_ARCHIVE): $(SRC_DIR)/rust/Cargo.toml $(SRC_DIR)/rust/Cargo.lock $(RUST_SOURCES)
	@echo -e "\033[1;36m[*]\033[0m Building Rust static library for $(RUST_TARGET)"
	@cd $(SRC_DIR)/rust && \
	RUSTFLAGS="$(RUSTFLAGS)" \
	CARGO_PROFILE_RELEASE_OPT_LEVEL="$(CARGO_OPT)" \
	CARGO_PROFILE_RELEASE_LTO="$(CARGO_LTO)" \
	cargo build --release --target $(RUST_TARGET) --target-dir $(abspath $(TARGET_DIR)/rust)

# misc

clean:
	@rm -rf $(TARGET_DIR)
	@echo -e "\033[1;33m[*]\033[0m Cleaned up. (architecture = $(ARCH), bootloader = $(BOOTLOADER))"

recompile: clean all

hooks:
	@chmod +x tools/git/*
	@git config core.hooksPath tools/git

# qemu commands
include tools/make/qemu.mk

# header tracking if present
-include $(C_OBJECTS:.o=.d)
