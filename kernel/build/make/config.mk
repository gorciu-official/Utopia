uconfig:
	@echo -e "\033[1;33m[*]\033[0m Building uconfig"
	@cd tools/uconfig && cargo build

menuconfig: uconfig
	@echo -e "\033[1;33m[*]\033[0m Running uconfig (debug)"
	@./tools/uconfig/target/debug/uconfig menuconfig

defconfig: uconfig
	@echo -e "\033[1;33m[*]\033[0m Generating default configuration"
	@./tools/uconfig/target/debug/uconfig defconfig

error-noconfig:
	@echo -e "\033[1;91m[*]\033[0m No configuration!"
	@echo -e "\033[1;91m[*]\033[0m Please generate the kernel configuration with \`make menuconfig\` or \`make defconfig\`!"
	@exit 1

$(KERNEL_INCLUDE_DIR)/config.h:
	@make --no-print-directory error-noconfig

$(KERNEL_SRC_DIR)/rust/flags.txt:
	@make --no-print-directory error-noconfig
