# Building and running

## Dependencies

So, before building, make sure you have these:

- NASM for x86_64 assembly sources and Clang's integrated assembler for RISC-V
- a C compiler (Clang)
- a Rust environment
- GNU make (or any other program that reads Makefiles with GNU extensions)
- Zstd (for compressing initramfs during building)

If you want to test on an emulated machine make sure you have a good CPU (good cpu = smth better than core 
2 quad q9300) and QEMU installed.

## Building and testing

To build the project, simply use `make` (or `make -j$(nproc)` for multithreaded build). No meta-build-systems 
here. Alternatively, you can only build  the kernel using `make build_kernel`.

Testing is usually done in one of two ways:
- **using an emulator**: run `make run` to open the kernel in QEMU
- **booting on real hardware through USB**: use `dd` to flash an USB drive, then boot from it and test 

### Optimalization

By default, the Utopia kernel is built with OPTLVL=2 and LTO=thin, though you can customize these to 
any supported values:

* OPTLVL: 0, 1, 2, 3, s, z
* LTO: thin, full, none

Why these defaults? Testing has shown that this combination reduces the kernel binary size by 
a factor of three compared to the standard build, with minimal impact on build times.

### Bootloaders

Limine is the only bootloader supported natively (although there are abstractions in the kernel which 
allow for introduction of other bootloaders).

### Architectures

There are currently three supported architectures - x86_64 (`x86_64`), AArch64 / ARM64 (`aarch64`)
and RISC-V 64 (`riscv64`). Default one is `x86_64`, but this can be changed by using
an environment variable: `ARCH=your_arch_here`. For details about support levels of each of those 
architectures, please reread README.md.

If you want to use QEMU with an Utopia build architecture different from your host system, you will need
to disable KVM with `USE_HOST_CPU=false`. This also applies to running Utopia in QEMU on Windows (but 
Makefile is written for Unix-like systems, so you may have issues regardless).

Support levels for certain architecture & boot protocol pairs are listed in `README.md`.

Support for other architectures is planned!

### Kernel Command Line

You can configure the kernel at boot time by passing parameters via the command line (`cmdline`):

* `init-abi` — Selects the ABI used by the init process (`native` or `linux`, default: `native`).
* `init` — Specifies the path to the init executable (default: `/init`).

**Example:**
```text
init-abi=linux init=/system/init
```

## Customizing kernel configuration

The kernel is quite modular and allows for customization using `make menuconfig`. Therefore a default 
kernel configuration needs to be made with `make defconfig` before building.

## Rebuilding bootloader configuration

A bootloader configuration mostly tells the bootloader which modules were packaged and what it should 
load.

By default, `make` does the generation the first time you try to compile the project. But if you for 
some reason need to rebuild it again (e.g. after removing initramfs or adding a custom font), you will 
need to execute these commands:

```
chmod +x tools/mk_bootloader_cfg.sh 
./tools/mk_bootloader_cfg.sh
```

This will build bootloader configuration for **x86_64** (every architecture detects other initramfs). To 
change architecture, prefix the second command with `ARCH=your_architecture_here`.

Alternatively, you may just delete old configuration files from `src/build/`, specifically `limine.conf`, 
then rebuild the kernel.
