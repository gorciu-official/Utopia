BOOTLOADER            ?= limine
SUPPORTED_BOOTLOADERS := limine

ifeq ($(filter $(BOOTLOADER),$(SUPPORTED_BOOTLOADERS)),)
   $(error Unsupported BOOTLOADER='$(BOOTLOADER)'. Supported values: $(SUPPORTED_BOOTLOADERS))
endif

# make expects us to write shit relative to the root Makefile
include tools/make/limine.mk

ifeq ($(BOOTLOADER),limine)
BOOTLOADER_VAL := 1
else
BOOTLOADER_VAL := 2
endif

# bootloader config
LIMINE_CONFIG  := $(SRC_DIR)/build/bootloader-$(ARCH)-limine.conf
