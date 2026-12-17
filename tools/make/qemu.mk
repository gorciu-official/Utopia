ifeq ($(ARCH),riscv64)
    QEMU := qemu-system-riscv64
endif
ifeq ($(ARCH),x86_64)
    QEMU := qemu-system-x86_64
endif
ifeq ($(ARCH),aarch64)
    QEMU := qemu-system-aarch64
endif

QEMU_RAM ?= 4G

QEMU_FLAGS := -serial stdio -m $(QEMU_RAM)

ifneq ($(ARCH),aarch64)
    QEMU_FLAGS += -cdrom $(ISO_FILE)
endif

# smp

SMP_ENABLED    ?= true
USE_HOST_CPU   ?= true
SMP_CORES      ?= 4
DISPLAY        ?= true

ifeq ($(SMP_ENABLED),true)
    QEMU_FLAGS += -smp $(SMP_CORES)
endif

# kvm acceleration
ifeq ($(USE_HOST_CPU),true)
    QEMU_FLAGS += -enable-kvm -cpu host,invtsc=on
endif

# riscv64's UEFI firmware
ifeq ($(ARCH),riscv64)
    QEMU_FLAGS += -machine virt -device ramfb
    QEMU_FLAGS += -drive if=pflash,format=raw,unit=0,file=target/third-party.riscv64.edk2/RISCV_VIRT_CODE.fd,readonly=on
    QEMU_FLAGS += -drive if=pflash,format=raw,unit=1,file=target/third-party.riscv64.edk2/RISCV_VIRT_VARS.fd
endif

ifeq ($(ARCH),aarch64)
    QEMU_FLAGS += -machine virt  -cpu cortex-a72 -device ramfb
    QEMU_FLAGS += -drive if=pflash,format=raw,unit=0,file=target/third-party.aarch64.edk2/AA64_VIRT_CODE.fd,readonly=on
    QEMU_FLAGS += -drive if=pflash,format=raw,unit=1,file=target/third-party.aarch64.edk2/AA64_VIRT_VARS.fd
    QEMU_FLAGS += -device virtio-blk-device,drive=iso0 -drive id=iso0,file=$(ISO_FILE),if=none,format=raw,readonly=on
endif

ifeq ($(DISPLAY), false)
    QEMU_FLAGS += -display none
endif

# additional qemu flags provided by the user
EXTRA_QEMU_FLAGS ?=
QEMU_FLAGS += $(EXTRA_QEMU_FLAGS)

# convienence targets for running kernel in qemu

run: all
	$(QEMU) $(QEMU_FLAGS)

run_dbg: all
	@chmod +x tools/run_debug_mode.sh
	./tools/run_debug_mode.sh $(QEMU) $(KERNEL_BIN) $(QEMU_FLAGS)
