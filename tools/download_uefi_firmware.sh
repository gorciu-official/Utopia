#!/usr/bin/env -S bash --posix

# if anyone is wondering, yes, this script is 
# written by AI, sorry

set -euo pipefail

TARGET="${1:-both}"

REPO="osdev0/edk2-ovmf-nightly"
TMP_RAW="target/third-party.edk2.raw"
TARBALL="$TMP_RAW/edk2-ovmf-bins.tar.xz"

mkdir -p "$TMP_RAW"

if [ ! -f "$TARBALL" ]; then
    echo "Fetching latest EDK2 OVMF release..."
    API="https://api.github.com/repos/$REPO/releases/latest"
    URL="$(
        curl -fsSL "$API" |
            grep '"browser_download_url"' |
            grep 'edk2-ovmf-bins.tar.xz' |
            sed -E 's/.*"browser_download_url": "([^"]+)".*/\1/'
    )"

    if [ -z "$URL" ]; then
        echo "Could not find edk2-ovmf-bins.tar.xz" >&2
        exit 1
    fi

    echo "Downloading:"
    echo "  $URL"
    curl -fL "$URL" -o "$TARBALL"
fi

echo "Extracting..."
tar -xJf "$TARBALL" -C "$TMP_RAW"

install_arch() {
    local arch="$1"
    local code_name vars_name out_dir out_code out_vars label

    case "$arch" in
        riscv64)
            code_name="ovmf-code-riscv64.fd"
            vars_name="ovmf-vars-riscv64.fd"
            out_dir="target/third-party.riscv64.edk2"
            out_code="$out_dir/RISCV_VIRT_CODE.fd"
            out_vars="$out_dir/RISCV_VIRT_VARS.fd"
            label="RISC-V"
            ;;
        aarch64)
            code_name="ovmf-code-aarch64.fd"
            vars_name="ovmf-vars-aarch64.fd"
            out_dir="target/third-party.aarch64.edk2"
            out_code="$out_dir/AA64_VIRT_CODE.fd"
            out_vars="$out_dir/AA64_VIRT_VARS.fd"
            label="AArch64"
            ;;
        *)
            echo "Unsupported arch: $arch" >&2
            exit 1
            ;;
    esac

    mkdir -p "$out_dir"

    local code vars
    code="$(find "$TMP_RAW" -type f -name "$code_name" | head -n1)"
    vars="$(find "$TMP_RAW" -type f -name "$vars_name" | head -n1)"

    if [ -z "$code" ] || [ -z "$vars" ]; then
        echo "Could not find $label firmware ($code_name / $vars_name)." >&2
        find "$TMP_RAW" -type f -name '*.fd' >&2
        exit 1
    fi

    cp "$code" "$out_code"
    cp "$vars" "$out_vars"

    echo "$label UEFI firmware installed:"
    ls -lh "$out_code" "$out_vars"
}

case "$TARGET" in
    both)
        install_arch riscv64
        install_arch aarch64
        ;;
    riscv64|aarch64)
        install_arch "$TARGET"
        ;;
    *)
        echo "Usage: $0 [both|riscv64|aarch64]" >&2
        exit 1
        ;;
esac
