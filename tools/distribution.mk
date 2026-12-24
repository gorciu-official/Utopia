LIMINE_DIR     := $(ROOT_DIR)/target/limine.binaries
LIMINE_URL     := https://github.com/limine-bootloader/limine.git
LIMINE_BRANCH  := v11.x-binary

LIMINE_CONFIG  := $(KERNEL_DIR)/build/limine.conf

error-initramfs:
	@echo -e "\033[1;91m[*]\033[0m No initramfs!"
	@echo -e "\033[1;91m[*]\033[0m The Utopia kernel repository does not provide initramfses, but those are required for the"
	@echo -e "\033[1;91m[*]\033[0m  creation of bootable ISOs."
	@echo -e "\033[1;91m[*]\033[0m Please read \`docs/initramfs-building.md\` for instructions on how to set up an initramfs"
	@echo -e "\033[1;91m[*]\033[0m  for the Utopia kernel."
	@exit 1

initramfs-$(ARCH):
	@make --no-print-directory error-initramfs

bootmodules: initramfs-$(ARCH)
	@if [ -d initramfs-$(ARCH) ]; then \
		tar --format=ustar -cf $(TARGET_DIR)/initramfs.tar -C $(ROOT_DIR)/initramfs-$(ARCH) . && \
		zstd -3 -f $(TARGET_DIR)/initramfs.tar -o $(ISO_DIR)/initramfs.tar.zst ; \
	fi

$(LIMINE_DIR)/limine:
	@echo -e "\033[1;34m[*]\033[0m Downloading Limine..."
	@mkdir -p $(LIMINE_DIR)
	@git clone $(LIMINE_URL) --branch=$(LIMINE_BRANCH) --depth=1 $(LIMINE_DIR)
	@echo -e "\033[1;34m[*]\033[0m Building Limine tool..."
	@$(MAKE) CC=clang AS=clang LD=ld.lld -C $(LIMINE_DIR) limine

ifeq ($(ARCH),x86_64)
iso: kernel $(LIMINE_DIR)/limine
	@echo -e "\033[1;33m[*]\033[0m Creating ISO directory structure for Limine"
	@rm -rf $(ISO_DIR)
	@mkdir -p $(ISO_DIR)
	@make --no-print-directory bootmodules
	@cp $(KERNEL_BIN) $(ISO_DIR)/kernel.bin
	@cp $(LIMINE_CONFIG) $(ISO_DIR)/limine.conf
	@cp $(LIMINE_DIR)/limine-bios.sys $(ISO_DIR)/
	@cp $(LIMINE_DIR)/limine-bios-cd.bin $(ISO_DIR)/
	@cp $(LIMINE_DIR)/limine-uefi-cd.bin $(ISO_DIR)/
	@echo -e "\033[1;33m[*]\033[0m Generating ISO with xorriso"
	@xorriso -as mkisofs -b limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		--efi-boot limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		$(ISO_DIR) -o $(ISO_FILE)
	@echo -e "\033[1;33m[*]\033[0m Installing Limine boot record onto ISO"
	@$(LIMINE_DIR)/limine bios-install $(ISO_FILE)
endif

ifeq ($(ARCH),riscv64)
iso: kernel $(LIMINE_DIR)/limine
	@echo -e "\033[1;33m[*]\033[0m Creating RISC-V64 Limine ISO directory"
	@rm -rf $(ISO_DIR)
	@mkdir -p $(ISO_DIR)/EFI/BOOT
	@make --no-print-directory bootmodules
	@cp $(KERNEL_BIN) $(ISO_DIR)/kernel.bin
	@cp $(LIMINE_CONFIG) $(ISO_DIR)/limine.conf
	@echo -e "\033[1;33m[*]\033[0m Creating FAT EFI System Partition"
	@rm -f $(ISO_DIR)/efiboot.img
	@truncate -s 16M $(ISO_DIR)/efiboot.img
	@mkfs.fat -F 16 -n UTOPIA_EFI $(ISO_DIR)/efiboot.img
	@mmd -i $(ISO_DIR)/efiboot.img ::/EFI
	@mmd -i $(ISO_DIR)/efiboot.img ::/EFI/BOOT
	@mcopy -i $(ISO_DIR)/efiboot.img \
		$(LIMINE_DIR)/BOOTRISCV64.EFI \
		::/EFI/BOOT/BOOTRISCV64.EFI
	@echo -e "\033[1;33m[*]\033[0m Generating RISC-V64 ISO"
	@xorriso -as mkisofs \
		-R \
		-J \
		-V "Utopia" \
		-eltorito-alt-boot \
		-e efiboot.img \
		-no-emul-boot \
		$(ISO_DIR) \
		-o $(ISO_FILE)
endif

ifeq ($(ARCH),aarch64)
iso: kernel $(LIMINE_DIR)/limine
	@echo -e "\033[1;33m[*]\033[0m Creating AArch64 Limine ISO directory"
	@rm -rf $(ISO_DIR)
	@mkdir -p $(ISO_DIR)/EFI/BOOT
	@make --no-print-directory bootmodules
	@cp $(KERNEL_BIN) $(ISO_DIR)/kernel.bin
	@cp $(LIMINE_CONFIG) $(ISO_DIR)/limine.conf
	@echo -e "\033[1;33m[*]\033[0m Creating FAT EFI System Partition"
	@rm -f $(ISO_DIR)/efiboot.img
	@truncate -s 16M $(ISO_DIR)/efiboot.img
	@mkfs.fat -F 16 -n UTOPIA_EFI $(ISO_DIR)/efiboot.img
	@mmd -i $(ISO_DIR)/efiboot.img ::/EFI
	@mmd -i $(ISO_DIR)/efiboot.img ::/EFI/BOOT
	@mcopy -i $(ISO_DIR)/efiboot.img \
		$(LIMINE_DIR)/BOOTAA64.EFI \
		::/EFI/BOOT/BOOTAA64.EFI
	@echo -e "\033[1;33m[*]\033[0m Generating AArch64 ISO"
	@xorriso -as mkisofs \
		-R \
		-J \
		-V "Utopia" \
		-eltorito-alt-boot \
		-e efiboot.img \
		-no-emul-boot \
		$(ISO_DIR) \
		-o $(ISO_FILE)
endif

clean:
	rm -rf $(TARGET_DIR)
