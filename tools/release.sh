#!/usr/bin/env bash

set -Eeuo pipefail

echo "This is the current version of the kernel defined in header files. Please make sure it matches the release you are trying to make."

echo

grep -ir "#define UTOPIA_VERSION"    kernel/include/constants.h | head -n 3 
grep -ir "#define UTOPIA_SUBVERSION" kernel/include/constants.h | head -n 1
grep -ir "#define UTOPIA_BETA_STATE" kernel/include/constants.h | head -n 1

echo

echo "Please also review versions listed in: docs/security.md"

echo "Please review the WHOLE initramfs demo text!"

sleep 5

readonly OUTPUT_DIR="target/utopia.release-binaries"

compile() {
    local arch="$1"
    local bootloader="$2"
    local build_dir="target/utopia.${arch}"
    local make_args="BOOTLOADER=${bootloader}" "ARCH=${arch}"

    echo
    echo "==> Building ${arch} with ${bootloader}"

    make "BOOTLOADER=${bootloader}" "ARCH=${arch}" clean

    make "BOOTLOADER=${bootloader}" "ARCH=${arch}"

    echo "==> Packaging build artifacts"

    mkdir -p "$OUTPUT_DIR"

    cp "${build_dir}/utopia.bin" \
        "${OUTPUT_DIR}/utopia-${arch}-${bootloader}.bin"

    cp "${build_dir}/utopia.iso" \
        "${OUTPUT_DIR}/utopia-demo-${arch}-${bootloader}.iso"

    echo "==> ${arch}/${bootloader} build completed successfully"
}

make defconfig

compile x86_64 limine
compile riscv64 limine
compile aarch64 limine

echo
echo "==> All builds completed successfully"
echo "==> Release binaries:"
ls -lah "$OUTPUT_DIR"
