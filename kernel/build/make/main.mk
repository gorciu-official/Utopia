# --- sources
KERNEL_C_SOURCES    := $(shell find $(KERNEL_SRC_DIR) -type f -name '*.c' ! -name '*.excluded.c' ! -path '$(KERNEL_SRC_DIR)/arch/*')
KERNEL_ASM_SOURCES  := $(shell find $(KERNEL_SRC_DIR) -type f \( -name '*.asm' -o -name '*.S' \) ! -path '$(KERNEL_SRC_DIR)/arch/*')

KERNEL_C_SOURCES    += $(shell find $(KERNEL_SRC_DIR)/arch/$(ARCH) -type f -name '*.c')
KERNEL_ASM_SOURCES  += $(shell find $(KERNEL_SRC_DIR)/arch/$(ARCH) -type f \( -name '*.asm' -o -name '*.S' \))

KERNEL_RUST_SOURCES := $(shell find $(KERNEL_SRC_DIR)/rust -type f -name '*.rs')

DEPS_STAMP         := $(KERNEL_DIR)/deps/.stamp
GOALS_WITHOUT_DEPS := clean uconfig menuconfig defconfig

$(DEPS_STAMP): $(ROOT_DIR)/tools/get-deps.sh
	@sh $<

ifeq ($(ARCH),x86_64)
    ifneq ($(filter-out $(GOALS_WITHOUT_DEPS),$(or $(MAKECMDGOALS),all)),)
        include $(DEPS_STAMP)
    endif

    UACPI_DIR        := $(KERNEL_DIR)/deps/uacpi
    UACPI_SOURCES    := $(wildcard $(UACPI_DIR)/source/*.c)
    UACPI_OBJECTS    := $(patsubst $(UACPI_DIR)/%.c,$(KERNEL_OBJ_DIR)/uacpi/%.o,$(UACPI_SOURCES))
else
    KERNEL_C_SOURCES := $(filter-out $(KERNEL_SRC_DIR)/firmware/acpi/%,$(KERNEL_C_SOURCES))
endif

# --- toolchain
include kernel/build/make/toolchain.mk

# --- objects
KERNEL_C_OBJECTS    := $(patsubst $(KERNEL_SRC_DIR)/%.c,$(KERNEL_OBJ_DIR)/%.o,$(KERNEL_C_SOURCES))
KERNEL_ASM_OBJECTS  := \
	$(patsubst $(KERNEL_SRC_DIR)/%.asm,$(KERNEL_OBJ_DIR)/%.o,$(filter %.asm,$(KERNEL_ASM_SOURCES))) \
	$(patsubst $(KERNEL_SRC_DIR)/%.S,$(KERNEL_OBJ_DIR)/%.o,$(filter %.S,$(KERNEL_ASM_SOURCES)))

KERNEL_RUST_ARCHIVE := $(TARGET_DIR)/rust/$(KERNEL_RUST_TARGET)/release/librust_for_utopia.a

KERNEL_OBJECTS      := $(KERNEL_C_OBJECTS) $(KERNEL_ASM_OBJECTS) $(UACPI_OBJECTS) $(KERNEL_RUST_ARCHIVE)

# --- configuration
include kernel/build/make/config.mk

# --- build recipes
$(KERNEL_OBJ_DIR)/%.o: $(KERNEL_SRC_DIR)/%.c $(KERNEL_INCLUDE_DIR)/config.h
	@mkdir -p $(dir $@)
	@echo -e "\033[1;36m[*]\033[0m $< -> $@"
	@$(CC) $(KERNEL_CFLAGS) -DBOOTLOADER=1 -c $< -o $@

$(KERNEL_OBJ_DIR)/uacpi/%.o: $(UACPI_DIR)/%.c $(KERNEL_INCLUDE_DIR)/config.h
	@mkdir -p $(dir $@)
	@echo -e "\033[1;36m[*]\033[0m $< -> $@"
	@$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(KERNEL_OBJ_DIR)/%.o: $(KERNEL_SRC_DIR)/%.asm $(KERNEL_INCLUDE_DIR)/config.h
	@mkdir -p $(dir $@)
	@echo -e "\033[1;36m[*]\033[0m $< -> $@"
	@$(AS) $(KERNEL_ASFLAGS) $< -o $@

$(KERNEL_OBJ_DIR)/%.o: $(KERNEL_SRC_DIR)/%.S $(KERNEL_INCLUDE_DIR)/config.h
	@mkdir -p $(dir $@)
	@echo -e "\033[1;36m[*]\033[0m $< -> $@"
	@$(AS) $(KERNEL_ASFLAGS) $< -o $@

$(KERNEL_RUST_ARCHIVE): $(KERNEL_SRC_DIR)/rust/Cargo.toml $(KERNEL_SRC_DIR)/rust/Cargo.lock $(KERNEL_SRC_DIR)/rust/flags.txt $(KERNEL_RUST_SOURCES)
	@echo -e "\033[1;36m[*]\033[0m Building Rust static library for $(KERNEL_RUST_TARGET)"
	@cd $(KERNEL_SRC_DIR)/rust && \
	RUSTFLAGS="$(KERNEL_RUSTFLAGS)" \
	CARGO_PROFILE_RELEASE_OPT_LEVEL="$(CARGO_OPT)" \
	CARGO_PROFILE_RELEASE_LTO="$(CARGO_LTO)" \
	cargo build --release --target $(KERNEL_RUST_TARGET) --target-dir $(abspath $(TARGET_DIR)/rust)

# --- the main kernel target
kernel: $(KERNEL_OBJECTS)
	@echo -e "\033[1;33m[*]\033[0m Linking objects -> kernel binary"
	@$(LD) $(KERNEL_LDFLAGS) -o $(KERNEL_BIN) $(KERNEL_OBJECTS)

-include $(KERNEL_C_OBJECTS:.o=.d) $(UACPI_OBJECTS:.o=.d)
